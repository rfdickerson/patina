"""Exercise registration with temporary settings. No client installations required."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
import register_mcp as registration

SERVER = Path(sys.argv.pop(1)).resolve()


class Registration(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="Patina's workspace ")
        self.addCleanup(directory.cleanup)
        self.workspace = Path(directory.name).resolve()
        self.home = self.workspace / "codex"
        self.config = self.home / "config.toml"
        self.env = dict(os.environ, CODEX_HOME=str(self.home), PYTHONUTF8="1")

    def run_helper(self, *args, success=True):
        result = subprocess.run([sys.executable, ROOT / "register_mcp.py", "--server", SERVER, *args],
                                cwd=self.workspace, env=self.env, capture_output=True,
                                encoding="utf-8", timeout=40)
        self.assertEqual(result.returncode == 0, success, result.stderr or result.stdout)
        return result.stdout if success else result.stderr

    def test_build_and_relocated_configs(self):
        if (ROOT / "CMakeLists.txt").is_file():
            registration.check_snippets(SERVER)
        for profile, count in (([], 9), (["--compact"], 6)):
            report = self.run_helper("--check", *profile)
            self.assertIn(f"{count} tools", report)
            self.assertIn("inline PNG and normal map", report)
            root = self.workspace / "Bâtiment 1"
            root.mkdir(exist_ok=True)
            custom = ["--root", root, *profile]
            expected = {"command": SERVER.as_posix(), "args": ["mcp", "--root", root.as_posix(), *profile]}
            toml = tomllib.loads(self.run_helper("--print", *custom))
            self.assertEqual(toml["mcp_servers"]["patina"], {**expected, "tool_timeout_sec": 600})
            data = json.loads(self.run_helper("--print", "--client", "claude", *custom))
            self.assertEqual(data, {"mcpServers": {"patina": {"type": "stdio", **expected}}})
            self.assertIn(f"{count} tools", self.run_helper("--check", *custom))
            self.assertFalse(list(root.iterdir()))
        self.assertFalse(self.home.exists())

    def test_fresh_codex_home_and_preflight(self):
        self.run_helper()
        self.run_helper("--install", "--root", self.workspace / "missing", success=False)
        self.run_helper("--install", "--check", success=False)
        self.assertFalse(self.home.exists())
        self.run_helper("--install")
        self.assertEqual(self.config.read_text(encoding="utf-8"), self.run_helper("--print"))

    def test_preserve_existing_settings_and_reject_conflicts(self):
        self.home.mkdir()
        original = b'\xef\xbb\xbf# My settings\r\n[mcp_servers.sculta]\r\ncommand = "sculta-mcp"\r\n'
        self.config.write_bytes(original)
        self.run_helper()
        self.assertEqual(self.config.read_bytes(), original)
        self.run_helper("--install")
        saved = self.config.read_bytes()
        self.assertTrue(saved.startswith(original))
        self.assertNotIn(b"\n", saved.replace(b"\r\n", b""))
        saved = saved.replace(b"tool_timeout_sec = 600", b"tool_timeout_sec = 900")
        self.config.write_bytes(saved)
        self.assertIn("Already registered", self.run_helper("--install"))
        self.assertIn("differs", self.run_helper("--install", "--compact", success=False))
        self.assertEqual(self.config.read_bytes(), saved)
        self.config.write_bytes(b"invalid toml")
        self.run_helper("--install", success=False)
        self.run_helper("--check")
        self.assertEqual(self.config.read_bytes(), b"invalid toml")

    def test_claude_install_uses_project_local_cli_after_preflight(self):
        args = ["register_mcp.py", "--client", "claude", "--server", str(SERVER),
                "--root", str(self.workspace), "--compact"]
        with patch.object(sys, "argv", args), patch.object(registration, "check") as preflight, \
                patch.object(subprocess, "run") as run:
            registration.main()
            run.assert_not_called()
            args.append("--install")
            preflight.side_effect = ValueError("failed preflight")
            with self.assertRaises(ValueError):
                registration.main()
            run.assert_not_called()
            preflight.side_effect = None
            registration.main()
            run.assert_called_once_with(
                ["claude", "mcp", "add", "--transport", "stdio", "--scope", "local",
                 "patina", "--", SERVER.as_posix(), "mcp", "--root", self.workspace.as_posix(),
                 "--compact"], cwd=self.workspace, timeout=30, check=True)
        self.assertFalse(list(self.workspace.iterdir()))


if __name__ == "__main__":
    unittest.main(verbosity=2)
