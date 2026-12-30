"""End-to-end CLI and stdio tests. No pip dependencies."""
import base64
import json
import math
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

sys.dont_write_bytecode = True
from check_glb import Glb, check_glb

EXE = Path(sys.argv.pop(1)).resolve()
EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
MODEL = EXAMPLES / "peregrine.glb"
SOURCE = EXAMPLES / "peregrine.sculta"
RECIPE = EXAMPLES / "peregrine.json"
SCULTA = (os.environ.get("SCULTA_EXE") or shutil.which("sculta") or
          (Path.home() / "AppData/Local/sculta/bin/sculta.exe").is_file())


def command(*args, success=True):
    r = subprocess.run([EXE, *args], capture_output=True, timeout=60)
    if success:
        assert r.returncode == 0, r.stderr.decode(errors="replace")
        return json.loads(r.stdout)
    assert r.returncode != 0 and not r.stdout
    return json.loads(r.stderr)["error"]


def pixels(path, bytes_per_pixel=3):
    """Read unfiltered PNG byte rows (RGB8 by default) independently of Patina."""
    png = path.read_bytes()
    n, h = struct.unpack_from(">II", png, 16)
    pos, stream = 8, bytearray()
    while pos < len(png):
        length, tag = struct.unpack_from(">I4s", png, pos)
        if tag == b"IDAT":
            stream.extend(png[pos + 8:pos + 8 + length])
        pos += length + 12
    rows = iter(zlib.decompress(stream))
    stride = n * bytes_per_pixel
    last = bytearray(stride)
    for _ in range(h):
        mode = next(rows)
        row = bytearray(stride)
        for i in range(stride):
            prev = i - bytes_per_pixel
            left = row[prev] if prev >= 0 else 0
            above = last[i]
            corner = last[prev] if prev >= 0 else 0
            diff = left + above - corner
            predict = min((left, above, corner), key=lambda x: abs(diff - x))
            add = [0, left, above, (left + above) // 2, predict][mode]
            row[i] = (next(rows) + add) % 256
        yield row
        last = row


def mesh_fixture(path, positions, uvs=None, normalized=False, split=False):
    """Small nonindexed GLB with optional float or normalized u16 texture coordinates."""
    data, views, accessors = bytearray(), [], []
    def attr(values, kind, integer=False):
        start = len(data)
        for row in values:
            if integer:
                data.extend(struct.pack("<2H", *(round(c*65535) for c in row)))
            else:
                data.extend(struct.pack("<"+"f"*len(row), *row))
        views.append(dict(buffer=0, byteOffset=start, byteLength=len(data)-start))
        accessors.append(dict(bufferView=len(views)-1, componentType=5123 if integer else 5126,
                              normalized=integer, type=kind, count=len(values)))
        return len(accessors)-1
    attributes = {"POSITION": attr(positions, "VEC3")}
    if uvs is not None:
        attributes["TEXCOORD_0"] = attr(uvs, "VEC2", normalized)
    doc = dict(asset=dict(version="2.0"), scenes=[dict(nodes=[0])], nodes=[dict(mesh=0)],
               meshes=[dict(primitives=[dict(attributes=attributes)])],
               buffers=[dict(byteLength=len(data))], bufferViews=views, accessors=accessors)
    if split:
        doc["materials"] = [{"name": "A"}, {"name": "B"}]
        doc["meshes"][0]["primitives"] = [
            dict(attributes={"POSITION": attr(positions[i:i+3], "VEC3"),
                             "TEXCOORD_0": attr(uvs[i:i+3], "VEC2")}, material=i//3)
            for i in (0, 3)]
        doc["buffers"][0]["byteLength"] = len(data)
    meta = json.dumps(doc).encode()
    meta += b" " * (-len(meta)%4)
    path.write_bytes(struct.pack("<4sIII4s", b"glTF", 2, 28+len(meta)+len(data), len(meta), b"JSON") +
                     meta + struct.pack("<I4s", len(data), b"BIN\0") + data)


class Tests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=EXE.parent, prefix="test patina ")
        self.addCleanup(tmp.cleanup)
        self.work = Path(tmp.name)

    def test_single_texture(self):
        src = self.work / "floor.glb"
        mesh_fixture(src, [(0,0,0), (0,0,1), (1,0,0)])
        out = self.work / "one.glb"
        spec = json.dumps([dict(part="*", density=320)])
        args = ("export", src, "--resolution", "256", "--out", out)
        self.assertIn("single_texture", command(*args, "--floor-detail", spec, success=False))
        recipe = self.work / "paint.json"
        recipe.write_text(json.dumps({"decals": [dict(name="mark", kind="stripe", axis="y",
            select={"part":"*"}, color="#FF0000", center=[.25,.25], size=[.15,.15])]}))
        # The game export keeps the original atlas budget unless extra detail is requested.
        game = self.work / "game.glb"
        command("export", src, "--resolution", "256", "--recipe", recipe, "--single-texture",
                "--godot", "--out", game)
        compact = Glb(game)
        color, = compact.doc["images"]
        self.assertEqual(len(compact.doc["textures"]), 1)
        self.assertEqual(struct.unpack_from(">II", compact.view(color["bufferView"]), 16), (256, 256))
        self.assertEqual(compact.doc["samplers"][0]["minFilter"], 9987)

        report = command(*args, "--single-texture", "--floor-detail", spec, "--recipe", recipe)
        scene = Glb(out)
        self.assertEqual(len(scene.doc["textures"]), 1)
        image, = scene.doc["images"]
        self.assertNotIn("uri", image)
        width, height = struct.unpack_from(">II", scene.view(image["bufferView"]), 16)
        self.assertEqual((width, height), (report["singleTexture"]["width"], report["singleTexture"]["height"]))
        mat, = scene.doc["materials"]
        self.assertNotIn("normalTexture", mat)
        self.assertNotIn("occlusionTexture", mat)
        pbr = mat["pbrMetallicRoughness"]
        self.assertNotIn("metallicRoughnessTexture", pbr)
        self.assertEqual(pbr["baseColorTexture"]["index"], 0)
        tri, = scene.doc["meshes"][0]["primitives"]
        uv = scene.corners(tri, "TEXCOORD_0")
        for axis, size in enumerate((width, height)):
            coords = [p[axis] * size for p in uv]
            self.assertAlmostEqual(max(coords)-min(coords), 320, delta=.001)

        # Check the projected mark in the new region, independently of the GLB writer.
        png = self.work / "atlas.png"
        png.write_bytes(scene.view(image["bufferView"]))
        rows = list(pixels(png))
        x, y = (round(min(p[i] for p in uv)*size + 80) for i, size in enumerate((width, height)))
        self.assertEqual(rows[y][3*x:3*x+3], bytes([255, 0, 0]))
        self.assertNotEqual(rows[y][3*x+120:3*x+123], bytes([255, 0, 0]))

    def test_mask_math(self):
        src = self.work/"ramp.glb"
        mesh_fixture(src, [(0,0,0), (1,0,0), (0,1,0)], [(0,0), (1,0), (0,1)])
        rules = """
mask xval op=position mask_axis=x
mask flipped op=copy a=xval invert=true
mask sharp op=copy a=xval threshold=.25
mask fade op=copy a=xval threshold=.25 falloff=.25
mask upper op=max a=xval b=flipped
mask lower op=min a=xval b=flipped
mask delta op=subtract a=upper b=lower
mask total op=add a=xval b=flipped
mask blend op=mix a=xval b=flipped weight=.25
mask result op=multiply a=sharp b=blend
paint base all=true metallic=0
paint layer all=true use_mask=result metallic=1
"""
        for name, value in (("sharp",255),("fade",129),("delta",127),("total",255),
                            ("blend",96),("result",96)):
            atlas = self.work/(name+".mask.png")
            orm = self.work/(name+".orm.png")
            command("eval",src,"--resolution","256","--uv-mode","preserve","--code",rules,
                    "--mask-view",name,"--out",atlas,"--out",orm)
            row = next(pixels(atlas))
            self.assertAlmostEqual(row[3*64], value, delta=1)
            if name=="result":
                self.assertEqual(row[3*63], 0)
                self.assertEqual(row[::3],next(pixels(orm))[2::3])

    def test_mesh_maps(self):
        src = self.work/"fold.glb"
        args = ("--resolution", "256", "--uv-mode", "preserve", "--size", "64")
        for sign in (1, -1):
            # Two materials share the fold at y=0. +Z on the second leg is concave.
            mesh_fixture(src, [(0,0,0),(1,0,0),(0,1,0), (1,0,0),(0,0,0),(0,0,sign)],
                         [(0,0),(1,0),(0,.45), (1,.55),(0,.55),(0,1)], split=True)
            dest = self.work/str(sign)
            report = command("bake", src, *args, "--mesh-maps", "--out", dest)
            meta = report["atlas"]["meshMaps"]
            def pixel(name, y, x=48):
                row = next(row for i,row in enumerate(pixels(dest/(name+".png"))) if i==y)
                return list(row[x*3:x*3+3])
            self.assertEqual(pixel("world_normal", 32), [128,128,255])
            self.assertEqual(pixel("position", 32), [48,72,0 if sign>0 else 255])
            self.assertEqual(pixel("curvature",32), [128]*3)
            self.assertEqual(pixel("cavity",32), [0]*3)
            self.assertEqual(pixel("curvature",0)[0] < 64, sign>0)
            self.assertEqual(pixel("cavity",0)[0] > 180, sign>0)
            self.assertEqual(pixel("ao",32), [255]*3)
            self.assertEqual(pixel("ao",0)[0] < 255, sign>0)
            ids = [pixel("material_id",y) for y in (32,165)]
            self.assertNotEqual(*ids)
            self.assertEqual(ids, [m["rgb"] for m in meta["materials"]])
            plain = self.work/f"plain{sign}"
            command("bake", src, *args, "--out", plain)
            self.assertEqual((plain/"model.glb").read_bytes(), (dest/"model.glb").read_bytes())

    def test_high_to_low_normals(self):
        low, high = self.work/"low.glb", self.work/"high.glb"
        mesh_fixture(low, [(0,0,0), (1,0,0), (0,1,0)], [(0,0), (1,0), (0,1)])
        # The donor slopes upward along U. A second, flat surface lies underneath.
        mesh_fixture(high, [(0,0,.01), (1,0,.51), (0,1,.01),
                            (0,0,0), (1,0,0), (0,1,0)])
        dest = self.work/"baked"
        args = ("--resolution", "256", "--uv-mode", "preserve", "--high-source", high)
        r = command("bake", low, *args, "--cage-m", "0.6", "--size", "64", "--out", dest)
        self.assertEqual((r["triangles"], r["highTriangles"]), (1, 2))
        projection = r["atlas"]["projection"]
        self.assertGreater(projection["changedTexels"], 32000)
        pixel = list(pixels(dest/"normal.png"))[48][144:147]
        for actual, expected in zip(pixel, (70, 128, 242)):
            self.assertAlmostEqual(actual, expected, delta=1)
        model = Glb(dest/"model.glb")
        self.assertEqual(len(model.doc["meshes"]), 1)
        model.check_tangents(model.doc["meshes"][0]["primitives"][0])
        mesh_fixture(high, [(0,0,.3), (1,0,.3), (0,1,.3)])
        missing = self.work/"missing"
        self.assertIn("high_source", command("bake", low, *args, "--out", missing, success=False))
        self.assertFalse(missing.exists())

    def test_dds_peregrine(self):
        recipe = self.work/"wear.json"
        recipe.write_text(json.dumps({"resolution": 1024, "layers": [
            {"select": {"material": "06 Ceramic"}, "grain": .2, "bump_m": .001}]}))
        dest = self.work/"dds"
        result = command("bake", MODEL, "--recipe", recipe, "--size", "128", "--view", "iso",
                         "--dds", "--mip", "2", "--compare", "dds", "--out", dest)
        check_glb(MODEL, dest/"model.glb", dest)
        manifest = json.loads((dest/"manifest.json").read_text())
        dds = manifest["dds"]
        self.assertEqual(result["dds"], dds)
        self.assertEqual((dds["emissionScale"], dds["mipCount"], dds["previewMip"]), (4, 11, 2))
        self.assertEqual(struct.unpack_from(">II", (dest/"preview.png").read_bytes(), 16), (256, 128))
        for stem, fmt in (("baseColor",99), ("orm",98), ("normal",83), ("emissive",99)):
            file = dest/(stem+".dds")
            self.assertIn(file.name, manifest["files"])
            data = file.read_bytes()
            h = struct.unpack_from("<37I", data)
            self.assertEqual(h[:8], (0x20534444,124,0xA1007,1024,1024,1024**2,0,11))
            self.assertEqual(h[19:22], (32,4,0x30315844))
            self.assertEqual(h[27], 0x401008)
            self.assertEqual(h[32:], (fmt,3,0,1,3))
            offset = 148
            for i, entry in enumerate(dds["levels"]):
                size = 1024 >> i
                length = 16*((size+3)//4)**2
                self.assertEqual((entry["offset"],entry["size"],entry["bytes"]), (offset,size,length))
                if fmt != 83:
                    # A BC7 block must have a mode bit in its first byte.
                    self.assertNotIn(0, data[offset:offset+length:16])
                offset += length
            self.assertEqual(len(dds["levels"]), 11)
            self.assertEqual(offset, len(data))
            self.assertEqual(offset, dds["textures"][stem]["bytes"])
        path = self.work/"plain.glb"
        command("export", MODEL, "--recipe", recipe, "--out", path)
        self.assertEqual(path.read_bytes(), (dest/"model.glb").read_bytes())

    def test_dds_filter_semantics(self):
        # Equal halves of one UV island, black and white with 0/1 roughness and metal.
        src = self.work/"quad.glb"
        pos = [(0,0,0),(1,0,0),(0,1,0),(1,0,0),(1,1,0),(0,1,0)]
        mesh_fixture(src, pos, [(x,y) for x,y,z in pos])
        code = ("settings resolution=256 uv_mode=preserve; "
                "paint dark part=* color=#000000 roughness=0 metallic=0; "
                "paint light part=* mask=height mask_axis=x mask_range=[.499,.501] "
                "color=#FFFFFF roughness=1 metallic=1")
        for channel, expected in (("base",188), ("roughness",180), ("metallic",128)):
            path = self.work/(channel+".png")
            command("eval", src, "--code", code, "--size", "64", "--view", "front",
                    "--channel", channel, "--mip", "8", "--compare", "dds", "--out", path)
            line = list(pixels(path))[32]
            self.assertEqual(line[3*32], expected)
            self.assertAlmostEqual(line[3*96], expected, delta=2)
        # At 1x1 BC5 has a constant X block and a constant Y block. Reconstruct Z
        # from their endpoints independently and compare to the decoded preview.
        normal, view = self.work/"last.normal.dds", self.work/"normal-view.png"
        command("eval", src, "--code", code+"; paint detail part=* bump_m=.006 scale_m=.08",
                "--size", "64", "--view", "front", "--channel", "normal", "--mip", "8",
                "--out", normal, "--out", view)
        block = normal.read_bytes()[-16:]
        x, y = block[0], block[8]
        self.assertEqual((block[1], block[9]), (x, y))
        z = math.sqrt(max(0, 1 - (x/127.5-1)**2 - (y/127.5-1)**2))
        self.assertEqual(list(pixels(view))[32][96:99], bytes([x, y, round(127.5*(z+1))]))

        # Two disjoint islands compete at 1x1. Only the larger, black one should survive.
        other = [(x+2,y,z) for x,y,z in pos]
        uv = [(x*.625,y) for x,y,z in pos] + [(.625+x*.375,y) for x,y,z in pos]
        mesh_fixture(src, pos+other, uv)
        path = self.work/"islands.png"
        report = command("eval", src, "--code", code.replace(".499,.501", "1.4,1.6"),
                         "--size", "64", "--view", "front", "--channel", "base",
                         "--mip", "8", "--out", path)
        self.assertEqual(report["atlas"]["charts"], 2)
        self.assertEqual(report["dds"]["levels"][-1]["mixedIslandTexels"], 1)
        self.assertLessEqual(max(list(pixels(path))[32][3*12:3*13]), 1)

    def test_smart_uv_peregrine(self):
        def layout(mode):
            return command("eval", MODEL, "--resolution", "4096", "--strict", *mode)["atlas"]
        legacy = layout(["--uv-mode", "legacy"])
        smart = layout([])
        self.assertEqual(legacy["charts"], 3360)
        self.assertEqual(smart["uvMode"], "smart")
        for key in ("charts", "seamEdges", "seamLength_m", "subpixelTriangles"):
            self.assertLess(smart[key], legacy[key], key)
        self.assertGreater(smart["coverage"], legacy["coverage"] + .04)
        self.assertGreater(smart["texelsPerMeter"], legacy["texelsPerMeter"])
        self.assertEqual(smart["trianglesWithoutOwnTexel"], 0)
        self.assertEqual(smart["missedByPart"], {})
        self.assertGreater(smart["alignedCharts"], 0)

    def test_smart_uv_cylinder(self):
        src, out = self.work/"sleeve.glb", self.work/"mapped.glb"
        points = [(math.cos(i*math.pi/8), math.sin(i*math.pi/8)) for i in range(16)]
        positions = []
        for a, b in zip(points, points[1:]+points[:1]):
            positions.extend([(*a,0), (*b,0), (*a,2), (*a,2), (*b,0), (*b,2)])
        mesh_fixture(src, positions)
        info = command("export", src, "--resolution", "256", "--uv-padding", "5",
                       "--texels-per-meter", "30", "--out", out)["atlas"]
        self.assertEqual((info["charts"], info["seamEdges"], info["stripCharts"]), (1,1,1))
        self.assertEqual(info["texelsPerMeter"], 30)
        g = Glb(out)
        uv = g.corners(g.doc["meshes"][0]["primitives"][0], "TEXCOORD_0")
        self.assertTrue(all(5/256 < c < 1-5/256 for pair in uv for c in pair))
        for i in range(0,len(uv),3):
            for j in range(3):
                a,b = i+j,i+(j+1)%3
                ratio = 256*math.dist(uv[a],uv[b])/math.dist(positions[a],positions[b])
                self.assertAlmostEqual(ratio, 30, delta=.6)
        self.assertIn("texels_per_meter", command("validate", src, "--resolution", "256",
                                                  "--texels-per-meter", "500", success=False))

    def test_preserve_uvs(self):
        src = self.work/"source.glb"
        pos = [(0,0,0),(1,0,0),(0,1,0),(1,0,0),(1,1,0),(0,1,0)]
        # Mirrored coordinates touch the upper texture boundary exactly.
        uv = [(1-x,y) for x,y,z in pos]
        for normalized in (False, True):
            mesh_fixture(src, pos, uv, normalized)
            out = self.work/f"kept{normalized}.glb"
            result = command("eval", src, "--code", "settings uv_mode=preserve resolution=256",
                             "--out", out)["atlas"]
            self.assertEqual((result["coverage"], result["charts"], result["seamEdges"]), (1,1,0))
            glb = Glb(out)
            prim = glb.doc["meshes"][0]["primitives"][0]
            self.assertEqual(glb.corners(prim,"TEXCOORD_0"), uv)
            self.assertNotIn("TEXCOORD_1",prim["attributes"])
        for coords, error in [(None, "needs"), (uv[:3]*2, "Overlapping"),
                              ([(1.5,0)]+uv[1:], "outside"), ([(0,0)]*6, "Collapsed")]:
            mesh_fixture(src,pos,coords)
            self.assertIn(error, command("validate",src,"--uv-mode","preserve",success=False))

    def test_sculta_metadata(self):
        info = command("inspect", MODEL)
        self.assertEqual((info["parts"], info["triangles"], len(info["materials"])), (145, 27900, 14))
        self.assertIn("Peregrine/Freight lock", info["groups"])
        query = {"path": "Peregrine/*/lat?hes", "surface": "plane", "material": "10 *", "emissive": False}
        latch = command("inspect", MODEL, "--select", json.dumps(query))
        self.assertEqual(latch["parts"], 1)
        self.assertTrue(latch["items"][0]["sculta"]["watertight"])
        self.assertEqual(latch["surfaces"], {"plane": 88})

    def test_airmail_roundtrip(self):
        recipe = RECIPE.with_name("airmail.json")
        out = self.work / "airmail"
        report = command("bake", MODEL, "--recipe", recipe, "--resolution", "1024",
                         "--size", "128", "--out", out)
        self.assertTrue(report["normalMap"])
        self.assertEqual(len(report["decals"]), 15)
        hits = report["atlas"]["decalTexels"]
        self.assertEqual(len(hits), 15)
        self.assertTrue(all(n > 0 for n in hits))
        for feature in ("seamTexels", "rivetTexels", "bumpTexels", "decalSlopeTexels"):
            self.assertGreater(report["atlas"]["relief"][feature], 0, feature)
        self.assertEqual(set(report["files"]), {p.name for p in out.iterdir()})
        self.assertTrue((out / "normal.png").is_file())
        check_glb(MODEL, out / "model.glb", out)

        # RGB8 quantization changes each component of a signed unit vector
        # by at most 1/255. Check samples across the atlas, including gutters.
        slopes = 0
        for y, row in enumerate(pixels(out / "normal.png")):
            if y % 4:
                continue
            for x in range(0, len(row), 12):
                u, v, w = (2 * c - 255 for c in row[x:x + 3])
                self.assertGreater(w, 0)
                self.assertAlmostEqual(u*u + v*v + w*w, 255**2, delta=900)
                slopes += abs(u) > 3 or abs(v) > 3
        self.assertGreater(slopes, 0)

        # Copy only the portable recipe and its two artwork files to a new
        # directory. Repeated stamps should reuse exactly one copy per PNG.
        moved = self.work / "moved"
        moved.mkdir()
        portable = shutil.copyfile(out / "recipe.json", moved / "recipe.json")
        original = json.loads(recipe.read_text())["decals"]
        decals = json.loads(portable.read_text())["decals"]
        copied = set()
        for src, dst in zip(original, decals, strict=True):
            if "image" in src:
                image = dst["image"]
                self.assertEqual(image, Path(image).name)
                self.assertTrue((out / image).read_bytes() == (recipe.parent / src["image"]).read_bytes())
                shutil.copyfile(out / image, moved / image)
                copied.add(image)
        self.assertEqual(len(copied), 2)
        repeat = moved / "replay.glb"
        command("export", MODEL, "--recipe", portable, "--out", repeat)
        self.assertTrue(repeat.read_bytes() == (out / "model.glb").read_bytes())

    def test_rescue_roundtrip(self):
        out = self.work / "rescue"
        info = command("bake", MODEL, "--recipe", RECIPE.with_name("rescue.json"), "--resolution", "1024",
                       "--view", "right", "--size", "128", "--out", out)
        self.assertEqual(len(info["atlas"]["maskTexels"]), 5)
        self.assertTrue(all(info["atlas"]["maskTexels"].values()))
        self.assertEqual(sum(info["atlas"]["missedByPart"].values()), info["atlas"]["trianglesWithoutOwnTexel"])
        for i, d in enumerate(info["decals"]):
            if "mirror" in d:
                mirror = info["atlas"]["mirrorTexels"][str(i)]
                self.assertGreater(mirror, 0)
                self.assertGreater(info["atlas"]["decalTexels"][i], mirror)
        stripe = next(d for d in info["decals"] if d["name"] == "rescue-band")
        self.assertEqual(stripe["projection"], "cylinder")
        self.assertAlmostEqual(stripe["size_m"][0], 2*3.14159265*1.02, places=4)
        check_glb(MODEL, out / "model.glb", out)
        repeat = self.work/"replay.glb"
        command("export", MODEL, "--recipe", out/"recipe.json", "--out", repeat)
        self.assertEqual(repeat.read_bytes(), (out/"model.glb").read_bytes())

    def test_wrapped_seam_and_radial_limits(self):
        band = ("settings resolution=1024; decal band part=engine_band kind=stripe "
                "projection=cylinder axis=z origin_m=[2.65,.02,0] radius_m=1.02 "
                "mirror=x depth_m=.1 color=#08E0F2 size=[.3,.7] ")
        paths = []
        for u in (0,1):
            path = self.work/f"wrapped{u}.base.png"
            report = command("eval", MODEL, "--code", band+f"center=[{u},.5]", "--out", path)
            self.assertGreater(report["atlas"]["mirrorTexels"]["0"], 50)
            paths.append(path)
        self.assertTrue(paths[0].read_bytes() == paths[1].read_bytes())
        missed = command("eval", MODEL, "--strict", "--code", band+"; set band radius_m=.2",
                         success=False)
        self.assertIn("no texels", missed)
        command("validate", MODEL, "--recipe", RECIPE.with_name("rescue.json"), "--resolution", "1024")
        command("eval", MODEL, "--code", band+"; set band origin_m=null", success=False)

    def test_dirt_over_decal_and_zero_strength(self):
        panel = RECIPE.with_name("service-panel.glb")
        design = ("settings resolution=256 seed=36; "
                  "paint enamel part=skin color=#041928 panel_m=.75 seam_m=.042 rivet_m=.04; "
                  "decal stripe part=skin kind=stripe size=[.88,.8] color=#FFFFFF metallic=.84 roughness=.1")

        def render(name, extra):
            png = self.work/(name + ".png")
            model = self.work/(name + ".glb")
            command("eval", panel, "--code", design+extra, "--view", "top", "--size", "128",
                    "--channel", "base", "--out", png, "--out", model)
            return list(pixels(png)), model.read_bytes()

        original, clean = render("original", "")
        _, disabled = render("zero", "; set enamel dirt=0")
        self.assertTrue(clean == disabled)
        args = "; paint dirt part=skin mask=height mask_axis=x mask_range=[-.04,.04] dirt=.95"
        weathered, baked = render("weathered", args)
        _, repeated = render("repeated", args)
        self.assertTrue(baked == repeated)
        for y in range(51,76):
            self.assertEqual(original[y][84:168], weathered[y][84:168])
        # Inside the white decal, on the positive X side, dirt must affect the paint.
        changed = sum(a>b for y in range(51,76) for a,b in
                      zip(original[y][216:300],weathered[y][216:300]))
        self.assertGreater(changed, 1000)
        for strength in ("-.01", "1.1"):
            command("eval", panel, "--code", design+"; set enamel dirt="+strength, success=False)

    def test_skybox_reflection(self):
        # Mirror a red/blue sky above a green floor. The flat top of the panel
        # sees the sky, while the camera looks down at the floor behind it.
        sky = self.work / "test.hdr"
        red, blue, green = (bytes(c) for c in ((128,0,0,129), (0,0,128,129), (0,128,0,129)))
        sky.write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 16 +X 32\n" +
                        (blue*8 + red*16 + blue*8)*8 + green*32*8)

        def render(tag, angle, ev=0, rough=.05, backdrop="skybox"):
            out = self.work / (tag + ".png")
            paint = f"paint mirror part=skin color=#FFFFFF metallic=1 roughness={rough}"
            command("eval", RECIPE.with_name("service-panel.glb"), "--resolution", "256",
                    "--code", paint, "--part", "skin", "--view", "iso", "--size", "96",
                    "--skybox", sky, "--sky-rotation", str(angle), "--sky-exposure", str(ev),
                    "--backdrop", backdrop, "--out", out)
            rows = list(pixels(out))
            return rows[48][144:147], rows[-1][:3]

        face, floor = render("mirror", 0)
        self.assertGreater(face[0], 200)
        self.assertLess(max(face[1:]), 10)
        self.assertGreater(floor[1], 200)
        self.assertGreater(render("rotated", 180)[0][2], 200)
        self.assertLess(render("dim", 0, -2)[0][0], face[0] - 40)
        self.assertGreater(render("rough", 0, rough=1)[0][2], 30)
        hidden, bg = render("hidden", 0, backdrop="studio")
        self.assertEqual(face, hidden)
        self.assertLess(bg[1], 60)

    def test_mirrored_text_is_readable(self):
        panel = RECIPE.with_name("service-panel.glb")
        label = " part=skin kind=text text=R2 color=#142042 size_m=[1,.7] center="
        base = "settings resolution=256; decal left"+label+"[.25,.5]"
        files = []
        for i, suffix in enumerate([" mirror=x", "; decal right"+label+"[.75,.5]"]):
            target = self.work/f"label{i}.base.png"
            command("eval", panel, "--code", base+suffix, "--out", target)
            files.append(b"".join(pixels(target)))
        self.assertLessEqual(max(abs(a-b) for a,b in zip(*files)), 1)

    def test_mask_values_and_comparison(self):
        panel = RECIPE.with_name("service-panel.glb")
        code = ("settings resolution=256; paint base part=skin color=#000000; "
                "paint livery part=skin mask=height mask_axis=x mask_range=[-.3,.3] color=#FF0000")
        path = self.work/"split.png"
        command("eval", panel, "--code", code, "--view", "top", "--part", "skin", "--size", "128",
                "--channel", "base", "--compare", "source", "--zoom", "1.2", "--focus", "[0.5,0.5]",
                "--out", path)
        line = list(pixels(path))[64]
        self.assertEqual(line[3*32:3*33], line[3*96:3*97])
        self.assertEqual(line[3*160:3*161], bytes([0,0,0]))
        self.assertEqual(line[3*224:3*225], bytes([255,0,0]))

    def test_height_stamp_sign(self):
        recipe = RECIPE.with_name("airmail.json")
        stamp = next(d for d in json.loads(recipe.read_text())["decals"] if d["kind"] == "height")
        shutil.copyfile(recipe.parent / stamp["image"], self.work / stamp["image"])
        raised, recessed = self.work / "raised", self.work / "recessed"
        for folder, height in ((raised, 0.031), (recessed, -0.031)):
            path = self.work / "stamp.json"
            path.write_text(json.dumps({"decals": [dict(stamp, height_m=height)]}))
            command("bake", MODEL, "--recipe", path, "--resolution", "384", "--size", "96",
                    "--out", folder)
        for name in ("baseColor.png", "orm.png"):
            self.assertTrue((raised / name).read_bytes() == (recessed / name).read_bytes())
        # Reversing height reverses both slopes while preserving the normal's Z.
        changed = 0
        for a, b in zip(pixels(raised / "normal.png"), pixels(recessed / "normal.png"), strict=True):
            self.assertEqual(a[2::3], b[2::3])
            for k in (0, 1):
                for x, y in zip(a[k::3], b[k::3]):
                    self.assertLessEqual(abs(x + y - 255), 1)
                    changed += abs(x - y) > 2
        self.assertGreater(changed, 0)

    @unittest.skipUnless(SCULTA, "Sculta CLI not installed")
    def test_comet_source(self):
        # Compile the full station from text and exercise the 4K atlas layout
        # and material selectors without running the expensive 4K bake.
        folder = EXAMPLES / "comet"
        station = command("validate", folder / "comet.sculta", "--recipe", folder / "finish.json",
                          "--godot", "--lightmap-uv", "0")
        self.assertEqual(station["resolution"], 4096)
        self.assertEqual(station["lint"], [])
        self.assertEqual(station["godot"]["missingLightmapParts"], 0)
        self.assertEqual(station["godot"]["uvLayouts"], [
            {"parts": station["parts"], "sourceToOutput": {"TEXCOORD_0": "TEXCOORD_1"}}
        ])
        layers = {layer["name"]: layer for layer in station["layers"]}
        for name in ("windows", "upper_glass", "joints", "aged_pipe"):
            self.assertGreater(layers[name]["parts"], 1, name)
        self.assertTrue(all(decal["triangles"] > 0 for decal in station["decals"]))
        # Rasterize just the layout. Narrow faces along the curved cashier
        # glass can pass the area estimate but miss every pixel centre.
        recipe = json.loads((folder / "finish.json").read_bytes())
        settings = " ".join(f"{key}={recipe[key]}" for key in ("resolution", "uv_mode", "uv_padding", "seed"))
        coverage = command("eval", folder / "comet.sculta", "--strict", "--dry-run",
                           "--code", "settings " + settings, "--godot", "--lightmap-uv", "0")
        self.assertEqual(coverage["atlas"]["trianglesWithoutOwnTexel"], 0)

    @unittest.skipUnless(SCULTA, "Sculta CLI not installed")
    def test_live_source(self):
        src = command("validate", SOURCE, "--recipe", RECIPE)
        glb = command("validate", MODEL, "--recipe", RECIPE)
        for field in ("layers", "parts", "triangles"):
            self.assertEqual(src[field], glb[field])
        self.assertEqual(src["atlas"].keys(), glb["atlas"].keys())
        # Re-exporting the model can round vertex positions differently across Sculta builds.
        measured = {"coverage", "seamLength_m", "texelsPerMeter"}
        for key, expected in glb["atlas"].items():
            if key in measured:
                self.assertAlmostEqual(src["atlas"][key], expected,
                                       delta=abs(expected) * 1e-8)
            else:
                self.assertEqual(src["atlas"][key], expected)
        broken = self.work / "bad source.sculta"
        broken.write_text("missing = does_not_exist(42)\n")
        self.assertIn("Sculta", command("inspect", broken, success=False))

    @unittest.skipUnless(SCULTA, "Sculta CLI not installed")
    def test_live_vertex_colors_and_uvs(self):
        src = self.work / "tinted box.sculta"
        src.write_text('units("mm")\nplate = box(100,50,25) | unwrap() | vcolor(color=(0.12,0.65,0.4)) | group("Cabin")\n')
        out = self.work / "plate.glb"
        command("export", src, "--out", out, "--resolution", "256")
        m = Glb(out)
        attrs = m.doc["meshes"][0]["primitives"][0]["attributes"]
        self.assertTrue({"COLOR_0", "TEXCOORD_0", "TEXCOORD_1", "TANGENT"}.issubset(attrs))
        self.assertEqual(m.doc["asset"]["extras"]["sculta_unit"], "mm")
        self.assertAlmostEqual(max(abs(x) for x, y, z in m.values(attrs["POSITION"])), 0.05)

    def test_roundtrip_and_repeatability(self):
        out = self.work / "output"
        args = [MODEL, "--recipe", RECIPE, "--resolution", "512"]
        report = command("bake", *args, "--out", out, "--size", "256")
        self.assertEqual(set(report["files"]), {p.name for p in out.iterdir()})
        self.assertEqual(report["atlas"]["nonManifoldEdges"], 0)
        self.assertGreater(report["atlas"]["convexEdges"], 0)
        self.assertGreater(report["atlas"]["concaveEdges"], 0)
        self.assertEqual(report["resolution"], 512)
        check_glb(MODEL, out / "model.glb", out)
        repeat = self.work / "repeat.glb"
        command("export", *args, "--out", repeat)
        self.assertTrue(repeat.read_bytes() == (out / "model.glb").read_bytes())
        command("export", *args, "--out", repeat, success=False)
        self.assertTrue(repeat.read_bytes() == (out / "model.glb").read_bytes())
        command("bake", *args, "--out", out, success=False)
        command("inspect", repeat, success=False)

    def test_pbr_layers(self):
        # A later local override must leave the base roughness intact. Sample a
        # large wing on the output GLB by its actual triangle UV coordinates.
        out = self.work / "finish"
        recipe = self.work / "finish.json"
        recipe.write_text(json.dumps({"resolution": 256, "layers": [
            {"select": {}, "color": "#234567", "metallic": 0.2, "roughness": 0.8},
            {"select": {"part": "armour"}, "color": "#F16127", "metallic": 0.6}]}))
        command("bake", MODEL, "--recipe", recipe, "--out", out, "--size", "96")
        glb = Glb(out / "model.glb")
        base, orm = [list(pixels(out / p)) for p in ["baseColor.png", "orm.png"]]
        for name, rgb, metal in [("armour", "F16127", 153), ("flanks", "234567", 51)]:
            mesh = next(m for m in glb.doc["meshes"] if m["name"] == name)
            uv = glb.corners(mesh["primitives"][0], "TEXCOORD_0")
            def area(t):
                (u, v), (a, b), (c, d) = t
                return abs((a-u)*(d-v)-(b-v)*(c-u))
            tri = max((uv[i:i+3] for i in range(0, len(uv), 3)), key=area)
            x, y = (int(sum(t)*256/3) for t in zip(*tri))
            self.assertEqual(base[y][3*x:3*x+3], bytes.fromhex(rgb))
            self.assertEqual(orm[y][3*x:3*x+3], bytes([255, 204, metal]))

    def test_bad_inputs(self):
        bad = self.work / "invalid.glb"
        bad.write_bytes(MODEL.read_bytes()[:97])
        command("inspect", bad, success=False)
        for obj in ({"layers": [{"select": {"part": "absent"}, "grain": 0.5}]},
                    {"resolution": 32}, {"layers": [{"select": {}, "worn": 0.6}]},
                    {"layers": [{"select": {}, "color": "#nothex"}]}, {"seed": -1}):
            path = self.work / "bad.json"
            path.write_text(json.dumps(obj))
            command("validate", MODEL, "--recipe", path, success=False)

    def test_relief_occlusion(self):
        recipe = json.loads((EXAMPLES / "service-panel.json").read_text())
        stamp = next(d for d in recipe["decals"] if d["kind"] == "height")
        shutil.copyfile(EXAMPLES / stamp["image"], self.work / stamp["image"])
        path = self.work / "vent.json"
        for name, options in [("off", {}), ("on", {"relief_ao_m": .055})]:
            path.write_text(json.dumps(dict(decals=[stamp], **options)))
            command("bake", EXAMPLES / "service-panel.glb", "--recipe", path, "--size", "96",
                    "--resolution", "512", "--out", self.work / name)
        off, on = self.work / "off", self.work / "on"
        for name in ("baseColor.png", "normal.png"):
            self.assertEqual((off / name).read_bytes(), (on / name).read_bytes())
        changed = 0
        for a, b in zip(pixels(off / "orm.png"), pixels(on / "orm.png"), strict=True):
            self.assertEqual(a[1::3], b[1::3])
            self.assertEqual(a[2::3], b[2::3])
            for before, after in zip(a[::3], b[::3]):
                self.assertLessEqual(after, before)
                changed += before - after > 8
        self.assertGreater(changed, 100)

    def test_decal_wear(self):
        panel = EXAMPLES / "service-panel.glb"
        decal = dict(kind="image", image="falcon.png", select={"part": "skin"},
                     size_m=[1.4, 1.4], height_m=.001)
        shutil.copyfile(EXAMPLES / "falcon.png", self.work / "falcon.png")
        recipe = self.work / "print.json"

        def bake(name, seed, **settings):
            recipe.write_text(json.dumps(dict(seed=seed, decals=[dict(decal, **settings)])))
            folder = self.work / name
            result = command("bake", panel, "--recipe", recipe, "--resolution", "512",
                             "--size", "96", "--out", folder)
            return (result["atlas"]["decalTexels"][0],
                    (folder / "baseColor.png").read_bytes(), (folder / "normal.png").read_bytes())

        fresh = bake("fresh", 41)
        self.assertEqual(fresh, bake("zero", 41, wear=0))
        worn = bake("worn", 41, wear=1)
        self.assertTrue(0 < worn[0] < fresh[0])
        self.assertNotEqual(worn[1], fresh[1])
        self.assertNotEqual(worn[2], fresh[2])
        self.assertEqual(worn, bake("repeat", 41, wear=1))
        self.assertNotEqual(worn[1], bake("other", 42, wear=1)[1])

    def test_surface_stencils(self):
        src = RECIPE.with_name("service-panel.glb")
        sample = RECIPE.with_name("service-panel.json")
        package = self.work / "panel"
        result = command("bake", src, "--recipe", sample, "--view", "top", "--resolution", "512",
                         "--out", package, "--size", "192")
        self.assertEqual(len(result["atlas"]["decalTexels"]), 13)
        self.assertTrue(all(v > 0 for v in result["atlas"]["decalTexels"]))
        self.assertTrue(result["normalMap"])
        self.assertGreater(result["atlas"]["relief"]["decalSlopeTexels"], 0)
        recipe = self.work / "stamp.json"
        kinds = ["ring", "arrow", "target", "hazard", "text", "stripe", "chevron"]
        stamps = [{"select": {"part": "skin"}, "kind": k, "center": [(i+.5)/len(kinds), .5],
                   "size_m": [.42, .42], "color": "#873506", "height_m": .004}
                  for i, k in enumerate(kinds)]
        stamps[4]["text"] = "R7"
        recipe.write_text(json.dumps({"decals": stamps, "resolution": 512}))
        previews = set()
        for channel in ["shaded", "normal", "relief", "roughness", "metallic", "base", "occlusion"]:
            output = self.work / (channel + ".png")
            info = command("preview", src, "--channel", channel, "--view", "top", "--size", "192",
                           "--out", output, "--recipe", recipe)
            self.assertTrue(all(n > 0 for n in info["atlas"]["decalTexels"]))
            self.assertEqual(info["channel"], channel)
            previews.add(output.read_bytes())
        self.assertEqual(len(previews), 7)

    def test_invalid_stamps(self):
        panel = RECIPE.with_name("service-panel.glb")
        path = self.work / "bad.json"
        for stamp in ({"kind": "text", "text": "hello!"}, {"kind": "height"},
                      {"kind": "image", "image": "missing.png"}, {"kind": "typo"},
                      {"kind": "arrow", "size": [0, 1]}, {"kind": "ring", "center": [3, 2]}):
            path.write_text(json.dumps({"decals": [dict(stamp, select={"part": "skin"})]}))
            command("eval", panel, "--recipe", path, success=False)
        for layer in ({"rivet_m": .1}, {"panel_m": .02, "seam_m": .03},
                      {"panel_offset_m": [1, 2]}):
            path.write_text(json.dumps({"layers": [dict(layer, select={})]}))
            command("validate", panel, "--recipe", path, success=False)

    def test_mcp(self):
        shutil.copyfile(MODEL, self.work / "ship.glb")
        with subprocess.Popen([EXE, "mcp", "--root", self.work], stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE, text=True, encoding="utf8") as p:
            def request(method, params=None, notify=False):
                msg = {"jsonrpc": "2.0", "method": method, "params": params or {}}
                if not notify:
                    msg["id"] = 23
                p.stdin.write(json.dumps(msg) + "\n")
                p.stdin.flush()
                if not notify:
                    reply = json.loads(p.stdout.readline())
                    self.assertEqual(reply["id"], 23)
                    return reply["result"]

            def call(name, fail=False, **kwargs):
                reply = request("tools/call", {"name": name, "arguments": kwargs})
                self.assertEqual(reply["isError"], fail, str(reply)[:400])
                if not fail:
                    self.assertEqual(reply["structuredContent"], json.loads(reply["content"][0]["text"]))
                    return reply["structuredContent"]

            try:
                request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}})
                request("notifications/initialized", notify=True)
                self.assertEqual({t["name"] for t in request("tools/list")["tools"]},
                                 {"inspect", "eval", "validate", "preview", "bake", "build", "export", "tx", "imagegen"})
                call("inspect", source="ship.glb")
                recipe = {"resolution": 256, "layers": [{"select": {"group": "Wings"}, "wear": 0.54}]}
                call("eval", recipe=recipe)
                call("tx", action="checkpoint", tag="baseline")
                patch = {"layers": [{"select": {"part": "latches"}, "metallic": 0.9}]}
                self.assertEqual(len(call("eval", recipe=patch, append=True)["layers"]), 2)
                self.assertEqual(call("tx", action="undo")["recipe"], recipe)
                call("eval", recipe={"layers": [{"select": {"part": "typo"}, "wear": 1}]}, fail=True)
                self.assertEqual(call("inspect")["recipe"], recipe)
                call("eval", recipe={"seed": 4})
                self.assertEqual(call("tx", action="undo")["recipe"], recipe)
                call("eval", recipe={})
                self.assertEqual(call("tx", action="rollback", tag="baseline")["recipe"], recipe)
                self.assertEqual(call("validate")["resolution"], 256)
                reply = request("tools/call", {"name": "preview", "arguments":
                    {"size": 128, "select": {"group": "Freight lock"}, "view": "back"}})
                self.assertGreater(reply["structuredContent"]["visibleParts"], 0)
                png = base64.b64decode(reply["content"][1]["data"], validate=True)
                self.assertEqual(png[:8], b"\x89PNG\r\n\x1a\n")
                self.assertEqual(struct.unpack_from(">II", png, 16), (128, 128))
                call("export", out="../escape.glb", fail=True)
                call("export", out="mcp.glb")
                call("bake", out="packet", size=128)
                self.assertTrue((self.work / "mcp.glb").read_bytes() ==
                                (self.work / "packet/model.glb").read_bytes())
                # The view-aware fitter should avoid the gap between the two engines.
                plan = call("imagegen", select={"part": "mid_cowl"}, axis="y", subject="a falcon")
                self.assertIn("falcon", plan["imagegen"]["prompt"])
                self.assertTrue(plan["imagegen"]["transparent_background"])
                self.assertGreater(abs(plan["evalArguments"]["recipe"]["decals"][0]["center"][0]-.5), .15)
                call("imagegen", select={}, image="../outside.png", fail=True)
                call("eval", recipe={"decals": [{"select": {}, "kind": "image", "image": "../escape.png"}]},
                     fail=True)
                shutil.copyfile(RECIPE.with_name("service-panel.glb"), self.work / "panel.glb")
                artwork = RECIPE.with_name("falcon.png").read_bytes()
                file = self.work / "emblem.png"
                file.write_bytes(artwork)
                plan = call("imagegen", source="panel.glb", select={"part": "skin"}, image="emblem.png")
                self.assertTrue(0 < plan["artwork"]["alphaCoverage"] < 1)
                self.assertFalse(call("imagegen", select={"part": "skin"}, mode="height")
                                 ["imagegen"]["transparent_background"])
                call("eval", resolution=512, **plan["evalArguments"])
                call("tx", action="checkpoint", tag="art")
                call("bake", out="with-art", size=128)
                file.write_bytes(RECIPE.with_name("hatch.png").read_bytes())
                call("eval", recipe=plan["evalArguments"]["recipe"], resolution=512)
                call("export", out="changed.glb")
                self.assertFalse((self.work / "changed.glb").read_bytes() ==
                                 (self.work / "with-art/model.glb").read_bytes())
                call("tx", action="rollback", tag="art")
                call("bake", out="restored", size=128)
                self.assertTrue((self.work / "restored/art-1.png").read_bytes() == artwork)
                self.assertTrue((self.work / "restored/model.glb").read_bytes() ==
                                (self.work / "with-art/model.glb").read_bytes())
                call("tx", action="reset")
                call("inspect", fail=True)
            finally:
                p.stdin.close()
                p.wait(timeout=5)
            self.assertEqual(p.returncode, 0)


if __name__ == "__main__":
    unittest.main(verbosity=2)
