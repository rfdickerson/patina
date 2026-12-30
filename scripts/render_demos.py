"""Render the demo gallery from the repository root. See RELEASING.md."""
import argparse
from itertools import product
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED


docs = Path("docs")
gallery = docs / "demos"


def webp(source, name, gravity="center"):
    subprocess.run(["magick", source, "-resize", "1200x750^", "-gravity", gravity, "-crop", "1200x750+0+0",
                    "+repage", "-strip", "-quality", "88", gallery / f"{name}.webp"], check=True)


def render(work, setup, frames):
    # One local Patina session per model reuses the bake across camera and light changes.
    requests = [{"method": "initialize", "params": {"protocolVersion": "2025-06-18"}},
                {"method": "tools/call", "params": {"name": "eval", "arguments": setup}}]
    for name, options in frames.items():
        args = dict(options, size=1200, inline=False, out=str(work / f"{name}.png"))
        requests.append({"method": "tools/call", "params": {"name": "preview", "arguments": args}})
    lines = [json.dumps(dict(req, jsonrpc="2.0", id=i)) for i, req in enumerate(requests)]
    process = subprocess.run(["build/patina/patina", "mcp", "--root", "."], check=True,
                             input="\n".join(lines) + "\n", text=True, stdout=subprocess.PIPE)
    for line in process.stdout.splitlines():
        reply = json.loads(line)
        if "error" in reply or reply["result"].get("isError"):
            raise RuntimeError(reply)
    for name in frames:
        webp(work / f"{name}.png", name)


def lighting(work):
    setup = dict(source="examples/peregrine.glb", recipe_file="examples/rescue.json",
                 code=Path("examples/rescue-weathering.txt").read_text(), strict=True)
    view = dict(view="low-iso", zoom=2.12, focus=[.28, .552])
    frames = {f"hangar-{angle}": dict(view, skybox="examples/hangar_interior_2k.hdr",
                                      sky_rotation=angle, sky_exposure=-.5)
              for angle in range(0, 360, 15)}
    render(work, setup, frames)


def radio(work):
    folder = Path("examples/radio")
    source = folder / "coast.sculta"
    subprocess.run(["build/patina/patina", "preview", source, "--resolution", "4096",
                    "--view", "low-iso", "--size", "900", "--out", work / "radio-source.png"],
                   check=True, stdout=subprocess.DEVNULL)
    setup = dict(source=str(source), code=(folder / "finish.txt").read_text(), strict=True,
                 view="low-iso", size=900, inline=False, out=[str(work / "radio-finish.png")])
    frames = {f"radio-{channel}": dict(view="low-iso", zoom=1.28, focus=[.49, .648], channel=channel)
              for channel in ("shaded", "base", "roughness", "metallic")}
    render(work, setup, frames)
    for name in ("radio-source.png", "radio-finish.png"):
        shutil.copyfile(work / name, docs / name)
    with ZipFile(gallery / "coast-88.zip", "w") as archive:
        for name in ("README.md", "coast.sculta", "finish.txt"):
            archive.writestr(ZipInfo(str(folder / name)), (folder / name).read_bytes(), ZIP_DEFLATED)


def panel(work):
    recipe = json.loads(Path("examples/service-panel.json").read_text())
    for art in ("falcon.png", "hatch.png"):
        shutil.copyfile(Path("examples") / art, work / art)

    def group(decal):
        if decal.get("image") == "falcon.png" or decal.get("text") == "PEREGRINE":
            return "badge"
        if decal["kind"] == "height" or decal.get("text") == "CAUTION":
            return "vent"
        return "stripes"

    frames = {}
    for flags in product([False, True], repeat=3):
        enabled = [key for key, on in zip(("badge", "stripes", "vent"), flags) if on]
        name = "-".join(["panel", *enabled])
        path = work / f"{name}.json"
        decals = [item for item in recipe["decals"] if group(item) in enabled]
        path.write_text(json.dumps(dict(recipe, decals=decals)))
        frames[name] = dict(recipe_file=str(path), view="top")
    render(work, dict(source="examples/service-panel.glb"), frames)


def normals(work):
    # Keep the vectors lossless. The website lights this planar region directly.
    for channel in ("normal", "base"):
        path = work / f"vent-{channel}.png"
        subprocess.run(["build/patina/patina", "preview", "examples/service-panel.glb",
                        "--recipe", "examples/service-panel.json", "--view", "top",
                        "--channel", channel, "--zoom", "3.25", "--focus", "[0.751,0.49]",
                        "--resolution", "3072", "--size", "800", "--out", path],
                       stdout=subprocess.DEVNULL, check=True)
        shutil.copyfile(path, gallery / path.name)


def presets(work):
    """Change the shell on each model and export the actual recipe with every view."""
    binary = "build/patina/patina"
    library = json.loads(subprocess.check_output([binary, "inspect", "--topic", "materials"]))["presets"]
    for asset, source, zoom, focus in (
        ("rook", "examples/rook-12/rook-12.sculta", "1.98", "[0.461,0.606]"),
        ("peregrine", "examples/peregrine.glb", "1.52", "[0.364,0.531]"),
    ):
        for preset in library:
            name = f"{asset}-{preset}"
            preview = work / f"{name}.png"
            recipe = work / f"{name}.json"
            # Removing the enamel tint lets each other material supply its own pigment.
            edit = [] if preset == "chipped_enamel" else ["--code", f"set shell preset={preset} color=null"]
            subprocess.run([binary, "eval", source, "--recipe", f"examples/materials/{asset}.json",
                            *edit, "--strict", "--view", "low-iso", "--zoom", zoom, "--focus", focus,
                            "--size", "1200", "--out", preview, "--out", recipe],
                           check=True, stdout=subprocess.DEVNULL)
            webp(preview, name)
            shutil.copyfile(recipe, gallery / recipe.name)
            print(name, flush=True)


def workshop(captures):
    for shot in ("2-open-bay", "3-workshop", "4-glazing", "5-tools"):
        # Keep the bay number at the bottom of the glazed door in frame.
        webp(captures / f"{shot}.png", shot[2:], "south" if shot == "4-glazing" else "center")
    subprocess.run(["magick", captures / "2-open-bay.png", "-resize", "1280x900",
                    docs / "comet-workshop.png"], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("demo", choices=["radio", "lighting", "panel", "normals", "workshop", "presets"])
    parser.add_argument("--captures", type=Path, default=Path("out/comet-shots"))
    args = parser.parse_args()
    gallery.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as folder:
        work = Path(folder).resolve().relative_to(Path.cwd())
        if args.demo == "presets":
            presets(work)
        elif args.demo == "workshop":
            workshop(args.captures)
        elif args.demo == "radio":
            radio(work)
        elif args.demo == "lighting":
            lighting(work)
        elif args.demo == "normals":
            normals(work)
        else:
            panel(work)
