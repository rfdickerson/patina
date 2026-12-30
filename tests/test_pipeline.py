"""Exercise declarative builds using a small paired mesh with a raised hatch."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from test_patina import EXE, command
from test_projection_diagnostics import panels


class Pipeline(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=EXE.parent, prefix="game pipeline ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.out = self.root/"built"
        self.file = self.root/"assets/pipeline.json"
        self.file.parent.mkdir()
        panels(self.file.parent/"low.glb")
        panels(self.file.parent/"high.glb", z=.008)
        self.plan = dict(version=1, source="low.glb", bake=dict(resolution=256, size=64),
                         targets=[dict(name="preview"), dict(name="game")])

    def build(self, *args, success=True):
        self.file.write_text(json.dumps(self.plan), encoding="utf8")
        return command("build", self.file, *args, success=success)

    def test_schema_and_invalid_inputs(self):
        schema = command("schema", "pipeline")
        self.assertEqual(schema, command("inspect", "--topic", "pipeline")["schema"])
        self.assertIn("targets", schema["required"])
        self.assertFalse(schema["additionalProperties"])
        for args in [(), ("--target", "unknown", "--dry-run"), ("--dry-run", "--out", self.out)]:
            with self.subTest(args=args):
                self.build(*args, success=False)
        valid = self.plan
        for bad in [dict(version=2), dict(source=""), dict(targets=[]), dict(targets=[{}]),
                    dict(targets=[dict(name="Game"), dict(name="game")]),
                    dict(targets=[dict(name=str(i)) for i in range(9)]),
                    dict(targets=[dict(name="game", out="override")]), dict(steps=[]),
                    dict(bake=dict(dds="yes")), dict(bake=dict(resolution=128)),
                    dict(checks=dict(max_triangles=-1)), dict(checks=dict(require_normals=True)),
                    *(dict(targets=[dict(name=name)]) for name in
                      ("../unsafe", "a/b", "a\\b", ".hidden", "-bad", "a"*65, "CON", "Lpt1"))]:
            with self.subTest(bad=bad):
                self.plan = {**valid, **bad}
                self.build("--out", self.out, success=False)
                self.assertFalse(self.out.exists())

    def test_duplicate_settings_and_aliased_output(self):
        self.file.write_text(json.dumps(self.plan).replace('"size": 64', '"size": 64, "size": 128'),
                             encoding="utf8")
        error = command("build", self.file, "--dry-run", success=False)
        self.assertIn("Duplicate", error)
        self.assertIn("size", error)
        # Normalize the path before checking for existing content, even for nonexistent parents.
        self.out.mkdir()
        (self.out/"keep.txt").write_text("keep", encoding="utf8")
        self.build("--out", self.root/"missing"/".."/self.out.name, success=False)
        self.assertEqual(list(self.out.iterdir()), [self.out/"keep.txt"])

    def test_variants_and_bake_parity(self):
        recipe = self.file.parent/"finish.json"
        layer = dict(name="paint", select=dict(part="hatch"), color="#336688")
        recipe.write_text(json.dumps(dict(layers=[layer])), encoding="utf8")
        self.plan.update(recipe_file="finish.json", checks=dict(max_triangles=4, max_warnings=1))
        self.plan["targets"][1].update(
            high_source="high.glb", code="set paint color=#FF7711",
            bake=dict(godot=True, mesh_maps=True, dds=True, match_parts=True,
                      max_projection_miss=0, cage_m=.01),
            checks=dict(require_normal=True, require_displacement=True))
        self.plan["targets"].append(dict(name="mobile", bake=dict(resolution=512)))
        self.file.write_text(json.dumps(self.plan), encoding="utf8")
        before = set(self.root.rglob("*"))
        trial = self.build("--dry-run")
        self.assertTrue(trial["dry_run"])
        self.assertEqual(set(self.root.rglob("*")), before)
        report = self.build("--out", self.out)
        self.assertFalse(report["dry_run"])
        self.assertEqual(json.loads((self.out/"build.json").read_bytes()), report)
        self.assertEqual([t["name"] for t in report["targets"]], ["preview", "game", "mobile"])
        self.assertEqual([t["resolution"] for t in report["targets"]], [256, 256, 512])
        for planned, target in zip(trial["targets"], report["targets"]):
            folder = self.out/target["name"]
            manifest = json.loads((folder/"manifest.json").read_bytes())
            self.assertCountEqual(target["files"], [p.name for p in folder.iterdir()])
            for key in ("triangles", "resolution", "normalMap", "displacementMap", "lint", "files"):
                self.assertEqual(planned[key], target[key])
                self.assertEqual(target[key], manifest[key])
            self.assertEqual(manifest["checked"], "texels")
            self.assertEqual(manifest["lint"][0]["code"], "boundaryEdges")
            game = target["name"] == "game"
            self.assertEqual(target["normalMap"], game)
            self.assertEqual(target["displacementMap"], game)
            finish = json.loads((folder/"recipe.json").read_bytes())
            self.assertEqual(finish["layers"][0]["color"], "#FF7711" if game else "#336688")
        # Replay the exported finish with the existing one-shot CLI.
        game = self.out/"game"
        direct = self.root/"direct"
        baked = command("bake", self.file.parent/"low.glb", "--high-source", self.file.parent/"high.glb",
                        "--recipe", game/"recipe.json", "--match-parts", "--max-projection-miss", "0",
                        "--cage-m", "0.01", "--godot", "--dds", "--mesh-maps", "--size", "64", "--out", direct)
        self.assertCountEqual(baked["files"], report["targets"][1]["files"])
        for name in ("model.glb", "baseColor.png", "normal.png", "displacement.png", "ao.png",
                     "normal.dds", "patina_import.gd", "preview.png"):
            self.assertEqual((game/name).read_bytes(), (direct/name).read_bytes(), name)
        self.build("--out", self.out, success=False)
        self.assertEqual(json.loads((self.out/"build.json").read_bytes()), report)

    def test_failed_checks_block_all_outputs(self):
        for check, value, measured in [("max_triangles", 3, 4), ("max_warnings", 0, 1),
                                       ("require_normal", True, False), ("require_displacement", True, False)]:
            with self.subTest(check=check):
                self.plan["targets"][1]["checks"] = {check: value}
                self.file.write_text(json.dumps(self.plan), encoding="utf8")
                result = subprocess.run([EXE, "build", self.file, "--out", self.out],
                                        capture_output=True, timeout=30)
                self.assertNotEqual(result.returncode, 0)
                self.assertFalse(result.stdout)
                error = json.loads(result.stderr)
                self.assertIn("game", error["error"])
                self.assertIn(check, error["error"])
                self.assertEqual((error["target"], error["check"]), ("game", check))
                self.assertEqual((error["expected"], error["actual"]), (value, measured))
                self.assertFalse(self.out.exists())

    def test_projection_failure_and_selective_rebuild(self):
        self.plan.update(high_source="high.glb", checks=dict(require_displacement=True))
        self.plan["bake"].update(match_parts=True, max_projection_miss=0, cage_m=.01)
        self.plan["targets"][1]["bake"] = dict(cage_m=.001)
        for args in [("--dry-run",), ("--out", self.out)]:
            error = self.build(*args, success=False)
            self.assertIn("game", error)
            self.assertIn("Robot/hatch", error)
            self.assertIn("max_projection_miss", error)
            self.assertFalse(self.out.exists())
        failed = subprocess.run([EXE, "build", self.file, "--target", "game", "--dry-run"],
                                capture_output=True, timeout=30)
        details = json.loads(failed.stderr)
        self.assertEqual(details["part"], "Robot/hatch")
        self.assertEqual(details["check"], "max_projection_miss")
        self.assertEqual((details["actual"], details["expected"]), (1, 0))
        passed, = self.build("--target", "preview", "--out", self.out)["targets"]
        self.assertEqual(passed["name"], "preview")
        self.assertTrue((self.out/"preview/displacement.png").exists())
        self.assertFalse((self.out/"game").exists())


if __name__ == "__main__":
    unittest.main()
