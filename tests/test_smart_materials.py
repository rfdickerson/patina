"""Exercise smart materials on the packaged ship and a controlled, two-material fold."""
import json
from pathlib import Path
import shutil
from statistics import mean
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from test_patina import EXE, MODEL, command, mesh_fixture, pixels


PRESETS = {
    "chipped_enamel": "chips",
    "oxidized_aluminum": "oxide",
    "greased_steel": "grease",
    "muddy_rubber": "mud",
    "rusted_iron": "rust",
    "aged_brass": "verdigris",
    "brushed_steel": "brushing",
    "heat_tinted_titanium": "heat",
    "weathered_wood": "wood",
    "carbon_fiber": "weave",
    "worn_leather": "leather",
    "salt_stained_paint": "salt",
}


class SmartMaterials(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=EXE.parent)
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.fold = self.root / "fold.glb"
        self.make_fold(-1)

    def make_fold(self, z):
        # At y=0 material A meets B at a convex (-Z) or concave (+Z) edge.
        mesh_fixture(self.fold, [(0,0,0), (1,0,0), (0,1,0), (1,0,0), (0,0,0), (0,0,z)],
                     [(0,0), (1,0), (0,.45), (1,.55), (0,.55), (0,1)], split=True)

    def session(self, *requests):
        messages = [
            dict(id=1, method="initialize", params={"protocolVersion": "2025-06-18"}),
            dict(method="notifications/initialized"),
            *requests,
        ]
        stream = "".join(json.dumps(dict(jsonrpc="2.0", **msg)) + "\n" for msg in messages)
        proc = subprocess.run([EXE, "mcp", "--root", self.root], input=stream, check=True,
                              timeout=30, encoding="utf8", capture_output=True)
        return [json.loads(line)["result"] for line in proc.stdout.splitlines()[1:]]

    def test_peregrine_cli_and_fresh_mcp_replay(self):
        code = """
settings resolution=512 seed=9
paint hull material="06 Ceramic" preset=chipped_enamel color=#CB4311 seed=4294967295 bump_m=.002
set hull wear=.88 scale_m=.5
paint trim material="02 Brass" preset=oxidized_aluminum
paint engine material="10 Titanium" preset=greased_steel
paint seals material="13 Carbon" preset=muddy_rubber
paint gear material="14 Landing" preset=rusted_iron
paint fittings material="04 Beacon" preset=aged_brass
paint frame material="01 Midnight" preset=brushed_steel axis=x
paint vents material="11 Signal" preset=heat_tinted_titanium axis=-z
paint planks material="03 Ice" preset=weathered_wood axis=y
paint fairing material="07 Starboard" preset=carbon_fiber
paint padding material="05 Amber" preset=worn_leather
paint hatch material="12 Port" preset=salt_stained_paint
"""
        ship = self.root / "ship.glb"
        shutil.copyfile(MODEL, ship)
        recipe = self.root / "ship.json"
        files = ["ship.base.png", "ship.orm.png", "ship.normal.png"]
        outputs = [arg for name in files for arg in ("--out", self.root / name)]
        report = command("eval", ship, "--code", code, "--strict", "--out", recipe, *outputs)
        self.assertEqual([layer["preset"] for layer in report["layers"]], list(PRESETS))
        saved = json.loads(recipe.read_bytes())
        hull = saved["layers"][0]
        self.assertEqual((hull["seed"], hull["wear"], hull["scale_m"]), (4294967295, .88, .5))
        self.assertEqual([layer["preset"] for layer in saved["layers"]], list(PRESETS))

        resource, replay = self.session(
            dict(id=2, method="resources/read", params={"uri": "patina://spec/materials"}),
            dict(id=3, method="tools/call", params=dict(name="eval", arguments=dict(
                source=ship.name, recipe_file=recipe.name, strict=True, out=["mcp/" + f for f in files]))),
        )
        self.assertFalse(replay["isError"], replay["content"][0]["text"][:500])
        self.assertFalse(replay["structuredContent"]["cacheHit"])
        self.assertEqual(replay["structuredContent"]["layers"], report["layers"])
        topic = command("inspect", "--topic", "materials")
        self.assertEqual(json.loads(resource["contents"][0]["text"]), topic)

        # The advertised defaults are usable paint fields. Expanding each shorthand
        # and applying the explicit overrides must also reproduce the same textures.
        library = topic["presets"]
        self.assertEqual(set(library), set(PRESETS))
        fields = command("schema")["properties"]["layers"]["items"]["properties"]
        self.assertCountEqual(fields["preset"]["enum"], library)
        for index, layer in enumerate(saved["layers"]):
            preset = layer.pop("preset")
            self.assertGreater(library[preset][PRESETS[preset]], 0)
            saved["layers"][index] = library[preset] | layer
        expanded = self.root / "expanded.json"
        expanded.write_text(json.dumps(saved))
        outputs = [arg for name in files for arg in ("--out", self.root / "expanded" / name)]
        command("eval", ship, "--recipe", expanded, "--strict", *outputs)
        for name in files:
            original = (self.root / name).read_bytes()
            for folder in ("mcp", "expanded"):
                self.assertTrue(original == (self.root / folder / name).read_bytes(), (folder, name))

    def maps(self, name, code, channels=("base", "orm")):
        paths = [self.root / f"{name}.{channel}.png" for channel in channels]
        command("eval", self.fold, "--uv-mode", "preserve", "--resolution", "256", "--strict",
                "--code", code, *(arg for path in paths for arg in ("--out", path)))
        return paths

    def test_hammer_relief(self):
        code = "paint dome material=A hammer_m=.0009 scale_m=.5 seed="
        def normal(name, seed):
            path, = self.maps(name, code + str(seed), ("normal",))
            return list(pixels(path))
        struck = normal("hammer", 3)
        self.assertEqual(struck, normal("replay", 3))
        self.assertNotEqual(struck, normal("other", 4))
        self.assertTrue(any(v != 128 for v in struck[30][15:210:3]))
        self.assertTrue(all(v == 128 for v in struck[180][15:180:3]))

    def test_fastener_seat(self):
        # Keep the fold geometry and give each face its own named node.
        import struct
        data = self.fold.read_bytes()
        length = struct.unpack_from("<I", data, 12)[0]
        doc = json.loads(data[20:20 + length])
        doc["meshes"] = [dict(primitives=[p]) for p in doc["meshes"][0]["primitives"]]
        doc["nodes"] = [dict(mesh=0, name="walnut"), dict(mesh=1, name="port_Bolt03")]
        doc["scenes"][0]["nodes"] = [0, 1]
        meta = json.dumps(doc).encode()
        meta += b" " * (-len(meta) % 4)
        body = meta + data[20 + length:]
        self.fold.write_bytes(data[:8] + struct.pack("<II", 20 + len(body), len(meta)) +
                              b"JSON" + body)
        code = "paint base all=true color=#AE7441\npaint seat mask=proximity mask_range=[.16,.01] color=#324438 "
        semantic, = self.maps("semantic", code + "fastener=false near_fastener=true", ("base",))
        explicit, = self.maps("explicit", code + "material=A near_material=B", ("base",))
        self.assertEqual(semantic.read_bytes(), explicit.read_bytes())
        rows = list(pixels(semantic))
        self.assertLess(rows[0][60], rows[50][60])
        self.assertEqual(rows[50][60], rows[160][60])

    def test_brass_abrasion_axis(self):
        code = "paint brass material=A color=#AC6541 tarnish=.85 scratches=1 scale_m=.48 axis="
        across = self.maps("across", code + "x")
        along = self.maps("along", code + "y")
        for a, b in zip(across, along):
            self.assertNotEqual(a.read_bytes(), b.read_bytes())

    def test_tarnish(self):
        paint = "paint alloy material=A color=#BB8953 metallic=1 roughness=.3 scale_m=.45 "
        bare = self.maps("bare", paint)
        clean = self.maps("clean", paint + "tarnish=0")
        aged = self.maps("aged", paint + "tarnish=1")
        for before, off, after in zip(bare, clean, aged):
            self.assertEqual(before.read_bytes(), off.read_bytes())
            self.assertTrue(list(pixels(before))[160:] == list(pixels(after))[160:])
        # Interior samples on material A. Brown deposits darken and soften reflections.
        def channel(path, index):
            return list(pixels(path))[38][24 * 3 + index:136 * 3:3]
        self.assertLess(mean(channel(aged[0], 0)), mean(channel(clean[0], 0)))
        self.assertGreater(mean(channel(aged[1], 1)), mean(channel(clean[1], 1)))
        self.assertLess(mean(channel(aged[1], 2)), mean(channel(clean[1], 2)))

    def test_scoring(self):
        code = "paint brass material=A color=#906030 substrate=#FFE194 roughness=.45 scale_m=.35 "
        clean = self.maps("clean", code + "scoring=0")
        scored = self.maps("scored", code + "scoring=1 seed=3")
        replay = self.maps("replay", code + "scoring=1 seed=3")
        other = self.maps("other", code + "scoring=1 seed=7")
        for a, b, c, d in zip(clean, scored, replay, other):
            self.assertNotEqual(a.read_bytes(), b.read_bytes())
            self.assertEqual(b.read_bytes(), c.read_bytes())
            self.assertNotEqual(b.read_bytes(), d.read_bytes())

    def test_controls_and_dielectrics(self):
        for preset, effect in PRESETS.items():
            with self.subTest(preset=preset):
                code = f"paint coat all=true preset={preset} width_m=.08 wear=1 seed=76"
                base, orm = self.maps(preset, code)
                if preset in {"muddy_rubber", "weathered_wood", "carbon_fiber", "worn_leather"}:
                    self.assertEqual(max(max(row[2::3]) for row in pixels(orm)), 0)
                for field, value in (("color", "#ED00FE"), ("seed", 77), ("scale_m", .37),
                                     ("wear", 0), (effect, 0)):
                    color, response = self.maps(preset + field, f"{code}; set coat {field}={value}")
                    self.assertTrue(color.read_bytes() != base.read_bytes(), field)
                    self.assertEqual(response.read_bytes() == orm.read_bytes(), field == "color", field)

    def test_directional_effects_follow_axis(self):
        # Only the +Z face is painted. Isolate each control from the presets'
        # scratches and other effects which could also respond to the axis.
        for field in ("brushing", "heat", "wood", "weave"):
            with self.subTest(field=field):
                code = f"paint coat material=A color=#665544 roughness=.5 {field}=1"
                along_x = self.maps(field + "x", code + " axis=x")
                along_y = self.maps(field + "y", code + " axis=y")
                for x, y in zip(along_x, along_y, strict=True):
                    self.assertTrue(x.read_bytes() != y.read_bytes(), x.name)

    def test_layer_seed_is_local_and_includes_relief(self):
        code = "paint finish all=true preset=chipped_enamel dirt=.5 bump_m=.002 scale_m=.2"
        channels = ("base", "orm", "normal")

        def sample(name, seed, edit=""):
            paths = self.maps(name, f"settings seed={seed}; {code}{edit}", channels)
            # Material A occupies the top of the atlas and B the bottom.
            return [b"".join(pixels(path)) for path in paths]

        first = sample("first", 41)
        second = sample("second", 0)
        split = sample("split", 41, "; paint change material=A seed=0")
        for a, b, edited in zip(first, second, split, strict=True):
            mid = len(a) // 2
            self.assertTrue(a[:mid] != b[:mid] and a[mid:] != b[mid:])
            self.assertTrue(edited == b[:mid] + a[mid:])

    def test_substrate_defaults_and_masked_override(self):
        code = "paint coat all=true metallic=0 roughness=.8 wear=1 width_m=.1"
        old, = self.maps("old", code, ("orm",))
        explicit, = self.maps("explicit", code + " substrate_metallic=.93 substrate_roughness=.4", ("orm",))
        self.assertTrue(old.read_bytes() == explicit.read_bytes())
        override = """
mask first op=select material=A
paint rubber all=true use_mask=first substrate_metallic=0 substrate_roughness=1
"""
        new, = self.maps("new", code + override, ("orm",))
        before, after = list(pixels(old)), list(pixels(new))
        self.assertGreater(max(before[0][2::3]), 200)  # Exposed convex edge
        self.assertEqual(max(after[0][2::3]), 0)
        self.assertGreater(max(after[0][1::3]), 240)
        self.assertEqual(before[64][120:180], after[64][120:180])  # Interior of A
        self.assertTrue(before[128:] == after[128:])  # Unselected material B

    def test_geometry_drives_the_finish(self):
        responses = {}
        for z in (-1, 1):
            self.make_fold(z)
            for preset in PRESETS:
                orm, = self.maps(f"{preset}{z}", f"paint coat all=true preset={preset} "
                                 "width_m=.08 scale_m=.05", ("orm",))
                # Same point and orientation on A. Only the adjacent face moved.
                edge = next(pixels(orm))[32*3:192*3]
                responses[preset, z] = mean(edge[1::3]), mean(edge[2::3])
        # The raised edge loses enamel and oxide, while the groove catches grease.
        self.assertGreater(responses["chipped_enamel", -1][1], responses["chipped_enamel", 1][1] + 80)
        self.assertGreater(responses["oxidized_aluminum", -1][1], responses["oxidized_aluminum", 1][1] + 80)
        self.assertLess(responses["greased_steel", 1][0], responses["greased_steel", -1][0] - 10)
        self.assertLess(responses["greased_steel", 1][1], responses["greased_steel", -1][1] - 80)
        self.assertLess(responses["muddy_rubber", 1][0], responses["muddy_rubber", -1][0] - 20)
        # Weathered surfaces expose the metal underneath on a convex ridge.
        for preset in ("rusted_iron", "aged_brass", "salt_stained_paint"):
            with self.subTest(preset=preset):
                self.assertGreater(responses[preset, -1][1], responses[preset, 1][1] + 40)
        # Use a metal base to measure how much dielectric mud covers the low face.
        orm, = self.maps("height", "paint coat all=true metallic=1 mud=1 scale_m=.05", ("orm",))
        rows = list(pixels(orm))
        self.assertLess(mean(rows[20][92:180:3]), mean(rows[80][92:180:3]))

    def test_masked_effects(self):
        code = "paint coat all=true color=#336699 metallic=.6 roughness=.4 wear=.8 width_m=.1"
        original = self.maps("plain", code)
        for field in PRESETS.values():
            with self.subTest(field=field):
                masked = self.maps(field, f"{code}; mask side op=select material=A; "
                                   f"paint effect all=true use_mask=side {field}=1")
                direct = self.maps(field + "direct", f"{code}; paint effect material=A {field}=1")
                for before, after, expected in zip(original, masked, direct, strict=True):
                    self.assertTrue(after.read_bytes() != before.read_bytes(), after.name)
                    self.assertTrue(after.read_bytes() == expected.read_bytes(), after.name)

    def test_uniform_preset_clears_earlier_masked_effects(self):
        # Every effect has its own mask field bit, including those above bit 15.
        effects = " ".join(f"{name}=1" for name in PRESETS.values())
        prior = (f"paint first all=true {effects}; mask side op=select material=A; "
                 f"paint old all=true use_mask=side {effects}; ")
        final = "paint fresh all=true preset=chipped_enamel"
        expected = self.maps("fresh", final)
        repainted = self.maps("repainted", prior + final)
        for a, b in zip(expected, repainted, strict=True):
            self.assertTrue(a.read_bytes() == b.read_bytes(), a.name)

    def test_masked_preset_blends_only_paint_properties(self):
        # Preserve the receiver's pattern dimensions, seed and relief at every mask weight.
        base = "paint metal all=true seed=23 scale_m=.061 width_m=.06 bump_m=.002\n"
        near = "near_material=B mask_range=[.28,.02]"
        channels = ("base", "orm", "normal")
        scoped = base + f"mask contact op=proximity material=A {near}\npaint finish all=true use_mask=contact "
        library = command("inspect", "--topic", "materials")["presets"]
        for preset in ("greased_steel", "aged_brass"):
            with self.subTest(preset=preset):
                effect = f"preset={preset} color=#452A19 opacity=.8"
                layer = f"paint finish material=A mask=proximity {near} {effect}"
                inline = self.maps(preset + "inline", base + layer, channels)
                named = self.maps(preset + "named", scoped + effect, channels)
                fields = dict(library[preset], color="#452A19", opacity=.8)
                expanded = " ".join(f"{k}={v}" for k, v in fields.items() if k not in ("scale_m", "width_m"))
                direct = self.maps(preset + "expanded", scoped + expanded, channels)
                for a, b, c in zip(inline, named, direct, strict=True):
                    self.assertTrue(a.read_bytes() == b.read_bytes() == c.read_bytes(), a.name)

    def test_proximity_follows_rebound_geometry(self):
        # A is a fixed plane. The edge of B moves from x=.25 to x=.625 across A.
        # Keep UVs fixed so the sampled texels represent identical points on A.
        code = """
settings resolution=256 uv_mode=preserve
mask oil op=proximity material=A near_material=B mask_range=[.12,.02]
paint clean all=true metallic=1
paint grease all=true use_mask=oil preset=greased_steel wear=0 scratches=0 metallic=0
"""
        requests = []
        for i, x in enumerate((.25, .625)):
            mesh_fixture(self.root/f"joint{i}.glb",
                         [(0,0,0), (1,0,0), (0,1,0), (x,0,0), (x,1,0), (x,0,1)],
                         [(0,0), (1,0), (0,.45), (0,.55), (1,.55), (0,1)], split=True)
            args = dict(source=f"joint{i}.glb", mask_view="oil",
                        out=[f"{i}.mask.png", f"{i}.orm.png", f"{i}.json"])
            args.update(dict(rebind=True) if i else dict(code=code))
            requests.append(dict(id=i+2, method="tools/call", params=dict(name="eval", arguments=args)))
        before, after = self.session(*requests)
        for i, result in enumerate((before, after)):
            self.assertFalse(result["isError"], result["content"][0]["text"][:500])
            report = result["structuredContent"]
            self.assertFalse(report["cacheHit"])
            atlas = report["atlas"]
            count = atlas["namedMaskTexels"]["oil"]
            self.assertGreater(count, 0)
            self.assertEqual(atlas["maskTexels"]["1"], count)
            self.assertEqual(atlas["proximity"]["oil"]["byPart"], {"Node_0": count})
            for suffix, channel, clean in (("mask", 0, 0), ("orm", 2, 255)):
                rows = list(pixels(self.root/f"{i}.{suffix}.png"))
                actual = [abs(rows[16][3*x+channel] - clean) for x in (64, 160)]
                self.assertEqual(actual, [255, 0] if i == 0 else [0, 255])
                # A sample roughly 7 cm from the joint is halfway through the 2–12 cm falloff.
                if suffix == "mask":
                    self.assertAlmostEqual(rows[16][3*((64, 160)[i]+17)], 128, delta=8)
                # Even directly at the contact, the anchor B must stay unpainted.
                self.assertEqual(rows[160][3*32+channel], clean)
        self.assertEqual(after["structuredContent"]["reboundFrom"], "joint0.glb")
        self.assertEqual((self.root/"0.json").read_bytes(), (self.root/"1.json").read_bytes())

    def test_validation(self):
        for invalid in ("preset=unknown", "seed=-1", "seed=4294967296", "seed=2.5", "oxide=-.1",
                        "hammer_m=-.0001", "mask=facing hammer_m=.001", "tarnish=-.1", "scoring=1.1", "rust=1.1", "verdigris=-.1", "brushing=2", "wood=-1", "weave=2",
                        "leather=-.1", "salt=1.1",
                        "grease=2", "mud=2", "chips=2", "substrate_metallic=-1", "substrate_roughness=2",
                        "mask=facing seed=1", "mask=facing preset=chipped_enamel scale_m=.2",
                        "mask=proximity near_material=B preset=muddy_rubber width_m=.04",
                        "mask=height preset=greased_steel seed=42", "mask=proximity",
                        "mask=proximity near_material=missing", "near_group=Group",
                        "mask=facing near_material=A"):
            with self.subTest(invalid=invalid):
                command("eval", self.fold, "--code", f"paint coat all=true wear=.8 {invalid}",
                        success=False)


if __name__ == "__main__":
    unittest.main()
