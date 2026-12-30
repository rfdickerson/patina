"""Check Patina or register its stdio server with Codex or Claude Code.

Run with Python 3.11+ in a source checkout or extracted ZIP. No third-party packages needed.
"""
import argparse
import base64
import json
import os
from pathlib import Path
import subprocess
import sys
import tomllib


ROOT = Path(__file__).resolve().parent
EXE = "patina.exe" if os.name == "nt" else "patina"
BUILD = ROOT / "build/patina"
SERVER = BUILD / EXE if (ROOT / "CMakeLists.txt").is_file() else ROOT / EXE
CODEX_TIMEOUT = 600  # Multi-target game bakes can exceed a minute.


def configuration(server, root, compact):
    args = ["mcp", "--root", root.as_posix()]
    if compact:
        args.append("--compact")
    return {"command": server.as_posix(), "args": args}


def snippet(config, client):
    if client == "claude":
        return json.dumps({"mcpServers": {"patina": {"type": "stdio", **config}}},
                          ensure_ascii=False, indent=2)
    # TOML basic strings and JSON strings share escapes for quotes and backslashes.
    fields = {**config, "tool_timeout_sec": CODEX_TIMEOUT}
    return ("[mcp_servers.patina]\n" +
            "\n".join(f"{key} = {json.dumps(value, ensure_ascii=False)}" for key, value in fields.items()))


def parse(raw):
    return tomllib.loads(raw.decode("utf-8-sig"))


def check_snippets(server):
    expected = configuration(server, ROOT, False)
    toml = parse(server.with_name("patina-mcp.toml").read_bytes())
    data = json.loads(server.with_name("patina-mcp.json").read_bytes())
    if (toml != {"mcp_servers": {"patina": {**expected, "tool_timeout_sec": CODEX_TIMEOUT}}}
            or data != {"mcpServers": {"patina": {"type": "stdio", **expected}}}):
        raise ValueError("Generated Patina client settings differ from the build. Reconfigure CMake.")


def check(config):
    """Use the requested root for discovery. Only open the bundled model at the examples root."""
    examples = Path(config["args"][2]) == ROOT and (ROOT / "examples").is_dir()
    compact = "--compact" in config["args"]
    messages = [
        {"id": 1, "method": "initialize", "params": {
            "protocolVersion": "2025-06-18", "capabilities": {},
            "clientInfo": {"name": "patina-registration", "version": "1"}}},
        {"method": "notifications/initialized"},
        {"id": 2, "method": "tools/list"},
        {"id": 3, "method": "tools/call", "params": {"name": "inspect", "arguments": {
            "topic": "quickstart"}}},
    ]
    if examples:
        messages += [
            {"id": 4, "method": "tools/call", "params": {"name": "inspect", "arguments": {
                "source": "examples/service-panel.glb", "part": "skin"}}},
            {"id": 5, "method": "tools/call", "params": {"name": "eval", "arguments": {
                "code": "settings resolution=256; decal id part=skin kind=text text=07 height_m=.002",
                "preview": True, "strict": True, "view": "top", "size": 128}}},
        ]
    data = "".join(json.dumps(dict(jsonrpc="2.0", **m)) + "\n" for m in messages)
    proc = subprocess.run([config["command"], *config["args"]], input=data,
                          cwd=Path(config["command"]).parent, encoding="utf-8",
                          capture_output=True, timeout=30)
    if proc.returncode:
        raise ValueError(proc.stderr.strip() or f"Server exited with status {proc.returncode}.")
    replies = [json.loads(line) for line in proc.stdout.splitlines()]
    if [r["id"] for r in replies] != [m["id"] for m in messages if "id" in m]:
        raise ValueError("Unexpected MCP response sequence.")
    for reply in replies:
        if "error" in reply or reply["result"].get("isError"):
            raise ValueError(f"Patina failed MCP request {reply['id']}: {str(reply)[:300]}")
    hello, listing, guide, *model = (r["result"] for r in replies)
    version = json.loads((ROOT / "vcpkg.json").read_bytes())["version"]
    if hello["serverInfo"]["version"] != version:
        raise ValueError(f"Expected Patina {version}. Check the executable path.")
    tools = {t["name"] for t in listing["tools"]}
    required = {"inspect", "eval", "export", "imagegen", "build", "tx"}
    if not compact:
        required.update({"preview", "validate", "bake"})
    if tools != required or "pipeline" not in guide["structuredContent"]["topics"]:
        raise ValueError("Unexpected tool catalog or outdated server. Rebuild Patina.")
    status = f"Patina {version} passed. {len(tools)} tools"
    if examples:
        part, finish = model
        if part["structuredContent"]["features"]["total"] != 1:
            raise ValueError("Missing service panel skin.")
        report = finish["structuredContent"]
        image = base64.b64decode(finish["content"][1]["data"], validate=True)
        texels = (report["decalsChanged"][0]["texels"] if compact
                  else report["atlas"]["decalTexels"][0])
        if not image.startswith(b"\x89PNG\r\n\x1a\n") or not report["normalMap"] or texels <= 0:
            raise ValueError("Failed decal, normal map or preview validation.")
        status += f", {texels} painted texels, inline PNG and normal map"
    print(status + ".")


def register_codex(path, config, install):
    original = path.read_bytes() if path.exists() else b""
    current = parse(original)
    servers = current.get("mcp_servers", {})
    if not isinstance(servers, dict):
        raise ValueError("Expected an mcp_servers table. No changes made.")
    if "patina" in servers:
        entry = servers["patina"]
        if not isinstance(entry, dict) or any(entry.get(k) != v for k, v in config.items()):
            raise ValueError("An existing Patina entry differs. No changes made.")
        print(f"Already registered in {path}. Existing settings preserved.")
        if entry.get("enabled") is False:
            print("Patina is disabled in this config.")
        if "tool_timeout_sec" not in entry:
            print(f"For longer bakes, consider setting tool_timeout_sec = {CODEX_TIMEOUT}.")
        return
    newline = "\r\n" if b"\r\n" in original else "\n"
    block = ("\n\n" if original else "") + snippet(config, "codex") + "\n"
    addition = block.replace("\n", newline).encode("utf-8")
    merged = parse(original + addition)
    expected = {**config, "tool_timeout_sec": CODEX_TIMEOUT}
    if merged != {**current, "mcp_servers": {**servers, "patina": expected}}:
        raise ValueError("The proposed edit would change unrelated settings.")
    if not install:
        print(f"Preflight passed. Use --install to add Patina to {path}.")
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    # Append only. Lock the original and the new bytes and refuse concurrent edits.
    with path.open("r+b" if original else "a+b", buffering=0) as stream:
        stream.seek(0)
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, len(original) + len(addition))
        else:
            import fcntl
            fcntl.flock(stream.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        if stream.read() != original:
            raise ValueError("Config changed during preflight. Retry with the current version.")
        try:
            if stream.write(addition) != len(addition):
                raise OSError("Incomplete write.")
            os.fsync(stream.fileno())
            stream.seek(0)
            if parse(stream.read()) != merged:
                raise ValueError("Saved settings failed validation.")
        except Exception:
            stream.truncate(len(original))
            raise
    print(f"Registered Patina in {path}. Start a new Codex session.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--install", action="store_true", help="Register after a successful check.")
    action.add_argument("--check", action="store_true", help="Test the server without reading client settings.")
    action.add_argument("--print", dest="show", action="store_true",
                        help="Print only the Codex TOML or Claude Code JSON configuration.")
    parser.add_argument("--client", choices=("codex", "claude"), default="codex")
    parser.add_argument("--root", type=Path, default=ROOT, help="Workspace for models and outputs.")
    parser.add_argument("--server", type=Path, help="Use a Patina executable from another build directory.")
    parser.add_argument("--compact", action="store_true", help="Register the six-tool profile.")
    args = parser.parse_args()
    server = (args.server or SERVER).resolve()
    root = args.root.resolve()
    if not server.is_file():
        raise ValueError(f"Missing {server}. Build Patina first or specify --server.")
    if not root.is_dir():
        raise ValueError(f"Expected an existing workspace directory at {root}.")
    config = configuration(server, root, args.compact)
    if args.show:
        print(snippet(config, args.client))
        return
    if not args.server and server.parent == BUILD:
        check_snippets(server)
    check(config)
    if args.check:
        return
    if args.client == "claude":
        if not args.install:
            print(f"Use --install --client claude to register Patina locally for {root}.")
            return
        # Use the client's own writer for its per-project local configuration.
        subprocess.run(["claude", "mcp", "add", "--transport", "stdio", "--scope", "local",
                        "patina", "--", config["command"], *config["args"]], cwd=root,
                       check=True, timeout=30)
        print("Start a new Claude Code session in the workspace.")
    else:
        home = Path(os.environ.get("CODEX_HOME") or Path.home() / ".codex")
        register_codex(home / "config.toml", config, args.install)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, TypeError, KeyError, IndexError, subprocess.SubprocessError) as exc:
        sys.exit(f"Registration check failed. {exc}")
