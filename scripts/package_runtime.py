"""Build and smoke-test an asset-free runtime from a verified native Patina release ZIP."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def package_runtime(archive):
    checksum = archive.with_suffix(".zip.sha256")
    if checksum.read_text().split() != [sha256(archive), archive.name]:
        raise ValueError(f"Checksum mismatch for {archive.name}")
    platform = "win64" if os.name == "nt" else "Linux"
    exe = "patina.exe" if os.name == "nt" else "patina"
    runtime = archive.stem + "-runtime"
    # Select individual files, never directories. In particular, no demo or sample data ships here.
    files = (exe, "LICENSE", "ASSETS.md", "RUNTIME.md", "register_mcp.py", "vcpkg.json",
             "licenses/bc7enc.txt", "licenses/bcdec.txt", "licenses/nlohmann-json.txt", "licenses/stb.txt")
    with tempfile.TemporaryDirectory(prefix="Patina runtime ", dir=archive.parent) as staging:
        work = Path(staging).resolve()
        output = work / (runtime + ".zip")
        with ZipFile(archive) as source:
            version = json.loads(source.read(f"{archive.stem}/vcpkg.json"))["version"]
            if archive.name != f"Patina-{version}-{platform}.zip":
                raise ValueError("Expected the full release ZIP for this platform")
            with ZipFile(output, "w") as package:
                for name in files:
                    data = source.read(f"{archive.stem}/{name}")
                    if not data:
                        raise ValueError(f"Empty release file: {name}")
                    item = ZipInfo(f"{runtime}/{name}")
                    item.create_system = 3  # Store Unix modes, including the executable bit.
                    item.external_attr = (0o100755 if name == exe else 0o100644) << 16
                    package.writestr(item, data, ZIP_DEFLATED)

        with ZipFile(output) as package:
            if package.namelist() != [f"{runtime}/{name}" for name in files]:
                raise ValueError("Unexpected runtime contents")
            package.extractall(work)
        root = work / runtime
        binary = root / exe
        binary.chmod(0o755)  # Python's ZIP extractor ignores the Unix execute bit.
        if subprocess.check_output([binary, "--version"], text=True, timeout=15).strip() != f"Patina {version}":
            raise ValueError("Runtime version mismatch")
        for profile in ([], ["--compact"]):
            subprocess.run([sys.executable, root / "register_mcp.py", "--check", *profile],
                           cwd=work, check=True, timeout=60)
        digest = output.with_suffix(".zip.sha256")
        digest.write_text(f"{sha256(output)}  {output.name}\n", encoding="ascii", newline="\n")
        output.replace(archive.parent / output.name)
        digest.replace(archive.parent / digest.name)
        print(f"Verified {output.name} with {len(files)} runtime files.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="Full platform ZIP with adjacent .sha256")
    args = parser.parse_args()
    package_runtime(args.archive)
