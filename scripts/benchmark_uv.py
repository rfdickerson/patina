"""Rebuild the paired Field Notes studies from saved Meshy UV Unwrap exports, offline."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

import numpy as np
from PIL import Image, ImageDraw

from render_demos import add_notices, read_glb, write_glb
from uv_metrics import audit, compare, load, stretch
from uv_probe import probe


DEST = Path("docs/demos/uv-study")
STUDIES = ("vera", "linea", "lido")
SIZE = 3072
GRIDS = (1024, 2048, 3072, 4096)
PALETTE = ("#77daca", "#379baf", "#f2bf66", "#ec4466")


def neutral(source, dest, name):
    """Remove trailing image data and texture bindings only. Retain all vertex attributes."""
    doc, binary = read_glb(source)
    views = doc["bufferViews"]
    start = len(views) - len(doc["images"])
    if [im["bufferView"] for im in doc["images"]] != list(range(start, len(views))):
        raise ValueError("Expected trailing embedded images")
    binary = binary[:views[start]["byteOffset"]]
    del views[start:]
    doc["buffers"][0]["byteLength"] = len(binary)
    for key in ("images", "textures", "samplers"):
        doc.pop(key, None)
    doc["materials"] = [{"name": name} for _ in doc["materials"]]
    write_glb(dest, doc, binary)


def atlas(model, key, work, dest):
    """Illustrate each triangle at its exported UVs. The plots are never used for measurement."""
    xyz, uv = load(model)
    bins = np.digitize(stretch(xyz, uv), [1.05, 1.25, 1.5], right=True).astype("uint8")
    bins.tofile(work / f"{key}-stretch.bin")
    n = 4608
    image = Image.new("RGB", (n, n), "#0c141d")
    draw = ImageDraw.Draw(image)
    for triangle, color in zip(uv * n, bins, strict=True):
        draw.polygon(tuple(triangle.ravel()), fill=PALETTE[color], outline="#1e3f48")
    image.resize((1536, 1536), Image.Resampling.LANCZOS).save(dest / f"{key}-atlas.webp", quality=93)


def evaluate(exe, mesh, resolution, output=None):
    mode = "smart" if output else "preserve"
    command = [exe, "eval", mesh, "--uv-mode", mode, "--uv-padding", "2",
               "--resolution", str(resolution), "--strict"]
    command += ["--out", output] if output else ["--dry-run"]
    result = json.loads(subprocess.check_output(command, stderr=subprocess.PIPE))
    if result["checked"] != "texels":
        raise ValueError("Exact sampling check did not run")
    return result["atlas"]


def inspect_layout(exe, model, values):
    """Keep strict bake validation distinct from raster-only measurements."""
    try:
        layouts = {str(n): evaluate(exe, model, n) for n in GRIDS}
    except subprocess.CalledProcessError as exc:
        message = json.loads(exc.stderr or exc.output).get("error", "")
        if not message.startswith("Overlapping TEXCOORD_0"):
            raise
        diagnostics = audit(*load(model))
        if not diagnostics["overlapPairs"]:
            raise ValueError("Could not independently confirm the overlap") from exc
        return dict(values, **diagnostics, strictError=message)
    fixed = layouts[str(SIZE)]
    if not np.isclose(values["uvArea"], fixed["coverage"]):
        raise ValueError("UV area disagrees with Patina")
    return dict(values, charts=fixed["charts"], seamLength_m=fixed["seamLength_m"],
                nonManifoldEdges=fixed["nonManifoldEdges"], overlapPairs=0, overlapArea=0,
                missed={n: result["trianglesWithoutOwnTexel"] for n, result in layouts.items()})


def build(exe, root, study, meshy):
    # Preserve the original public Linea links.
    dest = DEST if study == "linea" else DEST / study
    archive = dest / f"{study}-uv.zip"
    work = root / study
    work.mkdir(parents=True, exist_ok=True)
    dest.mkdir(parents=True, exist_ok=True)
    name = study.capitalize()
    original = work / f"{study}-original.glb"
    with ZipFile(DEST.parent / "field-notes" / f"{study}.zip") as z:
        original.write_bytes(z.read(f"{name}-mesh.glb"))
    original_hash = hashlib.sha256(original.read_bytes()).hexdigest()
    uploaded = work / f"{study}-upload.glb"
    variant = work / f"{study}.sculta"
    source_files = [uploaded] if study == "linea" else [uploaded, variant]
    if meshy is None:
        meshy = work / f"{study}-meshy.glb"
        with ZipFile(archive) as z:
            saved = json.loads(z.read("results.json"))
            for file in [meshy, *source_files]:
                file.write_bytes(z.read(file.name))
            if (original_hash != saved["originalSha256"] or
                    hashlib.sha256(uploaded.read_bytes()).hexdigest() != saved["uploadedSha256"] or
                    hashlib.sha256(meshy.read_bytes()).hexdigest() != saved["meshySha256"]):
                raise ValueError(f"Saved inputs no longer match the {name} study")
    elif study == "linea":
        uploaded.write_bytes(original.read_bytes())
    else:
        # New comparisons supply the exact lightweight input alongside the returned GLB.
        for file in source_files:
            file.write_bytes(meshy.with_name(file.name).read_bytes())
    uploaded_count = len(load(uploaded, geometry_only=True)[0])
    if uploaded_count > 40000:
        raise ValueError(f"{name} exceeds the Meshy UV Unwrap face limit")
    common = work / "meshy-uv.glb"
    smart = work / "smart-uv.glb"
    exported = work / f"{study}-matched.glb"
    neutral(meshy, common, name)
    with tempfile.TemporaryDirectory(dir=work) as scratch:
        fresh = Path(scratch) / exported.name
        generated = evaluate(exe, common, SIZE, fresh)
        fresh.replace(exported)
    neutral(exported, smart, name)
    metrics = compare(common, smart)
    report = dict(patina=subprocess.check_output([exe, "--version"], text=True).strip(),
                  originalTriangles=len(load(original, geometry_only=True)[0]),
                  originalSha256=original_hash, uploadedTriangles=uploaded_count,
                  uploadedSha256=hashlib.sha256(uploaded.read_bytes()).hexdigest(),
                  meshySha256=hashlib.sha256(meshy.read_bytes()).hexdigest(),
                  resolution=SIZE, padding=2, boostedCharts=generated["boostedCharts"],
                  alignedCharts=generated["alignedCharts"], stripCharts=generated["stripCharts"])
    for key, model, raw, values in zip(("meshy", "smart"), (common, smart), (meshy, exported), metrics):
        if not all(np.array_equal(a, b) for a, b in zip(load(raw), load(model))):
            raise ValueError(f"Neutralization changed {key} geometry or UVs")
        report[key] = inspect_layout(exe, model, values)
        atlas(model, key, work, dest)

    # If either layout overlaps, run the same ownership probe on both frozen maps.
    # Verify every count where a strict bake was also possible.
    report["sampling"] = "strict"
    if any("strictError" in report[key] for key in ("meshy", "smart")):
        report["sampling"] = "diagnostic"
        for key, counts in probe({"meshy": common, "smart": smart}, GRIDS).items():
            if report[key].setdefault("missed", counts) != counts:
                raise ValueError("Raster ownership disagrees with strict validation")
        source_files += [Path("scripts/uv_probe.py"), Path("scripts/uv_probe.cpp"),
                         Path("src/uv_raster.hpp"), Path("src/patina.hpp")]

    text = json.dumps(report, indent=2, allow_nan=False) + "\n"
    # The archive is also the source for offline rebuilds. Keep it intact on failure.
    with tempfile.TemporaryDirectory(dir=dest) as staging:
        fresh = Path(staging) / archive.name
        with ZipFile(fresh, "w") as z:
            z.writestr(ZipInfo(f"{study}-meshy.glb"), meshy.read_bytes(), ZIP_DEFLATED)
            for file in (*source_files, common, smart, Path(__file__).with_name("uv_metrics.py")):
                z.writestr(ZipInfo(file.name), file.read_bytes(), ZIP_DEFLATED)
            z.writestr(ZipInfo("results.json"), text)
            z.writestr(ZipInfo("README.md"), Path("examples/field-notes/uv-study.md").read_bytes())
            add_notices(z)
        fresh.replace(archive)
    (dest / "results.js").write_text(f"const {study}UV = " + text.rstrip() + ";\n", encoding="utf8")
    print(text)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("--patina", type=Path, default=Path("build/patina/patina"))
    args.add_argument("--work", type=Path, default=Path("build/uv-study"))
    args.add_argument("--study", choices=STUDIES, help="Rebuild one study. Defaults to all three.")
    args.add_argument("--meshy", type=Path, help="Unmodified Meshy GLB. Defaults to the archived export.")
    opts = args.parse_args()
    if opts.meshy and not opts.study:
        args.error("--meshy requires --study")
    for study in (opts.study,) if opts.study else STUDIES:
        build(opts.patina, opts.work, study, opts.meshy)
