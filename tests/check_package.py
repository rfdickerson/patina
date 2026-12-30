"""Exercise an actual distribution outside the build tree, without Sculta."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile


def check(archive):
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(archive) as package:
        package.extractall(tmp)
        root, = Path(tmp).iterdir()
        exe = root / ("patina.exe" if os.name == "nt" else "patina")
        exe.chmod(0o755)
        for name in ("README.md", "ROADMAP.md", "AGENT_GUIDE.md", "docs/index.html",
                     "docs/patina.css", "docs/patina.js", "examples/rook-12/masks.txt",
                     "licenses/bcdec.txt", "licenses/bc7enc.txt", "licenses/stb.txt",
                     "licenses/nlohmann-json.txt"):
            assert (root/name).stat().st_size, name
        page = (root/"docs/index.html").read_text(encoding="utf8")
        for asset in re.findall(r'data-key="(.*?)"', page):
            for suffix in ("source", "finish"):
                assert (root/f"docs/{asset}-{suffix}.png").is_file()
        for mask in re.findall(r'data-img="(.*?)"', page):
            assert (root/f"docs/{mask}.png").is_file()
        args = ["examples/relay.glb", "--recipe", "examples/relay.json", "--resolution", "512"]
        subprocess.run([exe, "bake", *args, "--mesh-maps", "--dds", "--out", "baked"],
                       cwd=root, check=True, stdout=subprocess.DEVNULL, timeout=90)
        out = root/"baked"
        report = json.loads((out/"manifest.json").read_bytes())
        for name in report["files"]:
            assert (out/name).stat().st_size, name
        assert len(report["atlas"]["meshMaps"]["channels"]) == 6
        assert report["atlas"]["namedMaskTexels"]["exposed"] > 0
        assert (out/"model.glb").read_bytes()[:4] == b"glTF"
        assert (out/"normal.dds").read_bytes()[:4] == b"DDS "
        subprocess.run([exe, "export", *args, "--mask-view", "soot", "--out", "relay.mask.png"],
                       cwd=root, check=True, stdout=subprocess.DEVNULL, timeout=60)
        assert (root/"relay.mask.png").read_bytes()[:4] == b"\x89PNG"
        print(f"Verified {archive} with {len(report['files'])} relay bake outputs.")


if __name__ == "__main__":
    check(sys.argv[1])
