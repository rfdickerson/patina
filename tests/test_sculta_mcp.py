"""Live optional Sculta MCP to Patina MCP integration test. No Python packages required."""

import base64
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
from check_glb import Glb

PATINA = Path(sys.argv.pop(1)).resolve()
SCULTA = shutil.which("sculta-mcp") or shutil.which("sculta-mcp.exe")
if not SCULTA:
    installed = Path.home() / "AppData/Local/sculta/bin/sculta-mcp.exe"
    SCULTA = installed if installed.is_file() else None


def session(command, cwd, calls):
    init = {"protocolVersion": "2024-11-05", "capabilities": {},
            "clientInfo": {"name": "patina-integration", "version": "1"}}
    messages = [{"id": 0, "method": "initialize", "params": init},
                {"method": "notifications/initialized", "params": {}}]
    for i, (name, arguments) in enumerate(calls, 1):
        messages.append({"id": i, "method": "tools/call", "params": {"name": name, "arguments": arguments}})
    stream = "".join(json.dumps(dict(jsonrpc="2.0", **m)) + "\n" for m in messages)
    child = subprocess.run(command, cwd=cwd, input=stream, capture_output=True, timeout=30, encoding="utf-8")
    assert child.returncode == 0, child.stderr
    replies = [json.loads(line) for line in child.stdout.splitlines()]
    assert len(replies) == len(calls) + 1, child.stderr
    for i, reply in enumerate(replies):
        assert reply["id"] == i and "error" not in reply, str(reply)[:500]
        assert not reply["result"].get("isError"), str(reply)[:500]
    assert replies[0]["result"]["protocolVersion"] == init["protocolVersion"]
    return [r["result"]["content"] for r in replies[1:]]


@unittest.skipUnless(SCULTA, "Optional sculta-mcp is not installed")
class ScultaMcpTest(unittest.TestCase):
    def test_finish_survives_geometry_revision(self):
        temp = tempfile.TemporaryDirectory(dir=PATINA.parent, prefix="Sculta to Patina ")
        self.addCleanup(temp.cleanup)
        work = Path(temp.name)
        plate = 'plate = box(2,1,.08) | mat("12 Porcelain", color=(.8,.9,.8)) | group("Wing/Skin")'
        latch = ('latch = box(.26,.1,.04) | move(.7,.28,.06) | mat("23 Steel", metallic=.9) '
                 '| group("Wing/Hardware")')
        # Change the panel width in the same Sculta session, retaining the latch.
        session([SCULTA], work, [
            ("eval", {"code": plate + "\n" + latch, "strict": True, "scene": True, "out": ["panel.glb"]}),
            ("eval", {"code": plate.replace("box(2,", "box(2.6,"), "strict": True, "scene": True,
                      "out": ["wider.glb"]}),
        ])
        code = '''settings resolution=256
paint coat group=Skin part=plate material="12 Porcelain" surface=plane color="#195F7B" roughness=.6
set coat roughness=.37
decal registration part=plate kind=text text=07 axis=y height_m=.01 color="#FFF2B3"'''
        inspected, painted, rebound, undo, replay = session([PATINA, "mcp", "--root", work], work, [
            ("inspect", {"source": "panel.glb", "part": "plate"}),
            ("eval", {"code": code, "strict": True, "preview": True, "view": "top", "size": 128,
                      "out": ["preview.png", "coat.json", "panel.normal.png", "finished.glb"]}),
            ("eval", {"source": "wider.glb", "rebind": True, "out": ["rebound.glb"]}),
            ("tx", {"action": "undo"}),
            ("eval", {"source": "wider.glb", "recipe_file": "coat.json", "strict": True,
                      "out": ["refitted.glb"]}),
        ])
        self.assertEqual(json.loads(rebound[0]["text"])["reboundFrom"], "panel.glb")
        self.assertEqual(json.loads(undo[0]["text"])["source"], "panel.glb")
        self.assertEqual((work / "rebound.glb").read_bytes(), (work / "refitted.glb").read_bytes())
        feature, = json.loads(inspected[0]["text"])["features"]["items"]
        self.assertEqual(feature["path"], "Wing/Skin/plate")
        self.assertEqual(feature["material"], "12 Porcelain")
        self.assertEqual(feature["surfaces"], ["plane"])
        self.assertEqual(painted[1]["mimeType"], "image/png")
        preview = base64.b64decode(painted[1]["data"], validate=True)
        self.assertEqual(preview[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(preview, (work / "preview.png").read_bytes())
        self.assertEqual(struct.unpack_from(">II", preview, 16), (128, 128))
        recipe = json.loads((work / "coat.json").read_text(encoding="utf-8"))
        self.assertEqual(recipe["layers"][0]["roughness"], .37)
        self.assertEqual(recipe["decals"][0]["text"], "07")

        for result, original, finished, width in ((painted, "panel.glb", "finished.glb", 2.0),
                                                  (replay, "wider.glb", "refitted.glb", 2.6)):
            report = json.loads(result[0]["text"])
            self.assertEqual(report["checked"], "texels")
            self.assertTrue(report["normalMap"])
            layer, = report["layers"]
            self.assertEqual((layer["name"], layer["parts"], report["parts"]), ("coat", 1, 2))
            self.assertEqual(report["decals"][0]["name"], "registration")
            self.assertGreater(report["atlas"]["decalTexels"][0], 0)
            self.assertGreater(report["atlas"]["relief"]["decalSlopeTexels"], 0)
            source, baked = Glb(work / original), Glb(work / finished)
            self.assertEqual(source.doc["nodes"], baked.doc["nodes"])
            mesh = next(m for m in baked.doc["meshes"] if m["name"] == "plate")
            prim, = mesh["primitives"]
            xx = [x for x, y, z in baked.corners(prim, "POSITION")]
            self.assertAlmostEqual(max(xx) - min(xx), width, places=5)
            baked.check_tangents(prim)
            material = baked.doc["materials"][prim["material"]]
            self.assertEqual(material["name"], "12 Porcelain")
            self.assertEqual(material["normalTexture"]["index"], 2)
            if original == "panel.glb":
                self.assertEqual(baked.check_image(material["normalTexture"], work / "panel.normal.png"), 256)


if __name__ == "__main__":
    unittest.main(verbosity=2)
