"""Exercise the packaged panel through a persistent Patina MCP process per test."""
import base64
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import unittest

sys.dont_write_bytecode = True
from check_glb import Glb

EXE = Path(sys.argv.pop(1)).resolve()
EXAMPLES = Path(__file__).resolve().parents[1] / "examples"
PANEL = "examples/service-panel.glb"
PNG = b"\x89PNG\r\n\x1a\n"


class MCP(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="mcp panel ", dir=EXE.parent)
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        examples = self.root / "examples"
        examples.mkdir()
        for name in ("service-panel.glb", "service-panel.json", "falcon.png", "hatch.png"):
            shutil.copyfile(EXAMPLES / name, examples / name)
        self.proc = subprocess.Popen([EXE, "mcp", "--root", self.root], stdin=subprocess.PIPE,
                                     stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.addCleanup(self.close_server)
        # On Windows readline on a pipe has no timeout. Bound the entire conversation.
        timer = threading.Timer(45, self.proc.kill)
        timer.start()
        self.addCleanup(timer.cancel)
        self.serial = 0
        hello = self.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                                           "clientInfo": {"name": "patina-test", "version": "1"}})
        self.assertEqual(hello["protocolVersion"], "2025-06-18")
        self.assertIn("tools", hello["capabilities"])
        self.request("notifications/initialized", notify=True)

    def close_server(self):
        try:
            self.proc.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.communicate()
            self.fail("MCP process did not exit after closing stdin")
        self.assertEqual(self.proc.returncode, 0)

    def request(self, method, params=None, notify=False):
        self.serial += 1
        msg = {"jsonrpc": "2.0", "method": method, "params": params or {}}
        if not notify:
            msg["id"] = self.serial
        self.proc.stdin.write(json.dumps(msg) + "\n")
        self.proc.stdin.flush()
        if not notify:
            line = self.proc.stdout.readline()
            self.assertTrue(line, f"Unexpected EOF during {method}")
            reply = json.loads(line)
            self.assertEqual((reply["jsonrpc"], reply["id"]), ("2.0", self.serial))
            self.assertNotIn("error", reply)
            return reply["result"]

    def call(self, tool, *, fail=False, png=None, **args):
        reply = self.request("tools/call", {"name": tool, "arguments": args})
        content = reply["content"]
        self.assertEqual(content[0]["type"], "text")
        self.assertIs(reply["isError"], fail, content[0]["text"][:500])
        report = reply["structuredContent"]
        self.assertEqual(json.loads(content[0]["text"]), report)
        if fail:
            self.assertTrue(report["stateUnchanged"])
            self.assertEqual(report["tool"], tool)
            self.assertTrue(report["error"])
            self.assertTrue(report["help"]["topic"])
        if png is not None:
            images = [block for block in content if block["type"] == "image"]
            self.assertEqual(len(images), int(bool(png)))
            if png:
                self.assertEqual(images[0]["mimeType"], "image/png")
                data = base64.b64decode(images[0]["data"], validate=True)
                self.assertEqual(data[:8], PNG)
                self.assertEqual(struct.unpack_from(">II", data, 16), (png, png))
        return report

    def test_named_masks(self):
        code = """
mask body op=select part=skin
mask chips op=noise seed=7 scale_m=.16 threshold=.5 falloff=.18
mask exposed op=multiply a=body b=chips
paint metal all=true use_mask=exposed metallic=1 roughness=.31
"""
        r = self.call("eval", source=PANEL, resolution=256, code=code, strict=True)
        counts = r["atlas"]["namedMaskTexels"]
        self.assertGreater(counts["exposed"], 0)
        self.assertLess(counts["exposed"], counts["body"])
        self.assertEqual(counts["exposed"], r["atlas"]["maskTexels"]["0"])
        for key in counts:
            r = self.call("preview", mask_view=key, size=64, png=64)
            self.assertTrue(r["cacheHit"])
        def export(name):
            file = name+".mask.png"
            self.call("export", path=file, mask_view="exposed")
            return (self.root/file).read_bytes()
        original = export("first")
        for bad in ("mask loop op=copy a=loop", "remove chips", "mask bad op=add a=chips",
                    "mask bad op=noise falloff=.2", "set chips mask_range=[0,1]",
                    "mask bad op=select part=missing", "set metal mask=facing",
                    "mask bad op=copy a=body b=chips", "move chips 2"):
            self.call("eval", code=bad, fail=True)
        self.call("preview", mask_view="missing", fail=True)
        self.call("export", path="bad.mask.png", fail=True)
        self.assertFalse((self.root/"bad.mask.png").exists())
        self.assertEqual(export("unchanged"), original)
        result = self.call("eval", code="set chips seed=23", strict=True)
        self.assertFalse(result["cacheHit"])
        self.assertIn("chips", result["changes"]["updated"])
        self.assertNotEqual(export("changed"), original)
        self.call("tx", action="undo")
        self.assertEqual(export("restored"), original)
        self.call("export", path="portable.json")
        self.call("eval", source=PANEL, recipe_file="portable.json")
        self.assertEqual(export("replay"), original)

    def test_mesh_maps(self):
        names = ["curvature", "cavity", "world_normal", "position", "ao", "material_id"]
        self.call("eval", source=PANEL, resolution=256, strict=True)
        one = self.call("export", path="single.cavity.png")
        self.assertFalse(one["cacheHit"])
        self.assertEqual(one["atlas"]["meshMaps"]["channels"], ["cavity"])
        self.assertTrue(self.call("preview", channel="cavity", size=64, png=64)["cacheHit"])
        result = self.call("bake", out="maps", mesh_maps=True, size=64)
        self.assertEqual(result["atlas"]["meshMaps"]["channels"], names)
        self.call("export", paths=[f"test.{n}.png" for n in names])
        for n in names:
            self.assertEqual((self.root/f"test.{n}.png").read_bytes(),
                             (self.root/"maps"/f"{n}.png").read_bytes())
            self.assertTrue(self.call("preview", channel=n, size=64, png=64)["cacheHit"])
        self.call("preview", channel="ao", mip=0, fail=True)
        self.call("eval", code="paint bad all=true mask=material_id wear=.3", fail=True)
        masked = self.call("eval", strict=True, code="""
settings ao_radius_m=.1 mesh_maps=false
paint a all=true mask=world_normal mask_axis=z wear=.4
paint b all=true mask=position mask_axis=x roughness=.6
paint c all=true mask=ao metallic=.1
paint d all=true mask=material_id material_index=0 color=#00ffff
paint e all=true mask=cavity grime=.5
""")
        self.assertNotIn("meshMaps", masked["atlas"])
        self.assertEqual(len(masked["atlas"]["maskTexels"]), 5)
        for key in ("1", "2", "3"):
            self.assertGreater(masked["atlas"]["maskTexels"][key], 0)

    def test_high_source_history(self):
        self.call("eval", source=PANEL, resolution=256, strict=True)
        self.call("eval", high_source="../outside.glb", fail=True)
        self.call("eval", cage_m=.03, fail=True)
        first = self.call("eval", high_source=PANEL, match_parts=True, strict=True)
        self.assertFalse(first["cacheHit"])
        self.assertGreater(first["atlas"]["projection"]["hitTexels"], 0)
        self.call("eval", cage_m=.04, dry_run=True, strict=True)
        self.assertAlmostEqual(self.call("inspect")["cage_m"], .02)
        self.call("tx", action="undo")
        self.assertFalse(self.call("eval", strict=True)["normalMap"])
        self.call("tx", action="redo")
        self.assertTrue(self.call("eval", strict=True)["normalMap"])
        self.assertTrue(self.call("export", path="transfer.normal.png")["cacheHit"])

    def test_godot_delivery(self):
        self.call("eval", source=PANEL, resolution=256, code="paint plate part=skin bump_m=.001")
        check = self.call("validate", godot=True)
        self.assertEqual(check["godot"]["missingLightmapParts"], check["parts"])
        self.assertEqual(self.call("eval", godot=True, dry_run=True)["godot"], check["godot"])
        self.call("export", godot=True, lightmap_uv=1, path="missing.glb", fail=True)
        self.assertFalse((self.root/"missing.glb").exists())
        self.call("export", path="patina_import.gd", fail=True)
        report = self.call("bake", godot=True, dds=True, out="panel", size=64)
        package = self.root/"panel"
        manifest = json.loads((package/"manifest.json").read_bytes())
        self.assertEqual(manifest["godot"], report["godot"])
        script = report["godot"]["importScript"]
        self.assertIn(script, manifest["files"])
        self.assertIn("extends EditorScenePostImport", (package/script).read_text())
        self.assertIn("normal.dds", manifest["files"])
        self.assertEqual(Glb(package/"model.glb").doc["samplers"][-1]["minFilter"], 9987)
        # The preset is per delivery. It doesn't invalidate maps or change the active finish.
        default = self.call("export", path="regular.glb")
        self.assertTrue(default["cacheHit"])
        self.assertNotIn("godot", default)
        self.assertEqual(Glb(self.root/"regular.glb").doc["samplers"][-1]["minFilter"], 9729)
        plain = self.call("bake", godot=True, out="embedded", size=64)
        self.assertNotIn(script, plain["files"])
        self.assertNotIn("importScript", plain["godot"])

    def test_dds_exports_and_rollback(self):
        args = dict(source=PANEL, resolution=300)
        bundle = self.call("bake", **args, dds=True, size=64, out="cooked")
        self.assertEqual([e["size"] for e in bundle["dds"]["levels"]],
                         [300,150,75,37,18,9,4,2,1])
        self.assertNotIn("normal.dds", bundle["files"])
        self.assertNotIn("emissive.dds", bundle["files"])
        result = self.call("export", paths=["a.base.dds", "b.baseColor.DDS", "a.orm.dds",
                                            "pair.png"], compare="dds", size=64, inline=False)
        self.assertTrue(result["cacheHit"])
        self.assertEqual(result["dds"]["previewMip"], 0)
        for file, stem in [("a.base.dds","baseColor"), ("b.baseColor.DDS","baseColor"), ("a.orm.dds","orm")]:
            self.assertEqual((self.root/file).read_bytes(), (self.root/"cooked"/(stem+".dds")).read_bytes())
        self.assertEqual(struct.unpack_from(">II", (self.root/"pair.png").read_bytes(),16), (128,64))
        self.call("preview", size=64, mip=8, png=64)
        for options in (dict(mip=9), dict(mip=-1), dict(mip=1,compare="source"),
                        dict(mip=1,channel="issues"), dict(compare="dds",channel="normal")):
            self.call("preview", fail=True, **options)
        self.call("export", fail=True, path="bare.dds")
        self.call("export", fail=True, path="no.base.dds", mip=1)
        for file in ["bad.normal.dds", "bad.emissive.dds", "hold.BASE.dds"]:
            self.call("eval", fail=True, code="paint red part=skin color=#FF0000",
                      out=["hold.base.dds", file])
            self.assertFalse((self.root/"hold.base.dds").exists())
        self.call("export", path="after.base.dds")
        self.assertEqual((self.root/"a.base.dds").read_bytes(), (self.root/"after.base.dds").read_bytes())

    def test_discovery_without_model(self):
        tools = self.request("tools/list")["tools"]
        inputs = {t["name"]: t["inputSchema"]["properties"] for t in tools}
        self.assertEqual(len(inputs), len(tools))
        self.assertTrue({"eval", "inspect", "export", "tx", "preview", "bake",
                         "validate", "imagegen"} <= inputs.keys())
        self.assertTrue({"code", "recipe", "preview", "strict", "dry_run", "out"} <= inputs["eval"].keys())
        self.assertEqual(inputs["export"]["paths"]["type"], "array")
        quick = self.call("inspect", topic="quickstart")
        self.assertIn("code", quick["topics"])
        for topic in quick["topics"]:
            with self.subTest(topic=topic):
                help_page = self.call("inspect", topic=topic)
                self.assertEqual(help_page["topic"], topic)
                if topic == "schema":
                    layer = help_page["schema"]["properties"]["layers"]["items"]
                    self.assertIn("name", layer["properties"])
                else:
                    self.assertTrue(help_page["usage"])
                    self.assertTrue(help_page["examples"])
        self.call("inspect", fail=True)  # Help must leave the session empty.
        for example in quick["examples"]:
            self.call(example["name"], **example["arguments"])

    def test_mask_stack_and_validation(self):
        self.call("eval", source=PANEL, code="settings resolution=256 ao_radius_m=.2 ao_samples=3")
        masked = self.call("eval", strict=True, code="""
paint panel part=skin color=#002F40 width_m=.13
paint sun part=skin mask=facing mask_axis=y color=#FFE700
paint edge part=skin mask=curvature mask_range=[.01,.65] wear=.99
paint dirt part=skin mask=proximity near_part=bolts mask_range=[.3,.02] grime=.8
paint fade part=skin mask=height mask_axis=x mask_range=[.1,1.4] roughness=.9
paint shadow part=skin mask=exposure mask_range=[1,.3] metallic=.4
""")
        hits = masked["atlas"]["maskTexels"]
        self.assertEqual(set(hits), {"1", "2", "3", "4", "5"})
        self.assertTrue(all(hits.values()))
        self.assertLess(hits["3"], hits["1"])
        self.assertLess(hits["4"], hits["1"])
        edited = self.call("eval", strict=True, code="paint final part=skin color=#113355")
        self.assertEqual(edited["atlas"]["maskTexels"]["1"], 0)
        self.assertTrue(any(w["code"] == "emptyMask" and w["layerIndex"] == 1 for w in edited["lint"]))
        self.call("tx", action="undo")
        prior = self.call("inspect")["recipe"]
        for code in ("set dirt near_part=missing", "set dirt mask_range=[-1,0]",
                     "set fade mask_range=[1,1]", "set sun mask=height panel_m=.8",
                     "settings ao_radius_m=0", "set edge mask_axis=z", "set panel opacity=.5",
                     "paint bad part=skin mask=height", "set sun mask=bogus"):
            with self.subTest(code=code):
                self.call("eval", code=code, fail=True)
        self.assertEqual(self.call("inspect")["recipe"], prior)

    def test_uv_settings_and_cache(self):
        self.call("eval", source=PANEL, code="settings resolution=512; paint plate part=skin bump_m=.003",
                  uv_mode="smart", out=["default.glb"], inline=False)
        self.assertTrue(self.call("preview", channel="uv", png=128, size=128)["cacheHit"])
        edited = self.call("eval", code="settings uv_padding=6 texels_per_meter=45",
                           compare="previous", out=["diff.png","edited.glb"], inline=False)
        self.assertFalse(edited["cacheHit"])
        self.assertEqual(edited["atlas"]["padding"], 6)
        self.assertEqual(edited["atlas"]["texelsPerMeter"], 45)
        self.assertCountEqual(edited["changes"]["settings"], ["uv_padding","texels_per_meter"])
        self.assertNotEqual((self.root/"default.glb").read_bytes(),(self.root/"edited.glb").read_bytes())
        self.call("eval", dry_run=True, strict=True, uv_mode="legacy", uv_padding=1)
        for opts in [dict(uv_mode="other"),dict(uv_mode="preserve"),dict(uv_padding=0),
                     dict(texels_per_meter=-1),dict(texels_per_meter=50000)]:
            self.call("eval", fail=True, **opts)
        self.call("export", path="again.glb")
        self.assertEqual((self.root/"edited.glb").read_bytes(),(self.root/"again.glb").read_bytes())
        self.call("tx", action="undo")
        self.call("export",path="restored.glb")
        self.assertEqual((self.root/"default.glb").read_bytes(),(self.root/"restored.glb").read_bytes())

    def test_skybox_preview_only(self):
        sky = "hangar_interior_2k.hdr"
        shutil.copyfile(EXAMPLES / sky, self.root / sky)
        self.call("eval", source=PANEL, resolution=256, out=["plain.glb", "plain.png"], inline=False)
        recipe = self.call("inspect")["recipe"]
        args = dict(skybox=sky, sky_rotation=-138, sky_exposure=-.65, view="low-iso", size=128)
        report = self.call("export", paths=["lit.glb", "lit.png"], png=128, **args)
        self.assertTrue(report["cacheHit"])
        self.assertEqual(report["skybox"], sky)
        self.assertEqual((self.root/"plain.glb").read_bytes(), (self.root/"lit.glb").read_bytes())
        self.call("preview", out="again.png", inline=False)
        self.assertEqual((self.root/"plain.png").read_bytes(), (self.root/"again.png").read_bytes())
        self.call("preview", out="pair.png", compare="source", inline=False, **args)
        self.assertEqual(struct.unpack_from(">II", (self.root/"pair.png").read_bytes(), 16), (256,128))
        bad = self.root / "square.hdr"
        bad.write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 8 +X 8\n" + bytes(256))
        (self.root / "short.hdr").write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 8 +X 16\n")
        for opts in [dict(skybox="examples/falcon.png"), dict(skybox="../outside.hdr"),
                     dict(skybox="square.hdr"), dict(skybox="short.hdr"),
                     dict(sky_rotation=1), dict(backdrop="studio"),
                     dict(skybox=sky, channel="base"), dict(skybox=sky, sky_exposure=17)]:
            with self.subTest(opts=opts):
                self.call("eval", code="paint change part=skin metallic=.1",
                          out=["error.png"], fail=True, **opts)
        self.call("export", path="error.glb", skybox=sky, fail=True)
        self.call("imagegen", part="skin", image=sky, fail=True)
        self.assertFalse((self.root/"error.png").exists())
        self.assertFalse((self.root/"error.glb").exists())
        self.assertEqual(self.call("inspect")["recipe"], recipe)

    def test_fit_comparison_and_preview_cache(self):
        self.call("eval", source=PANEL, code="settings resolution=256; paint clean part=skin color=#106298")
        args = dict(view="top", size=128, zoom=1.5, focus=[.5,.45])
        result = self.call("eval", code="decal nameplate kind=text text=R7 part=skin auto_place=true",
                           compare="previous", out=["change.png"], inline=False, **args)
        self.assertGreater(result["decals"][0]["visibleFraction"], .5)
        self.assertGreater(result["atlas"]["decalTexels"][0], 0)
        pair = (self.root/"change.png").read_bytes()
        self.assertEqual(struct.unpack_from(">II", pair, 16), (256,128))
        for compare in ("previous", "decals"):
            preview = self.call("preview", out=compare+".png", inline=False, compare=compare, **args)
            self.assertTrue(preview["cacheHit"])
            self.assertEqual((self.root/(compare+".png")).read_bytes(), pair)
        self.call("preview", channel="coverage", png=128, **args)
        self.call("preview", channel="issues", png=128, **args)
        self.call("preview", fail=True, zoom=17)
        self.call("preview", fail=True, focus=[.1,-1])
        self.call("eval", fail=True, compare="source")
        self.call("eval", fail=True, code="set nameplate center=[.3,.4]")
        self.call("eval", fail=True, code="set nameplate projection=cylinder")
        self.call("eval", fail=True, code="set nameplate radius_m=1")
        self.call("eval", fail=True, strict=True, code="set nameplate mirror=y depth_m=.01")
        self.assertTrue(self.call("inspect", lint=True)["cacheHit"])

    def test_actionable_lint(self):
        result = self.call("eval", source=PANEL, strict=True, code="""
settings resolution=512
paint joints part=skin panel_m=1 seam_m=.0005
paint heads part=skin rivet_m=.001
paint tint part=skin color=#00A0B0
""")
        problems = result["atlas"]["undersampledByPart"]
        self.assertEqual({(p["field"],p["layer"]) for p in problems},
                         {("seam_m","joints"),("rivet_m","heads")})
        self.assertTrue(all(p["path"].endswith("/skin") and p["suggested_m"] > p["value_m"]
                            for p in problems))
        trial = self.call("eval", strict=True, dry_run=True, code=result["atlas"]["suggestedCode"])
        self.assertEqual(trial["atlas"]["relief"]["undersampledTexels"], 0)
        self.assertEqual(self.call("inspect")["recipe"]["layers"][0]["seam_m"], .0005)
        tiny = self.call("eval", strict=True, dry_run=True, code="set joints panel_m=.01")
        self.assertIn("samplingHint", tiny["atlas"])
        self.assertNotIn("suggestedCode", tiny["atlas"])

    def test_mirrored_capacity_and_rollback(self):
        # All 64 projection bits, including the high bit on the last reflected copy.
        pattern = "part=skin kind=stripe center=[.24,.5] mirror=x size=[.1,.4]"
        commands = [f"decal pair{i} {pattern}" for i in range(32)]
        result = self.call("eval", source=PANEL, strict=True,
                           code="settings resolution=256;" + ";".join(commands))
        self.assertEqual(len(result["atlas"]["mirrorTexels"]), 32)
        self.assertGreater(result["atlas"]["mirrorTexels"]["31"], 0)
        self.call("eval", fail=True, code="decal extra " + pattern)
        self.assertEqual(len(self.call("inspect")["recipe"]["decals"]), 32)

    def test_reference_material_and_workflows(self):
        resources = self.request("resources/list")["resources"]
        self.assertEqual(self.request("resources/templates/list")["resourceTemplates"], [])
        uris = [r["uri"] for r in resources]
        self.assertIn("patina://spec", uris)
        self.assertIn("patina://spec/schema", uris)
        self.assertIn("patina://session/recipe", uris)

        def read(uri):
            item, = self.request("resources/read", {"uri": uri})["contents"]
            self.assertEqual((item["uri"], item["mimeType"]), (uri, "application/json"))
            return json.loads(item["text"])

        for uri in uris:
            self.assertIsInstance(read(uri), dict)
        self.assertEqual(read("patina://spec/schema"), self.call("inspect", topic="schema")["schema"])
        self.assertEqual(read("patina://session/recipe")["recipe"], {})
        self.call("eval", source=PANEL, code="paint tape part=skin wear=.65")
        snap = read("patina://session/recipe")
        self.assertEqual(snap["recipe"]["layers"][0]["name"], "tape")
        available = self.request("prompts/list")["prompts"]
        self.assertEqual({p["name"] for p in available},
                         {"game-asset", "finish-sculta", "imagegen-decal", "surface-review"})
        for workflow in available:
            response = self.request("prompts/get", {"name": workflow["name"],
                                    "arguments": {"part": "skin", "brief": "teal enamel"}})
            msg, = response["messages"]
            self.assertEqual(msg["role"], "user")
            self.assertIn("teal enamel", msg["content"]["text"])
        self.assertEqual(read("patina://session/recipe"), snap)
        self.assertEqual(self.call("tx", action="list")["undoDepth"], 0)

    def test_compact_profile_and_transport_errors(self):
        requests = [
            ("initialize", {"protocolVersion": "2025-11-25"}),
            ("tools/list", {}),
            ("resources/read", {"uri": "file:///invalid"}),
            ("prompts/get", {"name": "finish-sculta", "arguments": {"part": False}}),
            ("tools/call", {"name": "eval", "arguments": {
                "source": PANEL, "code": "settings resolution=256; paint hull part=skin grain=.2"}}),
            ("tools/call", {"name": "tx", "arguments": {"action": "checkpoint"}}),
            ("tools/call", {"name": "preview"}),
            ("tools/call", {"name": "eval", "arguments": {
                "code": "decal id part=skin kind=text text=07 auto_place=true height_m=.001", "strict": True}}),
            ("tools/call", {"name": "inspect", "arguments": {"lint": True}}),
            ("ping", {})
        ]
        lines = [json.dumps(dict(jsonrpc="2.0", id=str(i), method=m, params=p))
                 for i, (m, p) in enumerate(requests)]
        lines.insert(1, '{"jsonrpc":"2.0","method":"notifications/initialized"}')
        lines.insert(0, "{broken}")
        proc = subprocess.run([EXE, "mcp", "--compact", "--root", self.root], check=True,
                              input="\n".join(lines)+"\n", capture_output=True, timeout=15, encoding="utf8")
        invalid, *answers = [json.loads(line) for line in proc.stdout.splitlines()]
        self.assertEqual(invalid["error"]["code"], -32700)
        self.assertEqual([v["id"] for v in answers], [str(i) for i in range(len(requests))])
        self.assertEqual(answers[0]["result"]["protocolVersion"], "2025-11-25")
        self.assertEqual({t["name"] for t in answers[1]["result"]["tools"]},
                         {"eval", "export", "tx", "inspect", "imagegen"})
        self.assertEqual([answers[i]["error"]["code"] for i in (2, 3, 6)], [-32002, -32602, -32602])
        report = answers[4]["result"]["structuredContent"]
        self.assertEqual(report["layersChanged"][0]["name"], "hull")
        self.assertNotIn("recipe", answers[5]["result"]["structuredContent"])
        edit = answers[7]["result"]["structuredContent"]
        self.assertNotIn("layersChanged", edit)
        self.assertGreater(edit["decalsChanged"][0]["texels"], 0)
        self.assertGreater(edit["decalsChanged"][0]["visibleFraction"], 0)
        lint = answers[8]["result"]["structuredContent"]
        self.assertTrue(lint["cacheHit"])
        self.assertEqual(lint["atlas"]["decalTexels"][0], edit["decalsChanged"][0]["texels"])
        self.assertEqual(answers[9]["result"], {})

    def test_rebind_keeps_frozen_art_and_rolls_back_missing_parts(self):
        self.call("eval", rebind=True, fail=True)
        self.call("eval", source=PANEL, code="settings resolution=256; decal crest part=skin "
                  "kind=image image=examples/falcon.png", out=["original.glb"])
        (self.root / "examples/falcon.png").unlink()
        self.call("eval", rebind=True, out=["reloaded.glb"])
        self.assertTrue((self.root / "original.glb").read_bytes() ==
                        (self.root / "reloaded.glb").read_bytes())
        # Simulate a renamed part in the next revision with a length-preserving edit.
        changed = (self.root / PANEL).read_bytes().replace(b'"skin"', b'"case"')
        (self.root / "updated.glb").write_bytes(changed)
        before = self.call("tx", action="list")
        failed = self.call("eval", source="updated.glb", rebind=True, fail=True)
        self.assertIn("matched no triangles", failed["error"])
        self.assertEqual(self.call("tx", action="list"), before)
        result = self.call("eval", source="updated.glb", rebind=True, code="set crest part=case")
        self.assertEqual(result["reboundFrom"], PANEL)
        self.assertEqual(result["checked"], "texels")
        self.assertEqual(self.call("tx", action="undo")["source"], PANEL)

    def test_cache_after_dry_run_and_failure(self):
        self.call("eval", source=PANEL, code="settings resolution=256; paint hull part=skin bump_m=.002",
                  out=["initial.glb"])
        # A trial rewrites UVs. On a cache hit the original layout and tangent basis must be restored.
        self.call("eval", dry_run=True, resolution=1024)
        self.assertTrue(self.call("export", path="after.glb")["cacheHit"])
        self.assertTrue((self.root / "initial.glb").read_bytes() == (self.root / "after.glb").read_bytes())
        self.call("eval", code="set hull bump_m=null", out=["fail.json", "fail.normal.png"], fail=True)
        self.assertFalse((self.root / "fail.json").exists())
        self.call("export", path="last.glb")
        self.assertTrue((self.root / "initial.glb").read_bytes() == (self.root / "last.glb").read_bytes())

    def test_paged_features_and_preview(self):
        self.call("eval", source=PANEL, code="settings resolution=256; paint coat part=skin roughness=.27")
        paths = []
        for offset in (0, 2, 4, 6):
            page = self.call("inspect", features=True, offset=offset, limit=2)["features"]
            self.assertEqual((page["offset"], page["total"]), (offset, 7))
            self.assertEqual(page["nextOffset"], offset + 2 if offset < 6 else None)
            paths.extend(p["path"] for p in page["items"])
        self.assertEqual(len(set(paths)), 7)
        skin, = self.call("inspect", part="sk?n")["features"]["items"]
        self.assertIn(skin["path"], paths)
        self.assertEqual(skin["path"], "Bay/Case/skin")
        self.assertEqual(skin["roughness"], .27)
        self.assertEqual(set(skin["axes"][:2]), {"y", "-y"})
        self.assertAlmostEqual(skin["size_m"][0], 3.43, places=4)
        self.assertEqual(len(skin["bounds_m"]), 2)
        self.call("preview", part="skin", view="top", channel="roughness", size=128, png=128)

    def test_named_edits(self):
        first = self.call("eval", source=PANEL, preview=True, strict=True, view="top", size=160,
                          png=160, code='''settings resolution=512 seed=1
                          paint hull part=skin color=#EDD9BD wear=.24
                          decal badge part=skin kind=text text=07 center=[.5, .5] size_m=[.5,.3]
                          set hull roughness=.42; set badge angle=-15''')
        self.assertEqual(first["layers"][0]["name"], "hull")
        self.assertEqual(first["decals"][0]["name"], "badge")
        self.assertCountEqual(first["changes"]["added"], ["hull", "badge"])
        self.assertIn("seed", first["changes"]["settings"])
        self.assertIsInstance(first["lint"], list)
        self.assertGreater(first["atlas"]["decalTexels"][0], 0)
        self.assertEqual(self.call("inspect")["recipe"]["decals"][0]["text"], "07")

        # Patch a v0.2-style anonymous entry and a named JSON entry from the same batch.
        layers = [{"select": {"part": "rim"}, "wear": .2},
                  {"name": "accent", "select": {"part": "bolts"}, "roughness": .5}]
        self.call("eval", recipe={"layers": layers}, append=True)
        edit = self.call("eval", code='set @layer:1 name=edge; set hull wear=null; '
                        'set accent grain=.4; set @decal:0 text="BAY 07"; move accent 0')
        self.assertIn("accent", edit["changes"]["moved"])
        self.assertIn("hull", edit["changes"]["updated"])
        recipe = self.call("inspect")["recipe"]
        self.assertEqual([v["name"] for v in recipe["layers"]], ["accent", "hull", "edge"])
        self.assertNotIn("wear", recipe["layers"][1])
        self.assertEqual(recipe["layers"][1]["roughness"], .42)
        self.assertEqual(recipe["decals"][0]["text"], "BAY 07")
        replace = self.call("eval", code='paint hull material="04 Porcelain" roughness=.5; remove badge')
        self.assertIn("badge", replace["changes"]["removed"])
        hull = self.call("inspect")["recipe"]["layers"][1]
        self.assertEqual(hull, {"name": "hull", "select": {"material": "04 Porcelain"}, "roughness": .5})
        self.call("eval", code="clear")
        self.assertEqual(self.call("inspect")["recipe"], {})

    def test_dry_run_and_rejected_batches(self):
        self.call("eval", source=PANEL, code="settings resolution=256; paint coat all=true grain=.2")
        baseline = self.call("tx", action="list")
        recipe = self.call("inspect")["recipe"]
        trial = self.call("eval", code="set coat grain=.9", strict=True, dry_run=True)
        self.assertTrue(trial["dry_run"])
        self.assertEqual(trial["checked"], "texels")
        self.assertIn("coat", trial["changes"]["updated"])
        self.call("eval", code="set coat grain=.9", dry_run=True, fail=True,
                  out=["trial/example.glb", "trial/recipe.json"])
        self.assertFalse((self.root / "trial").exists())
        typo = self.call("eval", code="set coat part=skni", fail=True)
        self.assertIn("skin", typo["error"])
        malformed = self.call("eval", code="settings seed=9\nset coat grain=[.3,]", fail=True)
        self.assertRegex(malformed["error"], r"line 2, column \d+")
        for bad in ["paint unsafe grain=.1", "set coat grain=2", "remove @layer:8",
                    "set coat all=true emissive=false", "move coat 1", "set missing heat=.8",
                    "paint x part=skin wear=.2; decal x part=skin kind=arrow",
                    "decal outside part=skin kind=image image=../missing.png"]:
            with self.subTest(code=bad):
                self.call("eval", code="settings seed=42; " + bad, fail=True)
        # The tiny projection intersects the face but cannot paint a texel at 256.
        tiny = "decal tiny part=skin kind=stripe center=[.413,.273] size_m=[.000002,.000002]"
        missed = self.call("eval", code=tiny, strict=True, fail=True)
        self.assertIn("texel", missed["error"])
        self.assertEqual(self.call("tx", action="list"), baseline)
        self.assertEqual(self.call("inspect")["recipe"], recipe)

    def test_plural_outputs_and_portable_artwork(self):
        folder = self.root / "portable"
        paths = ["portable/plate" + suffix for suffix in
                 (".glb", ".json", ".base.png", ".orm.png", ".normal.png", ".png")]
        saved = self.call("eval", source=PANEL, recipe_file="examples/service-panel.json", resolution=512,
                          code="set @layer:0 name=enamel", out=paths, view="top", size=128, inline=False, png=0)
        glb = Glb(folder / "plate.glb")
        material = glb.doc["materials"][0]
        pbr = material["pbrMetallicRoughness"]
        for texture, suffix in [(pbr["baseColorTexture"], "base"),
                                (pbr["metallicRoughnessTexture"], "orm"),
                                (material["normalTexture"], "normal")]:
            self.assertEqual(glb.check_image(texture, folder / f"plate.{suffix}.png"), 512)
        self.assertEqual(struct.unpack_from(">II", (folder / "plate.png").read_bytes(), 16), (128, 128))
        portable = json.loads((folder / "plate.json").read_text(encoding="utf-8"))
        self.assertEqual(portable["layers"][0]["name"], "enamel")
        art = [d["image"] for d in portable["decals"] if "image" in d]
        self.assertEqual(len(art), 2)
        self.assertCountEqual(art, saved["sidecars"])
        for ref, original in zip(art, ("falcon.png", "hatch.png"), strict=True):
            file = (folder / ref).resolve()
            self.assertTrue(file.is_relative_to(folder))
            self.assertTrue(file.read_bytes() == (EXAMPLES / original).read_bytes())
        # Eliminate cached artwork and the original art paths before replay.
        self.call("tx", action="reset")
        for name in ("falcon.png", "hatch.png"):
            (self.root / "examples" / name).unlink()
        folder.rename(self.root / "moved")
        self.call("eval", source=PANEL, recipe_file="moved/plate.json")
        self.call("export", paths=["copy.glb", "copy.base.png"], inline=False, png=0)
        for suffix in ("glb", "base.png"):
            self.assertTrue((self.root / f"copy.{suffix}").read_bytes() ==
                            (self.root / f"moved/plate.{suffix}").read_bytes())

    def test_grouped_failure_keeps_files_and_session(self):
        self.call("eval", source=PANEL, code="settings resolution=256; paint hull part=skin wear=.2")
        taken = self.root / "taken.glb"
        taken.write_bytes(b"preserve")
        before = set(self.root.rglob("*"))
        state = self.call("tx", action="list")
        recipe = self.call("inspect")["recipe"]
        for paths in [["batch/a.json", "batch/view.png", "taken.glb"],
                      ["batch/b.glb", "batch/B.glb"], ["batch/c.glb", "../outside.png"],
                      ["batch/d.json", "batch/d.art-1.png"]]:
            with self.subTest(paths=paths):
                self.call("eval", code="set hull wear=.7; decal crest part=skin kind=image "
                          "image=examples/falcon.png", out=paths, fail=True)
                self.assertEqual(set(self.root.rglob("*")), before)
                self.assertEqual(taken.read_bytes(), b"preserve")
                self.assertEqual(self.call("tx", action="list"), state)
                self.assertEqual(self.call("inspect")["recipe"], recipe)

    def test_history_and_branching(self):
        self.call("eval", source=PANEL, code="settings resolution=256; paint hull part=skin wear=.2")
        self.call("tx", action="checkpoint", tag="clean")
        initial = self.call("tx", action="list")
        clean = self.call("inspect")["recipe"]
        self.assertEqual(initial["tags"], ["clean"])
        self.assertEqual(initial["checkpoints"], 1)
        self.call("eval", code="set hull wear=.7")
        changed = self.call("tx", action="list")
        edited = self.call("inspect")["recipe"]
        self.assertEqual(changed["undoDepth"], initial["undoDepth"] + 1)
        undo = self.call("tx", action="undo")
        self.assertEqual(undo["recipe"], clean)
        self.assertEqual(undo["redoDepth"], 1)
        self.assertEqual(self.call("tx", action="redo")["recipe"], edited)
        self.call("tx", action="undo")
        self.call("eval", code="set hull wear=.9", dry_run=True)
        self.assertEqual(self.call("tx", action="list")["redoDepth"], 1)
        self.call("eval", code="set hull wear=.8")
        self.assertEqual(self.call("tx", action="list")["redoDepth"], 0)
        self.call("tx", action="redo", fail=True)
        rollback = self.call("tx", action="rollback", tag="clean")
        self.assertEqual(rollback["recipe"], clean)
        dropped = self.call("tx", action="drop", tag="clean")
        self.assertEqual((dropped["tags"], dropped["checkpoints"]), ([], 0))
        self.call("tx", action="rollback", tag="clean", fail=True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
