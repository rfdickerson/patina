"""High-to-low diagnostics on paired and deliberately misnamed hard-surface parts."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from test_patina import EXE, command, mesh_fixture, pixels


def panels(path, *, root="Robot", hatch="hatch", z=0, offset=0):
    # Each square has two primitives under a single path. The geometry is instanced
    # so names must come from nodes rather than mesh or primitive indices.
    # Overhang the receiving surface slightly so edge-rounding does not create unrelated misses.
    a, b = (-.125, 1.125) if path.stem == "high" else (0, 1)
    data = struct.pack("<18f", a, a, 0, b, a, 0, a, b, 0, b, a, 0, b, b, 0, a, b, 0)
    doc = dict(asset=dict(version="2.0"), scenes=[dict(nodes=[0])],
               nodes=[dict(name=root, children=[1, 2]), dict(name="body", mesh=0),
                      dict(name=hatch, mesh=0, translation=[2+offset, 0, z])],
               meshes=[dict(primitives=[dict(attributes=dict(POSITION=i)) for i in range(2)])],
               buffers=[dict(byteLength=len(data))], bufferViews=[dict(buffer=0, byteLength=len(data))],
               accessors=[dict(bufferView=0, byteOffset=i*36, count=3, type="VEC3", componentType=5126,
                               min=[a, a, 0], max=[b, b, 0]) for i in range(2)])
    meta = json.dumps(doc).encode()
    meta += b" " * (-len(meta) % 4)
    path.write_bytes(struct.pack("<4sIII4s", b"glTF", 2, 28+len(meta)+len(data), len(meta), b"JSON") +
                     meta + struct.pack("<I4s", len(data), b"BIN\0") + data)


class ProjectionDiagnostics(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=EXE.parent)
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.low, self.high = self.root/"low.glb", self.root/"high.glb"
        panels(self.low)
        self.args = (self.low, "--resolution", "256", "--high-source", self.high)

    def displacement(self, path):
        png = path.read_bytes()
        self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(struct.unpack_from(">IIBB", png, 16), (256, 256, 16, 0))
        return [struct.unpack(">256H", row) for row in pixels(path, bytes_per_pixel=2)]

    def test_signed_displacement_and_preview(self):
        # Parallel faces have identical normals even when the hatch moves.
        # Recipe grain may perturb those normals but must not move the surface.
        cage = 1/32
        for offset in (-1/128, 0, 1/128):
            with self.subTest(offset=offset):
                panels(self.high, z=offset)
                raw = self.root/f"{offset}.displacement.png"
                view = self.root/f"{offset}.png"
                report = command("eval", *self.args, "--cage-m", str(cage), "--match-parts",
                                 "--code", "paint finish all=true bump_m=.002 scale_m=.1",
                                 "--part", "hatch", "--view", "front", "--size", "64",
                                 "--channel", "displacement", "--out", raw, "--out", view)
                meta = report["atlas"]["displacement"]
                self.assertEqual(meta["zeroCode"], 32768)
                self.assertAlmostEqual(meta["metersPerCode"], cage/32767, delta=1e-12)
                self.assertAlmostEqual(meta["min_m"], min(0, offset))
                self.assertAlmostEqual(meta["max_m"], max(0, offset))
                code = 32768 + round(32767 * offset/cage)
                self.assertEqual({v for row in self.displacement(raw) for v in row}, {32768, code})
                self.assertEqual(list(pixels(view))[32][96:99], bytes([round(255*code/65535)]) * 3)

    def test_displacement_package_misses_and_padding(self):
        # The donor covers the left half of each scanline on the receiving triangle.
        mesh_fixture(self.low, [(0,0,0), (1,0,0), (0,1,0)], [(.125,.125), (.875,.125), (.125,.875)])
        mesh_fixture(self.high, [(0,0,.01), (.5,0,.01), (0,1,.01)])
        args = (*self.args, "--uv-mode", "preserve", "--uv-padding", "3")
        dest = self.root/"package"
        report = command("bake", *args, "--size", "64", "--out", dest)
        self.assertGreater(report["atlas"]["projection"]["missedTexels"], 0)
        self.assertIn("displacement.png", json.loads((dest/"manifest.json").read_bytes())["files"])
        raw = self.root/"export.displacement.png"
        command("export", *args, "--out", raw)
        self.assertEqual(raw.read_bytes(), (dest/"displacement.png").read_bytes())
        atlas = self.displacement(raw)
        self.assertAlmostEqual(atlas[64][64], 49152, delta=1)
        self.assertEqual(atlas[64][30], atlas[64][64])  # two pixels into the UV gutter
        self.assertEqual(atlas[64][180], 32768)  # inside the chart, outside the donor
        self.assertEqual(atlas[220][220], 32768)  # unused atlas

    def test_displacement_requires_high_source(self):
        for tool, options, name in (("export", (), "missing.displacement.png"),
                                    ("preview", ("--channel", "displacement"), "missing.png")):
            path = self.root/name
            error = command(tool, self.low, "--resolution", "256", *options, "--out", path,
                            success=False)
            self.assertIn("high_source", error)
            self.assertFalse(path.exists())

    def test_conservative_edges_on_identical_geometry(self):
        # Perimeter texels clamp onto triangle edges. A rounded world-space
        # position used to miss 184 rays here, 17 on the small bolts alone.
        panel = Path(__file__).resolve().parents[1] / "examples/service-panel.glb"
        report = command("validate", panel, "--high-source", panel, "--resolution", "256",
                         "--match-parts", "--max-projection-miss", "0")
        rays = report["atlas"]["projection"]
        self.assertEqual(rays["missedTexels"], 0)
        self.assertGreater(rays["byPart"]["Bay/Hardware/bolts"]["hitTexels"], 0)
        self.assertEqual(rays["crossPartTexels"], 0)

    def test_shared_outline_transfers_tilt_across_different_triangulation(self):
        # The donor has the same outline from above but a sloping surface
        # split into two facets. Every sample must receive the donor normal.
        a, b, c = (2, 0, 0), (4.5, 1.5, 0), (1.75, 3.125, 0)
        mesh_fixture(self.low, [a, b, c], [(.065, .067), (.718, .232), (.124, .825)])
        raised = (b[0], b[1], 1/64)
        mid = tuple((x+y)/2 for x, y in zip(raised, c))
        mesh_fixture(self.high, [a, raised, mid, a, mid, c])
        report = command("validate", *self.args, "--uv-mode", "preserve", "--match-parts",
                         "--max-projection-miss", "0")
        rays = report["atlas"]["projection"]
        self.assertEqual(rays["missedTexels"], 0)
        self.assertGreater(rays["hitTexels"], 0)
        self.assertEqual(rays["changedTexels"], rays["hitTexels"])

    def test_precision_retry_respects_cage_boundary(self):
        # Even a donor just a few float steps outside the cage is not a hit.
        for z in (-.02000001, .02000001):
            with self.subTest(z=z):
                panels(self.high, z=z)
                report = command("eval", *self.args, "--match-parts", "--strict", "--cage-m", "0.02")
                rays = report["atlas"]["projection"]["byPart"]
                self.assertEqual(rays["Robot/hatch"]["missFraction"], 1)
                self.assertEqual(rays["Robot/body"]["missFraction"], 0)

    def test_missing_pair_and_cross_part_overlay(self):
        panels(self.high, hatch="replacement")
        preview = ("--part", "hatch", "--channel", "issues", "--size", "64", "--view", "front")
        layout = command("validate", *self.args, "--match-parts")
        self.assertEqual(layout["checked"], "layout")
        self.assertEqual(layout["atlas"]["projection"]["unmatchedParts"], ["Robot/hatch"])
        self.assertIn("unmatchedProjectionParts", {e["code"] for e in layout["lint"]})

        for match, key, color, warning in [
                (["--match-parts"], "missedTexels", "magenta", "projectionMisses"),
                ([], "crossPartTexels", "cyan", "crossPartProjectionHits")]:
            dest = self.root/(color+".png")
            report = command("eval", *self.args, *match, *preview, "--strict", "--out", dest)
            rays = report["atlas"]["projection"]
            self.assertEqual(set(rays["byPart"]), {"Robot/body", "Robot/hatch"})
            for field in ("hitTexels", "missedTexels", "crossPartTexels", "changedTexels"):
                self.assertEqual(rays[field], sum(p[field] for p in rays["byPart"].values()))
            self.assertGreater(rays[key], 0)
            self.assertEqual(rays["byPart"]["Robot/hatch"][key], rays[key])
            self.assertEqual(rays["byPart"]["Robot/hatch"]["missFraction"], int(bool(match)))
            self.assertEqual(rays["byPart"]["Robot/body"]["missFraction"], 0)
            self.assertEqual(rays["unmatchedParts"], ["Robot/hatch"] if match else [])
            self.assertIn((warning, rays[key]), {(e["code"], e["count"]) for e in report["lint"]})
            r, g, b = list(pixels(dest))[32][96:99]
            self.assertEqual((r > 190, g > 190, b > 190), (bool(match), not match, True))

        error = command("eval", *self.args, "--match-parts", "--max-projection-miss", "0.99",
                        success=False)
        self.assertIn("Robot/hatch", error)
        panels(self.high, root="Other")
        error = command("eval", *self.args, "--match-parts", "--strict", success=False)
        self.assertIn("Robot/", error)

    def test_threshold_applies_per_part_before_publication(self):
        panels(self.high, z=.05)
        args = (*self.args, "--match-parts")
        report = command("eval", *args, "--strict")
        rays = report["atlas"]["projection"]
        self.assertEqual(rays["unmatchedParts"], [])
        self.assertLess(rays["missFraction"], .75)
        self.assertEqual(rays["byPart"]["Robot/hatch"]["missFraction"], 1)
        dest = self.root/"rejected"
        error = command("bake", *args, "--max-projection-miss", "0.75", "--out", dest, success=False)
        self.assertIn("Robot/hatch", error)
        self.assertFalse(dest.exists())
        passed = command("validate", *args, "--max-projection-miss", "0", "--cage-m", "0.1")
        self.assertEqual(passed["checked"], "texels")
        self.assertEqual(passed["atlas"]["projection"]["missedTexels"], 0)
        for value in ("-1", "1.1"):
            command("eval", *args, "--max-projection-miss", value, success=False)
        self.assertIn("high_source", command("eval", self.low, "--max-projection-miss", "0",
                                             success=False))

    def test_cached_limits_and_session_rollback(self):
        panels(self.high, offset=.5)
        calls = [
            ("eval", dict(source="low.glb", high_source="high.glb", match_parts=True,
                          resolution=256, max_projection_miss=.75)),
            ("eval", dict(max_projection_miss=0, out=["rejected.glb"])),
            ("inspect", {}),
            ("eval", dict(max_projection_miss=.8)),
            ("eval", dict(max_projection_miss=1)),
            ("inspect", {}),
            ("tx", dict(action="undo")),
        ]
        requests = [dict(method="initialize", params={"protocolVersion": "2025-06-18"})]
        requests += [dict(method="tools/call", params=dict(name=name, arguments=args))
                     for name, args in calls]
        lines = "".join(json.dumps(dict(msg, jsonrpc="2.0", id=i))+"\n"
                        for i, msg in enumerate(requests, 1))
        result = subprocess.run([EXE, "mcp", "--root", self.root], text=True, input=lines,
                                capture_output=True, check=True, timeout=30)
        replies = [json.loads(line)["result"] for line in result.stdout.splitlines()[1:]]
        self.assertEqual([r["isError"] for r in replies], [False, True] + [False]*5)
        initial, failed, active, relaxed, cleared, state, undo = [r["structuredContent"] for r in replies]
        self.assertEqual(initial["checked"], "texels")
        self.assertIn("Robot/hatch", failed["error"])
        self.assertFalse((self.root/"rejected.glb").exists())
        self.assertEqual(active["max_projection_miss"], .75)
        self.assertTrue(relaxed["cacheHit"] and cleared["cacheHit"])
        self.assertNotIn("max_projection_miss", state)
        self.assertEqual(undo["max_projection_miss"], .8)


if __name__ == "__main__":
    unittest.main()
