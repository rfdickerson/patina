"""Exercise an actual distribution with Python 3.11+ outside the build tree, without Sculta."""
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile
import zipfile


def check_members(package):
    """Keep local settings out of the distribution and the downloadable example ZIPs."""
    seen = set()
    for entry in package.infolist():
        name = entry.filename.casefold().removesuffix("/")
        assert name not in seen, f"Duplicate archive path: {entry.filename}"
        seen.add(name)
        assert not stat.S_ISLNK(entry.external_attr >> 16), entry.filename
        assert "\\" not in name and ":" not in name, entry.filename
        for part in name.split("/"):
            assert part and not part.startswith((".", "patina-mcp.")), entry.filename
            assert part != "__pycache__" and not part.endswith((".pyc", ".pyo")), entry.filename


def check(archive):
    if not __debug__:
        sys.exit("Package checks require Python assertions. Disable -O and PYTHONOPTIMIZE.")
    archive = Path(archive)
    checksum, name = Path(str(archive) + ".sha256").read_text().split()
    with archive.open("rb") as stream:
        assert name == archive.name and hashlib.file_digest(stream, "sha256").hexdigest() == checksum
    with tempfile.TemporaryDirectory(prefix="Patina package ") as tmp, zipfile.ZipFile(archive) as package:
        check_members(package)
        package.extractall(tmp)
        root, = Path(tmp).iterdir()
        for download in root.rglob("*.zip"):
            with zipfile.ZipFile(download) as nested:
                check_members(nested)
                assert nested.testzip() is None, download
        exe = root / ("patina.exe" if os.name == "nt" else "patina")
        # Python's ZIP extractor doesn't restore Unix execute permissions.
        if os.name != "nt":
            assert package.getinfo(f"{root.name}/patina").external_attr >> 16 & stat.S_IXUSR
        exe.chmod(0o755)
        checkout = Path(__file__).resolve().parents[1]
        for notice in ("LICENSE", "ASSETS.md"):
            content = (root/notice).read_bytes()
            assert content and content == (checkout/notice).read_bytes(), notice
        for name in ("README.md", "REFERENCE.md", "ROADMAP.md", "AGENT_GUIDE.md", "RELEASING.md", "vcpkg.json",
                     "register_mcp.py", "RUNTIME.md", "scripts/package_runtime.py", "tests/test_registration.py",
                     "tests/check_clients.py", "tests/check_claude.py",
                     "tests/test_mcp.py", "tests/test_sculta_mcp.py",
                     "tests/test_patina.py", "tests/test_smart_materials.py", "tests/verify_import.gd",
                     "tests/test_pipeline.py", "examples/relay.pipeline.json",
                     "scripts/uv_probe.cpp", "src/uv_raster.hpp", "src/patina.hpp",
                     "scripts/render_demos.py", "examples/materials/rook.json",
                     "examples/materials/peregrine.json", "examples/rook-12/masks.txt",
                     "docs/index.html", "docs/agent-setup.md", "docs/guide.html", "docs/patina.css", "docs/patina.js",
                     "docs/showcase.css", "docs/showcase.js", "docs/guide.css", "docs/guide.js",
                     "docs/demos/harbor-keeper.glb", "docs/demos/harbor-keeper.normal.png",
                     "docs/demos/harbor-keeper.displacement.png", "docs/demos/harbor-keeper-recipe.zip",
                     "docs/demos/shell-inputs.js", "docs/demos/service-panel.zip",
                     "docs/demos/keeper-bake.js", "docs/demos/keeper-session.js",
                     "docs/demos/keeper-joint.js", "docs/demos/keeper-joint.zip",
                     "docs/demos/breakwater.js", "docs/demos/breakwater-recipe.zip",
                     "docs/demos/breakwater.glb",
                     "docs/demos/hk-08.glb", "docs/demos/hk-08-recipe.zip",
                     "docs/demos/keeper-shaded.png", "docs/demos/keeper-normal.png",
                     "examples/harbor-keeper/keeper.sculta", "examples/harbor-keeper/finish.txt",
                     "examples/harbor-keeper/rescue.txt", "examples/harbor-keeper/joint.txt",
                     "examples/harbor-keeper/spray.png", "examples/harbor-keeper/spall.png",
                     "docs/demos/panel-badge-stripes-vent.webp", "docs/demos/hangar-240.webp",
                     "docs/demos/keeper-flat.png", "docs/demos/keeper-after.png",
                     "examples/radio/coast.sculta", "examples/radio/finish.txt",
                     "examples/comet/screenshots/comet-clean.png", "examples/comet/screenshots/comet-workshop.png", "examples/comet/screenshots/comet-apron.png",
                     "examples/comet/comet.sculta",
                     "examples/comet/clean.txt", "examples/comet/godot/finish_slider.gd",
                     "examples/comet/godot/Forecourt.tscn", "examples/comet/godot/compare.gd",
                     "examples/comet/godot/Station/model.glb.import", "examples/comet/godot/verify.gd",
                     "licenses/bcdec.txt", "licenses/bc7enc.txt", "licenses/stb.txt",
                     "licenses/nlohmann-json.txt"):
            assert (root/name).stat().st_size, name
        version = json.loads((root/"vcpkg.json").read_bytes())["version"]
        platform = "win64" if os.name == "nt" else "Linux"
        assert root.name == archive.stem == f"Patina-{version}-{platform}"
        assert subprocess.check_output([exe, "--version"], text=True).strip() == f"Patina {version}"
        assert (root/"RELEASING.md").read_text(encoding="utf-8").startswith(f"# Patina {version}\n")
        subprocess.run([sys.executable, root/"register_mcp.py", "--check"], cwd=tmp, check=True, timeout=90)
        home = (root/"docs/index.html").read_text(encoding="utf8")
        for asset in re.findall(r'data-key="(.*?)"', home):
            if asset == "vera":
                for stage in ("clay", "pbr"):
                    assert (root/f"docs/demos/field-notes/vera-{stage}.webp").is_file()
                continue
            for suffix in ("source", "finish"):
                assert (root/f"docs/{asset}-{suffix}.png").is_file()
        for mask in re.findall(r'data-img="(.*?)"', home):
            assert (root/f"docs/{mask}.png").is_file()
        # Check the portable artwork even on machines without the Sculta CLI.
        # test_comet_source exercises the actual geometry and UV routing.
        station = root/"examples/comet"
        recipe = json.loads((station/"finish.json").read_bytes())
        images = {d["image"] for d in recipe["decals"] if "image" in d}
        assert images == {"aggregate.png", "oil-drips.png", "old-grease.png", "pavement.png",
                          "roof.png", "runoff.png", "seam-oxide.png"}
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
        build = subprocess.check_output([exe, "build", "examples/relay.pipeline.json",
                                         "--target", "review", "--out", "relay-build"], cwd=root, timeout=60)
        built = root/"relay-build"
        assert json.loads((built/"build.json").read_bytes()) == json.loads(build)
        for name in ("baseColor.png", "normal.png", "orm.png"):
            assert (built/"review"/name).read_bytes() == (out/name).read_bytes(), name
        subprocess.run([sys.executable, root/"tests/check_site.py"], cwd=root, check=True)
        with zipfile.ZipFile(root/"docs/demos/smart-materials.zip") as library:
            info = subprocess.check_output([exe, "inspect", "--topic", "materials"], cwd=root)
            assert json.loads(library.read("presets.json")) == json.loads(info)["presets"]
        for recipe in (root/"docs/demos").glob("peregrine-*.json"):
            preview = root / (recipe.stem + ".png")
            subprocess.run([exe, "preview", "examples/peregrine.glb", "--recipe", recipe,
                            "--resolution", "512", "--size", "128", "--out", preview],
                           cwd=root, check=True, stdout=subprocess.DEVNULL, timeout=60)
            assert preview.read_bytes()[:4] == b"\x89PNG"
        print(f"Verified {archive} with {len(report['files'])} relay bake outputs.")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Usage: python tests/check_package.py PATH_TO_ONE_ZIP")
    check(sys.argv[1])
