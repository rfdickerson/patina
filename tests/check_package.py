"""Exercise an actual distribution outside the build tree, without Sculta."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile


def check(archive):
    archive = Path(archive)
    checksum, name = Path(str(archive) + ".sha256").read_text().split()
    assert name == archive.name and hashlib.sha256(archive.read_bytes()).hexdigest() == checksum
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(archive) as package:
        package.extractall(tmp)
        root, = Path(tmp).iterdir()
        exe = root / ("patina.exe" if os.name == "nt" else "patina")
        exe.chmod(0o755)
        for name in ("README.md", "ROADMAP.md", "AGENT_GUIDE.md", "RELEASING.md", "vcpkg.json",
                     "tests/test_patina.py", "tests/test_smart_materials.py", "tests/verify_import.gd",
                     "scripts/render_demos.py", "examples/materials/rook.json",
                     "examples/materials/peregrine.json", "docs/index.html",
                     "docs/patina.css", "docs/patina.js", "examples/rook-12/masks.txt",
                     "docs/demos/coast-88.zip", "docs/demos/hangar-240.webp",
                     "docs/demos/panel-badge-stripes-vent.webp", "docs/demos/open-bay.webp",
                     "docs/demos/vent-base.png", "docs/demos/vent-normal.png",
                     "docs/demos/radio-shaded.webp", "examples/radio/coast.sculta", "examples/radio/finish.txt",
                     "docs/comet-clean.png", "docs/comet-workshop.png", "examples/comet/comet.sculta",
                     "examples/comet/clean.txt", "examples/comet/godot/finish_slider.gd",
                     "examples/comet/godot/Forecourt.tscn", "examples/comet/godot/compare.gd",
                     "examples/comet/godot/Station/model.glb.import", "examples/comet/godot/verify.gd",
                     "licenses/bcdec.txt", "licenses/bc7enc.txt", "licenses/stb.txt",
                     "licenses/nlohmann-json.txt"):
            assert (root/name).stat().st_size, name
        version = json.loads((root/"vcpkg.json").read_bytes())["version"]
        assert root.name == archive.stem and root.name.startswith(f"Patina-{version}-")
        assert subprocess.check_output([exe, "--version"], text=True).strip() == f"Patina {version}"
        assert not (root/"patina-mcp.toml").exists()
        assert not any(p.name in (".git", ".godot", "__pycache__", ".env") for p in root.rglob("*"))
        page = (root/"docs/index.html").read_text(encoding="utf8")
        for asset in re.findall(r'data-key="(.*?)"', page):
            for suffix in ("source", "finish"):
                assert (root/f"docs/{asset}-{suffix}.png").is_file()
        for mask in re.findall(r'data-img="(.*?)"', page):
            assert (root/f"docs/{mask}.png").is_file()
        # Check the portable artwork even on machines without the Sculta CLI.
        # test_comet_source exercises the actual geometry and UV routing.
        station = root/"examples/comet"
        recipe = json.loads((station/"finish.json").read_bytes())
        images = {d["image"] for d in recipe["decals"] if "image" in d}
        assert images == {"pavement.png", "roof.png", "runoff.png"}
        for name in images:
            assert (station/name).read_bytes().startswith(b"\x89PNG\r\n\x1a\n"), name
        args = ["examples/relay.glb", "--recipe", "examples/relay.json", "--resolution", "512"]
        subprocess.run([exe, "bake", *args, "--mesh-maps", "--dds", "--godot", "--out", "baked"],
                       cwd=root, check=True, stdout=subprocess.DEVNULL, timeout=90)
        out = root/"baked"
        report = json.loads((out/"manifest.json").read_bytes())
        assert report["version"] == version
        for name in report["files"]:
            assert (out/name).stat().st_size, name
        assert len(report["atlas"]["meshMaps"]["channels"]) == 6
        assert report["atlas"]["namedMaskTexels"]["exposed"] > 0
        assert (out/"model.glb").read_bytes()[:4] == b"glTF"
        assert (out/"normal.dds").read_bytes()[:4] == b"DDS "
        assert "extends EditorScenePostImport" in (out/report["godot"]["importScript"]).read_text()
        subprocess.run([exe, "export", *args, "--mask-view", "soot", "--out", "relay.mask.png"],
                       cwd=root, check=True, stdout=subprocess.DEVNULL, timeout=60)
        assert (root/"relay.mask.png").read_bytes()[:4] == b"\x89PNG"
        subprocess.run([sys.executable, root/"tests/check_site.py"], cwd=root, check=True)
        for recipe in (root/"docs/demos").glob("peregrine-*.json"):
            preview = root / (recipe.stem + ".png")
            subprocess.run([exe, "preview", "examples/peregrine.glb", "--recipe", recipe,
                            "--resolution", "512", "--size", "128", "--out", preview],
                           cwd=root, check=True, stdout=subprocess.DEVNULL, timeout=60)
            assert preview.read_bytes()[:4] == b"\x89PNG"
        print(f"Verified {archive} with {len(report['files'])} relay bake outputs.")


if __name__ == "__main__":
    check(sys.argv[1])
