"""Check the built Windows Patina server, or register it in Codex with --install.

Run with Python 3.11+ after build.cmd. No external packages required.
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
BUILD = ROOT / "build/patina"
SERVER = BUILD / ("patina.exe" if os.name == "nt" else "patina")
EXPECTED = {"command": SERVER.as_posix(), "args": ["mcp", "--root", ROOT.as_posix()]}


def check(config):
    """Exercise discovery, part selection, strict bake and inline preview over stdio."""
    if config != EXPECTED or not SERVER.is_file():
        raise ValueError("Build Patina first and check build/patina/patina-mcp.toml.")
    messages = [
        {"id": 1, "method": "initialize", "params": {
            "protocolVersion": "2025-06-18", "capabilities": {},
            "clientInfo": {"name": "patina-registration", "version": "1"}}},
        {"method": "notifications/initialized"},
        {"id": 2, "method": "tools/list"},
        {"id": 3, "method": "tools/call", "params": {"name": "inspect", "arguments": {
            "source": "examples/service-panel.glb", "part": "skin"}}},
        {"id": 4, "method": "tools/call", "params": {"name": "eval", "arguments": {
            "code": "settings resolution=256; decal id part=skin kind=text text=07 height_m=.002",
            "preview": True, "strict": True, "view": "top", "size": 128}}},
    ]
    data = "".join(json.dumps(dict(jsonrpc="2.0", **m)) + "\n" for m in messages)
    # An unrelated working directory verifies that root-relative files still resolve.
    proc = subprocess.run([config["command"], *config["args"]], input=data, cwd=BUILD,
                          encoding="utf-8", capture_output=True, timeout=30, check=True)
    replies = [json.loads(line) for line in proc.stdout.splitlines()]
    if [r["id"] for r in replies] != [1, 2, 3, 4]:
        raise ValueError("Unexpected MCP response sequence.")
    for reply in replies:
        if "error" in reply or reply["result"].get("isError"):
            raise ValueError("Patina failed MCP request " + str(reply["id"]))
    hello, listing, part, finish = (r["result"] for r in replies)
    tools = {t["name"] for t in listing["tools"]}
    required = {"inspect", "eval", "preview", "export", "imagegen", "bake", "validate", "tx"}
    if not required <= tools or part["structuredContent"]["features"]["total"] != 1:
        raise ValueError("Missing tools or expected model part.")
    report = finish["structuredContent"]
    image = base64.b64decode(finish["content"][1]["data"], validate=True)
    if (not image.startswith(b"\x89PNG\r\n\x1a\n") or not report["normalMap"]
            or report["atlas"]["decalTexels"][0] <= 0):
        raise ValueError("Failed decal, normal map or preview validation.")
    print(f"Patina {hello['serverInfo']['version']} passed. {len(tools)} tools, "
          f"{report['atlas']['decalTexels'][0]} painted texels, inline PNG and normal map.")


def parse(raw):
    return tomllib.loads(raw.decode("utf-8-sig"))


def register(path, install):
    original = path.read_bytes()
    current = parse(original)
    servers = current.get("mcp_servers", {})
    if "patina" in servers:
        if servers["patina"] != EXPECTED:
            raise ValueError("An existing Patina entry differs. No changes made.")
        check(servers["patina"])
        print(f"Already registered in {path}.")
        return
    snippet = (BUILD / "patina-mcp.toml").read_text(encoding="utf-8").strip()
    newline = "\r\n" if b"\r\n" in original else "\n"
    addition = ("\n\n" + snippet + "\n").replace("\n", newline).encode("utf-8")
    merged = parse(original + addition)
    if merged != {**current, "mcp_servers": {**servers, "patina": EXPECTED}}:
        raise ValueError("The proposed edit would change unrelated settings.")
    check(merged["mcp_servers"]["patina"])
    if not install:
        print(f"Preflight passed. Use --install to add Patina to {path}.")
        return
    # Append only. Lock the original and the new bytes and refuse concurrent edits.
    with path.open("r+b", buffering=0) as stream:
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
    saved = parse(path.read_bytes())["mcp_servers"]
    if saved.get("sculta") != servers.get("sculta"):
        raise ValueError("Sculta settings changed concurrently. Check the config.")
    check(saved["patina"])
    print(f"Registered Patina in {path}. Start a new Codex session.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", action="store_true", help="Save after a successful check.")
    parser.add_argument("--check", action="store_true", help="Test the local server without reading client settings.")
    args = parser.parse_args()
    home = Path(os.environ.get("CODEX_HOME") or Path.home() / ".codex")
    try:
        if args.check:
            check(parse((BUILD / "patina-mcp.toml").read_bytes())["mcp_servers"]["patina"])
        else:
            register(home / "config.toml", args.install)
    except (OSError, ValueError, KeyError, IndexError, subprocess.SubprocessError) as exc:
        sys.exit(f"Registration check failed. {exc}")
