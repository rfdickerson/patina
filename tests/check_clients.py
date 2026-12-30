"""Opt-in Codex and Claude Code smoke tests, with temporary homes and no model account."""
import argparse
import base64
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading

sys.dont_write_bytecode = True
from check_claude import check_claude
from check_glb import Glb

ROOT = Path(__file__).resolve().parents[1]


def panel_calls(client):
    return [
        ("inspect", {"source": "examples/service-panel.glb", "part": "skin"}),
        ("eval", {"code": "settings resolution=256; paint coat part=skin color=#123456",
                  "preview": True, "view": "top", "size": 128, "out": [client + ".png"]}),
        ("export", {"paths": [client + ext for ext in (".glb", ".json", ".base.png")]}),
    ]


def check_codex(work, env, calls):
    # Direct app-server requests exercise the client's real MCP connection without a model turn.
    with subprocess.Popen(["codex", "app-server", "--stdio"], cwd=work, env=env, encoding="utf8",
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as proc:
        def rpc(method, params, serial=None):
            request = {"method": method, "params": params}
            if serial is not None:
                request["id"] = serial
            proc.stdin.write(json.dumps(request) + "\n")
            proc.stdin.flush()
            if serial is None:
                return
            for line in proc.stdout:
                reply = json.loads(line)
                if reply.get("id") == serial and "method" not in reply:
                    assert "error" not in reply, reply
                    return reply["result"]
            raise RuntimeError(f"Codex disconnected during {method}: {proc.stderr.read()[:1000]}")

        timer = threading.Timer(45, proc.kill)
        timer.start()
        try:
            rpc("initialize", {"clientInfo": {"name": "patina-test", "version": "1"},
                               "capabilities": {"experimentalApi": True}}, 1)
            rpc("initialized", {})
            thread = rpc("thread/start", {"ephemeral": True}, 2)["thread"]["id"]
            status = rpc("mcpServerStatus/list", {"threadId": thread, "serverName": "patina"}, 3)
            server, = status["data"]
            assert server["name"] == "patina" and "build" in server["tools"], str(server)[:500]
            for i, (name, args) in enumerate(calls, 4):
                result = rpc("mcpServer/tool/call", {"threadId": thread, "server": "patina",
                                                     "tool": name, "arguments": args}, i)
                assert not result.get("isError"), str(result)[:500]
                report = json.loads(result["content"][0]["text"])
                assert report == result["structuredContent"]
                if name == "inspect":
                    assert report["features"]["items"][0]["path"] == "Bay/Case/skin"
                if name == "eval":
                    image = result["content"][1]
                    assert image["mimeType"] == "image/png"
                    assert base64.b64decode(image["data"], validate=True) == (work/"codex.png").read_bytes()
        finally:
            proc.communicate()
            timer.cancel()
        assert proc.returncode == 0, proc.returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--client", choices=("codex", "claude", "both"), default="both")
    parser.add_argument("--server", type=Path)
    parser.add_argument("--compact", action="store_true")
    args = parser.parse_args()
    clients = ["codex", "claude"] if args.client == "both" else [args.client]
    with tempfile.TemporaryDirectory(prefix="Patina clients ") as directory:
        home = Path(directory).resolve()
        (home / ".codex").mkdir()
        work = home / "game project"
        (work / "examples").mkdir(parents=True)
        shutil.copyfile(ROOT/"examples/service-panel.glb", work/"examples/service-panel.glb")
        # Only inherit variables needed to find the runtimes, never API keys or client settings.
        env = {k: os.environ[k] for k in ("PATH", "SystemRoot", "PATHEXT", "COMSPEC") if k in os.environ}
        env.update(HOME=str(home), USERPROFILE=str(home), CODEX_HOME=str(home/".codex"),
                   CLAUDE_CONFIG_DIR=str(home/".claude"), CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC="1",
                   OPENAI_BASE_URL="http://127.0.0.1:1", PYTHONUTF8="1")
        def run(*cmd):
            return subprocess.check_output(cmd, cwd=work, env=env, encoding="utf8", timeout=45)

        for client in clients:
            print(run(client, "--version").strip(), flush=True)
            helper = [sys.executable, ROOT/"register_mcp.py", "--root", work, "--client", client]
            if args.server:
                helper.extend(["--server", args.server.resolve()])
            if args.compact:
                helper.append("--compact")
            run(*helper, "--install")
            calls = panel_calls(client)
            if client == "codex":
                check_codex(work, env, calls)
            else:
                status = run("claude", "mcp", "get", "patina")
                assert "Connected" in status, status
                check_claude(work, env, run(*helper, "--print"), calls)
            glb = Glb(work / (client + ".glb"))
            texture = glb.doc["materials"][0]["pbrMetallicRoughness"]["baseColorTexture"]
            assert glb.check_image(texture, work / (client + ".base.png")) == 256
            assert json.loads((work / (client + ".json")).read_bytes())["layers"][0]["color"] == "#123456"
            print(f"{client} registration, inspection, inline preview and export passed.", flush=True)
        if len(clients) == 2:
            for ext in (".glb", ".json", ".png", ".base.png"):
                assert (work / ("codex" + ext)).read_bytes() == (work / ("claude" + ext)).read_bytes(), ext
            print("Both clients produced identical GLBs, recipes, previews and base maps.")


if __name__ == "__main__":
    main()
