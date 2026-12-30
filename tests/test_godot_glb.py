"""Check UV channel routing, sampler state and tangent frames in exported GLBs."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from check_glb import Glb

EXE = Path(sys.argv.pop(1)).resolve()


def fixture(path, uv_count=3):
    # Reflected node, mirrored diagonal paint UVs, distinct lightmap and detail UVs.
    # The source tangent is correct for the paint UVs, but not for the generated atlas.
    uv_sets = [
        [(0.125, 0.375), (0.625, 0.875), (0.375, 0.125)],
        [(0.25, 0.25), (0.75, 0.25), (0.25, 0.75)],
        [(0, 1), (1, 1), (0, 0)],
    ][:uv_count]
    attrs = {"POSITION": [(0, 0, 0), (2, 0, 0), (0, 1, 0)],
             "NORMAL": [(0, 0, 1)] * 3,
             "TANGENT": [(0.5**0.5, 0.5**0.5, 0, -1)] * 3}
    attrs.update({f"TEXCOORD_{i}": uv for i, uv in enumerate(uv_sets)})
    data, views, accessors = bytearray(), [], []
    for values in attrs.values():
        width = len(values[0])
        views.append(dict(buffer=0, byteOffset=len(data), byteLength=12 * width))
        accessors.append(dict(bufferView=len(views) - 1, componentType=5126, count=3,
                              type=f"VEC{width}"))
        for row in values:
            data.extend(struct.pack(f"<{width}f", *row))
    accessors[0].update(min=[0, 0, 0], max=[2, 1, 0])
    primitive = dict(attributes={name: i for i, name in enumerate(attrs)})
    doc = dict(asset=dict(version="2.0"), scenes=[dict(nodes=[0])],
               nodes=[dict(mesh=0, scale=[-1, 1, 1])], meshes=[dict(primitives=[primitive])],
               buffers=[dict(byteLength=len(data))], bufferViews=views, accessors=accessors)
    meta = json.dumps(doc).encode()
    meta += b" " * (-len(meta) % 4)
    path.write_bytes(struct.pack("<4sIII4s", b"glTF", 2, 28 + len(meta) + len(data), len(meta), b"JSON")
                     + meta + struct.pack("<I4s", len(data), b"BIN\0") + data)
    return uv_sets


class GodotGlb(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=EXE.parent)
        self.addCleanup(tmp.cleanup)
        self.work = Path(tmp.name)
        self.src = self.work / "source.glb"
        self.uv = fixture(self.src)

    def export(self, name, *options, package=False):
        dest = self.work / (name if package else name + ".glb")
        command = [EXE, "bake" if package else "export", self.src, "--resolution", "256",
                   *options, "--out", dest]
        if package:
            command += ["--size", "64"]
        run = subprocess.run(command, capture_output=True, timeout=30)
        self.assertEqual(run.returncode, 0, run.stderr)
        glb = Glb(dest / "model.glb" if package else dest)
        report = json.loads(run.stdout)
        if "--godot" in options:
            source = Glb(self.src)
            attrs = source.doc["meshes"][0]["primitives"][0]["attributes"]
            prim = glb.doc["meshes"][0]["primitives"][0]
            mapping = report["godot"]["uvLayouts"][0]["sourceToOutput"]
            for name, index in attrs.items():
                if name.startswith("TEXCOORD_"):
                    self.assertEqual(source.values(index), glb.corners(prim, mapping[name]))
        else:
            self.assertNotIn("godot", report)
        return glb, glb.doc["meshes"][0]["primitives"][0]

    def test_generated_uvs(self):
        for name, options, order in [
            ("default", [], [0, 1, 2]),
            ("godot", ["--godot"], [1, 0, 2]),
            ("detail", ["--godot", "--lightmap-uv", "2"], [2, 0, 1]),
            ("paint", ["--godot", "--lightmap-uv", "0"], [0, 1, 2]),
        ]:
            with self.subTest(name=name):
                glb, prim = self.export(name, *options, package=name == "godot")
                for i, source in enumerate(order, start=1):
                    self.assertEqual(glb.corners(prim, f"TEXCOORD_{i}"), self.uv[source])
                self.assertEqual(glb.doc["samplers"][-1], dict(
                    wrapS=33071, wrapT=33071, magFilter=9729, minFilter=9987 if options else 9729))
                self.assertNotIn("normalTexture", glb.doc["materials"][0])
                glb.check_tangents(prim)

    def test_preserve(self):
        glb, prim = self.export("preserve", "--godot", "--uv-mode", "preserve")
        for i, source in enumerate(self.uv):
            self.assertEqual(glb.corners(prim, f"TEXCOORD_{i}"), source)
        self.assertNotIn("TEXCOORD_3", prim["attributes"])
        source = Glb(self.src)
        attrs = source.doc["meshes"][0]["primitives"][0]["attributes"]
        self.assertEqual(glb.corners(prim, "TANGENT"), source.values(attrs["TANGENT"]))
        glb.check_tangents(prim)

    def test_late_normal_map_uses_same_frame(self):
        paint, p = self.export("plain", "--godot")
        recipe = self.work / "relief.json"
        recipe.write_text(json.dumps({"layers": [{"select": {}, "bump_m": 0.001}]}))
        relief, r = self.export("raised", "--godot", "--recipe", recipe)
        self.assertIn("normalTexture", relief.doc["materials"][0])
        for attr in ("TEXCOORD_0", "TANGENT"):
            self.assertEqual(paint.corners(p, attr), relief.corners(r, attr))

    def test_legacy_without_lightmap(self):
        paint, = fixture(self.src, uv_count=1)
        glb, prim = self.export("legacy", "--godot", "--uv-mode", "legacy")
        self.assertEqual(glb.corners(prim, "TEXCOORD_1"), paint)
        self.assertNotIn("TEXCOORD_2", prim["attributes"])
        glb.check_tangents(prim)

    def test_invalid_lightmap_request(self):
        for options in (["--lightmap-uv", "1"],
                        ["--godot", "--lightmap-uv", "3"],
                        ["--godot", "--lightmap-uv", "0", "--uv-mode", "preserve"]):
            with self.subTest(options=options):
                run = subprocess.run([EXE, "validate", self.src, *options],
                                     capture_output=True, timeout=30)
                self.assertNotEqual(run.returncode, 0)
                self.assertIn("lightmap_uv", json.loads(run.stderr)["error"])


if __name__ == "__main__":
    unittest.main()
