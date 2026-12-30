"""Run with python tests/test_opencl.py PATH_TO_PATINA [--cpu-only]."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


MODEL = Path(__file__).resolve().parents[1] / "examples" / "relay.glb"
STEPS = {
    "raw": "settings resolution=256 ao_radius_m=0 ao_samples=3; paint coat all=true grime=.8 width_m=.13",
    "post": "settings ao_radius_m=.2",
    "pre": "paint shadow all=true mask=exposure mask_range=[1,.3] color=#405060",
    # Cross two 131072-texel dispatch boundaries in the middle of a row.
    "odd": "settings resolution=513 ao_radius_m=.17 ao_samples=5",
    "repeat": "settings resolution=256 ao_radius_m=.2 ao_samples=3",
}
SUFFIXES = (".ao.png", ".orm.png", ".glb")


class OpenCL(unittest.TestCase):
    def test_backend_selection(self):
        # Request a real map. A recipe-only eval can skip baking.
        def run(backend):
            env = dict(os.environ, PATINA_AO_LOG="1")
            if backend is None:
                env.pop("PATINA_AO_BACKEND", None)
            else:
                env["PATINA_AO_BACKEND"] = backend
            with tempfile.TemporaryDirectory(prefix="patina-ao-") as root:
                return subprocess.run([EXE, "eval", MODEL, "--code", STEPS["odd"], "--out", "map.ao.png"],
                                      cwd=root, capture_output=True, encoding="utf8", timeout=60, env=env)

        default = run(None)
        self.assertEqual(default.returncode, 0, default.stderr)
        self.assertEqual(default.stderr, "")
        self.assertEqual(json.loads(default.stdout)["resolution"], 513)
        unknown = run("unknown")
        self.assertNotEqual(unknown.returncode, 0)
        self.assertIn("PATINA_AO_BACKEND", json.loads(unknown.stderr)["error"])
        automatic = run("auto")
        self.assertEqual(automatic.returncode, 0, automatic.stderr)
        self.assertEqual(json.loads(automatic.stdout), json.loads(default.stdout))
        if CPU_ONLY:
            forced = run("opencl")
            self.assertNotEqual(forced.returncode, 0)
            self.assertIn("PATINA_OPENCL=ON", json.loads(forced.stderr)["error"])
        else:
            self.assertIn("Patina AO: OpenCL on", automatic.stderr)

    def session(self, backend):
        # Use identical relative paths in independent roots so all diagnostics can be compared.
        tmp = tempfile.TemporaryDirectory(prefix="patina-ao-")
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        shutil.copyfile(MODEL, root / MODEL.name)
        messages = [
            dict(id=0, method="initialize", params={"protocolVersion": "2025-06-18"}),
            dict(method="notifications/initialized"),
        ]
        for name, code in STEPS.items():
            args = dict(code=code, out=[name + suffix for suffix in SUFFIXES])
            if name == "raw":
                args["source"] = MODEL.name
            messages.append(dict(id=name, method="tools/call", params=dict(name="eval", arguments=args)))
        stream = "".join(json.dumps(dict(jsonrpc="2.0", **msg)) + "\n" for msg in messages)
        child = subprocess.run([EXE, "mcp", "--root", root], input=stream, capture_output=True,
                               encoding="utf8", timeout=120,
                               env=dict(os.environ, PATINA_AO_BACKEND=backend, PATINA_AO_LOG="1"))
        self.assertEqual(child.returncode, 0, child.stderr)
        replies = [json.loads(line) for line in child.stdout.splitlines()]
        self.assertEqual([r["id"] for r in replies], [0, *STEPS], child.stderr)
        reports = {}
        for reply in replies[1:]:
            name = reply["id"]
            self.assertNotIn("error", reply)
            result = reply["result"]
            report = result["structuredContent"]
            self.assertFalse(result["isError"], f"{backend} {name} failed: {report}")
            self.assertFalse(report["cacheHit"])
            reports[name] = report
        dispatches = {"opencl": len(STEPS), "auto": 1, "cpu": 0}[backend]
        self.assertEqual(child.stderr.count("Patina AO: OpenCL on"), dispatches, child.stderr)

        self.assertAlmostEqual(reports["raw"]["atlas"]["meshMaps"]["ao_radius_m"], .1)
        self.assertEqual(reports["odd"]["resolution"], 513)
        self.assertEqual(reports["odd"]["atlas"]["meshMaps"]["ao_samples"], 5)
        self.assertGreater(reports["pre"]["atlas"]["maskTexels"]["1"], 0)
        self.assertEqual(reports["repeat"]["atlas"], reports["pre"]["atlas"])
        # Increasing the radius must change visibility. The color-only mask preserves
        # raw visibility but uses the prepass with byte rounding and a white ORM background.
        post = (root / "post.ao.png").read_bytes()
        self.assertTrue((root / "raw.ao.png").read_bytes() != post, "AO radius had no effect")
        self.assertTrue((root / "pre.orm.png").read_bytes() != (root / "post.orm.png").read_bytes(),
                        "Exposure prepass had no effect on ORM")
        self.assertTrue((root / "pre.ao.png").read_bytes() == post, "Exposure changed raw AO")
        for suffix in SUFFIXES:
            self.assertTrue((root / ("pre" + suffix)).read_bytes() ==
                            (root / ("repeat" + suffix)).read_bytes(), f"{backend} repeat{suffix}")
        return root, reports

    def test_ao_parity(self):
        if CPU_ONLY:
            self.skipTest("CPU-only build")
        cpu, reference = self.session("cpu")
        for backend in ("opencl", "auto"):
            gpu, actual = self.session(backend)
            for name in STEPS:
                with self.subTest(backend=backend, step=name):
                    self.assertEqual(reference[name], actual[name])
                    for suffix in SUFFIXES:
                        file = name + suffix
                        self.assertTrue((cpu / file).read_bytes() == (gpu / file).read_bytes(),
                                        f"{backend} output differs from CPU in {file}")


if __name__ == "__main__":
    EXE = Path(sys.argv.pop(1)).resolve()
    CPU_ONLY = "--cpu-only" in sys.argv
    if CPU_ONLY:
        sys.argv.remove("--cpu-only")
    unittest.main()
