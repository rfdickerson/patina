"""Measure texel ownership on both unmodified layouts, including unbakeable UV overlaps."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

import numpy as np

from uv_metrics import load


def probe(paths, grids):
    here = Path(__file__).resolve().parent
    headers = here if (here / "uv_raster.hpp").is_file() else here.parent / "src"
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp, "uv_probe")
        raw = Path(tmp, "corners.bin")
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++23", "-O2", "-I", headers,
                        "-I", "build/patina-deps/include", here / "uv_probe.cpp", "-o", binary], check=True)
        results = {}
        for key, path in paths.items():
            _, uv = load(path)
            if not np.isfinite(uv).all() or uv.min() < 0 or uv.max() > 1:
                raise ValueError(f"Invalid coordinates in {path}")
            uv.astype(np.float32).tofile(raw)
            counts = subprocess.check_output([binary, raw, *map(str, grids)], text=True).splitlines()
            results[key] = dict(zip(map(str, grids), map(int, counts), strict=True))
        return results


if __name__ == "__main__":
    paths = {key: f"{key}-uv.glb" for key in ("meshy", "smart")}
    print(json.dumps(probe(paths, (1024, 2048, 3072, 4096)), indent=2))
