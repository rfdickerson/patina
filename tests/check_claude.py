"""Run Claude Code against real Patina tools and a loopback-only Messages fixture."""
import base64
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import secrets
import subprocess
import threading


def response(model, calls, step):
    """Send one scripted tool request per turn to exercise the client's MCP session."""
    if step < len(calls):
        name, args = calls[step]
        block = dict(type="tool_use", id=f"toolu_{step}", name=name, input={})
        delta = dict(type="input_json_delta", partial_json=json.dumps(args))
        reason = "tool_use"
    else:
        block = dict(type="text", text="")
        delta = dict(type="text_delta", text="Done")
        reason = "end_turn"
    message = dict(type="message", id=f"msg_{step}", role="assistant", model=model, content=[],
                   stop_reason=None, stop_sequence=None, usage=dict(input_tokens=1, output_tokens=1))
    events = [
        dict(type="message_start", message=message),
        dict(type="content_block_start", index=0, content_block=block),
        dict(type="content_block_delta", index=0, delta=delta),
        dict(type="content_block_stop", index=0),
        dict(type="message_delta", delta=dict(stop_reason=reason, stop_sequence=None),
             usage=dict(output_tokens=1)),
        dict(type="message_stop"),
    ]
    return "".join(f"event: {e['type']}\ndata: {json.dumps(e)}\n\n" for e in events).encode()


def check_claude(work, env, config, panel_calls):
    """Use the caller's isolated home, workspace and Patina-only configuration."""
    calls = [("mcp__patina__" + name, args) for name, args in panel_calls]
    key = secrets.token_hex(24)
    requests = []

    class Messages(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_POST(self):
            if self.path.split("?")[0] != "/v1/messages" or self.headers.get("x-api-key") != key:
                self.send_error(404)
                return
            data = json.loads(self.rfile.read(int(self.headers["Content-Length"])))
            body = response(data["model"], calls, len(requests))
            requests.append(data)
            self.send_response(200)
            self.send_header("Content-Type", "text/event-stream")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    with ThreadingHTTPServer(("127.0.0.1", 0), Messages) as api:
        thread = threading.Thread(target=api.serve_forever, daemon=True)
        thread.start()
        try:
            child = subprocess.run([
                "claude", "--bare", "-p", "Run the Patina panel smoke test.",
                "--strict-mcp-config", "--mcp-config", config, "--no-session-persistence",
                "--tools", "", "--allowedTools", ",".join(name for name, _ in calls),
                "--permission-mode", "dontAsk", "--setting-sources", "", "--disable-slash-commands",
            ], cwd=work, env={**env, "ANTHROPIC_API_KEY": key, "ENABLE_TOOL_SEARCH": "false",
                              "ANTHROPIC_BASE_URL": f"http://127.0.0.1:{api.server_port}",
                              "CLAUDE_CODE_PROVIDER_MANAGED_BY_HOST": "1",
                              "CLAUDE_CODE_DISABLE_NONESSENTIAL_TRAFFIC": "1"},
                stdin=subprocess.DEVNULL, capture_output=True, encoding="utf8", timeout=45)
        finally:
            api.shutdown()
            thread.join()

    assert child.returncode == 0 and child.stdout.strip() == "Done", (child.stdout, child.stderr)
    assert len(requests) == len(calls) + 1, len(requests)
    available = {t["name"] for t in requests[0]["tools"]}
    assert {name for name, _ in calls} <= available, available
    results = []
    for i, data in enumerate(requests[1:]):
        result, = [b for b in data["messages"][-1]["content"] if b["type"] == "tool_result"]
        assert result["tool_use_id"] == f"toolu_{i}" and not result.get("is_error"), str(result)[:500]
        results.append(result["content"])
    assert "Bay/Case/skin" in str(results[0])
    image, = [b["source"] for b in results[1] if b["type"] == "image"]
    assert image["media_type"] == "image/png"
    preview = base64.b64decode(image["data"], validate=True)
    assert preview.startswith(b"\x89PNG\r\n\x1a\n") and preview == (work/"claude.png").read_bytes()
