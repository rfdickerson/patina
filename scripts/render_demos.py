"""Render the demo gallery from the repository root. See RELEASING.md."""
import argparse
import hashlib
from itertools import product
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile, ZipInfo


docs = Path("docs")
gallery = docs / "demos"


def add_notices(archive):
    """Include asset terms with every download and the MIT license with source code."""
    archive.writestr(ZipInfo("ASSETS.md"), Path("ASSETS.md").read_bytes(), ZIP_DEFLATED)
    if any(name.endswith((".py", ".cpp", ".hpp")) for name in archive.namelist()):
        archive.writestr(ZipInfo("LICENSE"), Path("LICENSE").read_bytes(), ZIP_DEFLATED)


def refresh_notices():
    """Update terms without regenerating the meshes, measurements or artwork."""
    for path in sorted(gallery.rglob("*.zip")):
        # Some downloads also hold the only copies of the source assets.
        with tempfile.TemporaryDirectory(dir=path.parent) as staging:
            fresh = Path(staging) / path.name
            with ZipFile(path) as original, ZipFile(fresh, "w") as updated:
                for item in original.infolist():
                    if item.filename not in ("ASSETS.md", "LICENSE"):
                        updated.writestr(item, original.read(item))
                add_notices(updated)
            fresh.replace(path)


def webp(source, name):
    subprocess.run(["magick", source, "-resize", "1200x750^", "-gravity", "center", "-crop", "1200x750+0+0",
                    "+repage", "-strip", "-quality", "88", gallery / f"{name}.webp"], check=True)


def replies(calls, root="."):
    # One local Patina session per model reuses the bake across camera and light changes.
    requests = [{"method": "initialize", "params": {"protocolVersion": "2025-06-18"}}]
    for tool, args in calls:
        requests.append({"method": "tools/call", "params": {"name": tool, "arguments": args}})
    lines = [json.dumps(dict(req, jsonrpc="2.0", id=i)) for i, req in enumerate(requests)]
    process = subprocess.run(["build/patina/patina", "mcp", "--root", root], check=True,
                             input="\n".join(lines) + "\n", text=True, stdout=subprocess.PIPE)
    for i, line in enumerate(process.stdout.splitlines()):
        reply = json.loads(line)
        if "error" in reply or reply["id"] != i:
            raise RuntimeError(reply)
        if i:
            yield reply["result"]


def session(calls):
    for _, reply in zip(calls, replies(calls), strict=True):
        if reply["isError"]:
            raise RuntimeError(reply["structuredContent"])


def render(work, setup, frames):
    calls = [("eval", setup)]
    for name, options in frames.items():
        args = dict(options, size=1200, inline=False, out=str(work / f"{name}.png"))
        calls.append(("preview", args))
    session(calls)
    for name in frames:
        webp(work / f"{name}.png", name)


def read_glb(path):
    data = path.read_bytes()
    size, = struct.unpack_from("<I", data, 12)
    return json.loads(data[20:20 + size]), data[28 + size:]


def write_glb(path, doc, binary):
    body = json.dumps(doc, separators=(",", ":")).encode()
    body += b" " * (-len(body) % 4)
    chunks = struct.pack("<I4s", len(body), b"JSON") + body
    chunks += struct.pack("<I4s", len(binary), b"BIN\0") + binary
    path.write_bytes(struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks)


def field_mesh(source, mesh):
    """Keep the source geometry and material selectors but give every surface the same clay."""
    subprocess.run([os.environ.get("SCULTA_EXE", "sculta"), "eval", "--scene", "--out", mesh, source],
                   check=True, stdout=subprocess.DEVNULL)
    doc, binary = read_glb(mesh)
    clay = dict(baseColorFactor=[.27, .27, .27, 1], metallicFactor=0, roughnessFactor=.67)
    doc["materials"] = [dict(name=m["name"], pbrMetallicRoughness=clay) for m in doc["materials"]]
    write_glb(mesh, doc, binary)


def field_download(source, dest):
    """Keep the full bake's UVs and area-average only the three PNGs appended by Patina."""
    doc, binary = read_glb(source)
    views = doc["bufferViews"]
    if ([img["bufferView"] for img in doc["images"]] != list(range(len(views) - 3, len(views))) or
            [img["name"] for img in doc["images"]] != ["Patina Base Color", "Patina ORM", "Patina Normal"]):
        raise ValueError(f"Unexpected Patina texture layout in {source}")
    packed = bytearray(binary[:views[-3]["byteOffset"]])
    for i, view in enumerate(views[-3:]):
        start = view["byteOffset"]
        png = binary[start:start + view["byteLength"]]
        # Base color needs linear light. ORM and tangent normals already store linear data.
        decode = ["-colorspace", "RGB"] if i == 0 else []
        encode = ["-colorspace", "sRGB"] if i == 0 else []
        scaled = subprocess.check_output(["magick", "png:-", *decode, "-scale", "2048x2048",
                                          *encode, "-strip", "png24:-"], input=png)
        view.update(byteOffset=len(packed), byteLength=len(scaled))
        packed.extend(scaled)
        packed.extend(b"\0" * (-len(packed) % 4))
    doc["buffers"][0]["byteLength"] = len(packed)
    write_glb(dest, doc, packed)


def field_notes(work, captures):
    """Build offline recipe downloads and matched Blender plates, optionally from cached studies."""
    folder = Path("examples/field-notes")
    dest = gallery / "field-notes"
    dest.mkdir(exist_ok=True)
    recipes = {}
    for name, model, eye, fill in (
        ("Vera", "camera", ("-.56", "1", ".375"), ".866"),
        ("Linea", "typewriter", (".48", "1", ".78"), ".874"),
        ("Lido", "scooter", ("1", "1.075", ".371"), ".873"),
    ):
        key = name.lower()
        source = folder / model / f"{model}.sculta"
        finish = source.with_name("finish.txt")
        recipes[key] = finish.read_text(encoding="utf-8")
        study = (captures or work) / name
        mesh = study / f"{name}-mesh.glb"
        textured = study / f"{name}.glb"
        recipe = study / "finish.json"
        if captures:
            for path in (source, finish):
                if (study / path.name).read_bytes() != path.read_bytes():
                    raise ValueError(f"Stale Field Notes captures for {path}")
        else:
            study.mkdir()
            field_mesh(source, mesh)
            session([("eval", dict(source=str(source), code=recipes[key], strict=True,
                                   out=[str(textured), str(recipe)]))])
            subprocess.run(["blender", "-b", "-noaudio", "--factory-startup", "--python-exit-code", "1",
                            "-P", folder / "studio.py", "--", textured, study / name, "--width", "1400",
                            "--samples", "10", "--eye", *eye, "--fill", fill], check=True)
        # Preserve the full 5:4 frame on both sides of the comparison slider.
        for stage in ("clay", "pbr"):
            subprocess.run(["magick", study / f"{name}-{stage}.png", "-strip", "-quality", "94",
                            dest / f"{key}-{stage}.webp"], check=True)
        # Keep the website downloads at 2K. The ZIP retains the recipe at render resolution.
        if json.loads(recipe.read_bytes())["resolution"] == 2048:
            shutil.copyfile(textured, dest / f"{key}.glb")
        else:
            field_download(textured, dest / f"{key}.glb")
        with ZipFile(dest / f"{key}.zip", "w") as archive:
            for path in (mesh, source, finish, recipe):
                archive.writestr(ZipInfo(path.name), path.read_bytes(), ZIP_DEFLATED)
            archive.writestr(ZipInfo("bake.txt"), f"patina bake {mesh.name} --recipe finish.json --out baked\n")
            add_notices(archive)
    (dest / "recipes.js").write_text("const fieldRecipes = " + json.dumps(recipes, indent=2) + ";\n",
                                     encoding="utf-8")


def breakwater(work):
    """Render aligned samples of the iron finish for the offline rust sliders."""
    with ZipFile(gallery / "breakwater-recipe.zip") as archive:
        archive.extractall(work)
    recipe = json.loads((work / "finish.json").read_bytes())
    masks = {m["name"]: m["mask_range"] for m in recipe["masks"] if m["name"] in ("rust", "ember")}
    layers = {layer["name"]: layer for layer in recipe["layers"]}
    # The middle tone at 60% is the downloadable finish. Move both thresholds
    # together, leaving the brass ageing and the oak decals alone.
    shifts = [.195, .122, .063, 0, -.069, -.215]
    tones = [
        dict(tarnish="#240F13", old="#531C1A", new="#943625"),
        {name: layers[name]["color"] for name in ("tarnish", "old", "new")},
        dict(tarnish="#763511", old="#CD701C", new="#F7BA50"),
    ]
    samples = []
    requests = []
    for level, shift in enumerate(shifts[1:], 1):
        for tone, colors in enumerate(tones):
            edits = [f"set {name} mask_range=[{lo + shift:.3f},{hi + shift:.3f}]"
                     for name, (lo, hi) in masks.items()]
            edits.extend(f"set {name} color={color}" for name, color in colors.items())
            name = f"breakwater-{level * 20}-{tone}"
            samples.append(name)
            args = dict(code="\n".join(edits), out=[name + ".png"], inline=False, strict=True,
                        view="back", size=960)
            if not requests:
                args.update(source="shield.glb", recipe_file="finish.json")
            if shift == 0 and tone == 1:
                args["out"].append("breakwater.glb")
            requests.append(("eval", args))

    # Zero rust has no iron oxide layers, so all three tones share one frame.
    samples.append("breakwater-0-1")
    requests.append(("eval", dict(code="remove tarnish; remove old; remove new", inline=False,
                                   out=["breakwater-0-1.png"], view="back", size=960, strict=True)))
    for name, reply in zip(samples, replies(requests, work), strict=True):
        result = reply["structuredContent"]
        if reply["isError"] or result["lint"]:
            raise RuntimeError((name, result))
        subprocess.run(["magick", work / f"{name}.png", "-strip", "-quality", "90",
                        gallery / f"{name}.webp"], check=True)
    shutil.copyfile(work / "breakwater.glb", gallery / "breakwater.glb")
    study = dict(shifts=shifts, tones=tones, recipe=recipe)
    (gallery / "breakwater.js").write_text("const breakwater = " + json.dumps(study, indent=2)
                                           + ";\n", encoding="utf-8")


def lighting(work):
    setup = dict(source="examples/peregrine.glb", recipe_file="examples/rescue.json",
                 code=Path("examples/rescue-weathering.txt").read_text(), strict=True)
    view = dict(view="low-iso", zoom=2.12, focus=[.28, .552])
    frames = {f"hangar-{angle}": dict(view, skybox="examples/hangar_interior_2k.hdr",
                                      sky_rotation=angle, sky_exposure=-.5)
              for angle in range(0, 360, 15)}
    render(work, setup, frames)


def keeper_pipeline(folder, cage):
    # The second target applies the same finish edits as the recorded MCP session.
    rescue = (folder / "rescue.txt").read_text(encoding="utf-8")
    pipeline = dict(version=1, source="game.sculta", high_source="keeper.sculta",
                    recipe_file="recipe.json",
                    bake=dict(godot=True, match_parts=True, cage_m=cage, max_projection_miss=0),
                    checks=dict(max_triangles=24000, max_warnings=0, require_normal=True,
                                require_displacement=True),
                    targets=[dict(name="harbor"), dict(name="rescue", code=rescue)])
    return json.dumps(pipeline, indent=2) + "\n"


def keeper(work):
    folder = Path("examples/harbor-keeper")
    high = folder / "keeper.sculta"
    low = work / "game.sculta"
    model = high.read_text(encoding="utf-8")
    if model.count("_low = 0") != 1:
        raise ValueError("Expected one detail switch in keeper.sculta")
    low.write_text(model.replace("_low = 0", "_low = 1"), encoding="utf-8", newline="\n")
    finish = (folder / "finish.txt").read_text(encoding="utf-8")
    baked = work / "baked"
    cage = .01
    camera = dict(view="front", size=1024)
    lighting = dict(skybox="examples/hangar_interior_2k.hdr", sky_rotation=235, backdrop="studio")
    hero = dict(camera, **lighting)
    # CSS displays the central 16:10 crop, from the helmet to the shoulder.
    detail = dict(camera, zoom=1.16, focus=[.557, .285])
    port = dict(camera, zoom=2.44, focus=[.428, .224])
    calls, frames = [], []

    def frame(label, channel, view=port):
        name = f"keeper-{label}.png"
        frames.append(name)
        options = dict(view, channel=channel, inline=False, out=str(work / name))
        if channel == "shaded":
            options.update(lighting)
        calls.append(("preview", options))

    # A shared pose and camera keep both sides of each comparison aligned.
    calls.append(("eval", dict(source=str(high), code=finish)))
    frame("high-wire", "wireframe")
    frame("high", "shaded")
    calls.append(("preview", dict(hero, source=str(low), resolution=2048, inline=False,
                                  out=str(work / "keeper-source.png"))))
    frame("flat", "relief")
    calls.append(("eval", dict(code=finish)))
    frame("before", "relief")
    calls.append(("bake", dict(hero, high_source=str(high), cage_m=cage, match_parts=True,
                               max_projection_miss=0, godot=True, out=str(baked))))
    frame("game-wire", "wireframe")
    frame("game", "shaded")
    frame("after", "relief")
    frame("port-normal", "normal")
    frame("displacement", "displacement")
    for channel in ("shaded", "base", "roughness", "metallic", "normal", "ao"):
        frame(channel, channel, detail)
    session(calls)

    report = json.loads((baked / "manifest.json").read_bytes())
    atlas = report["atlas"]
    rays = atlas["projection"]
    if atlas["trianglesWithoutOwnTexel"] or atlas["relief"]["undersampledTexels"] or report["lint"]:
        raise ValueError(f"Check Harbor Keeper bake: {report['lint']}")
    # The exact recipe and both Sculta inputs work from an extracted folder.
    # Serve the same sources and measured values offline, without fetch(file:).
    command = (f"patina bake game.sculta --high-source keeper.sculta --match-parts --cage-m {cage} "
               "--max-projection-miss 0 --recipe recipe.json --godot --out baked")
    recipe = (baked / "recipe.json").read_text(encoding="utf-8")
    study = dict(high=report["highTriangles"], low=report["triangles"], cage=cage,
                 hits=rays["hitTexels"], misses=rays["missedTexels"], changed=rays["changedTexels"],
                 displacement=atlas["displacement"], command=command, model=model, finish=recipe,
                 build="patina build pipeline.json --out builds", pipeline=keeper_pipeline(folder, cage))
    bundle = work / "harbor-keeper-recipe.zip"
    with ZipFile(bundle, "w") as archive:
        sources = [high, low, baked / "recipe.json", *sorted(baked.glob("art-*.png"))]
        for path in sources:
            archive.writestr(ZipInfo(path.name), path.read_bytes(), ZIP_DEFLATED)
        archive.writestr(ZipInfo("bake.txt"), command + "\n")
        archive.writestr(ZipInfo("build.txt"), study["build"] + "\n")
        archive.writestr(ZipInfo("pipeline.json"), study["pipeline"], ZIP_DEFLATED)
        add_notices(archive)
    # Replay the download through the same tool an agent uses. Keep the real build
    # report in the offline viewer and verify both variants before updating the site.
    replay = work / "replay"
    with ZipFile(bundle) as archive:
        archive.extractall(replay)
    result, = replies([("build", dict(pipeline_file="pipeline.json", out="builds"))], replay)
    if result["isError"]:
        raise RuntimeError(result["structuredContent"])
    packages = replay / "builds"
    study["report"] = (packages / "build.json").read_text(encoding="utf-8")
    if (json.loads(study["report"]) != result["structuredContent"] or
            (packages / "harbor/model.glb").read_bytes() != (baked / "model.glb").read_bytes() or
            (packages / "rescue/displacement.png").read_bytes() != (baked / "displacement.png").read_bytes()):
        raise ValueError("The downloaded pipeline no longer reproduces the Harbor Keeper bake")
    (gallery / "keeper-bake.js").write_text(
        "const keeperBake = " + json.dumps(study, indent=2) + ";\n", encoding="utf-8")
    shutil.copyfile(bundle, gallery / bundle.name)
    shutil.copyfile(work / "keeper-source.png", docs / "keeper-source.png")
    shutil.copyfile(baked / "preview.png", docs / "keeper-finish.png")
    shutil.copyfile(baked / "model.glb", gallery / "harbor-keeper.glb")
    for channel in ("baseColor", "orm", "normal", "displacement"):
        shutil.copyfile(baked / f"{channel}.png", gallery / f"harbor-keeper.{channel}.png")
    for name in frames:
        shutil.copyfile(work / name, gallery / name)


def workflow(work):
    """Record a repeatable Codex session, including a rejected bake and its repair."""
    with ZipFile(gallery / "harbor-keeper-recipe.zip") as archive:
        archive.extractall(work)
    (work / "recipe.json").rename(work / "original.json")
    sky = "hangar_interior_2k.hdr"
    shutil.copyfile(Path("examples") / sky, work / sky)
    shutil.copyfile("examples/harbor-keeper/rescue.txt", work / "rescue.txt")
    edit, fit = (work / "rescue.txt").read_text().strip().split("\n\n")
    camera = dict(view="front", size=960)
    lighting = dict(skybox=sky, sky_rotation=235, backdrop="studio")
    hose = dict(zoom=2.15, focus=[.295, .327])
    rear = dict(view="back", zoom=3.2, focus=[.595, .59])
    projection = dict(high_source="keeper.sculta", match_parts=True, cage_m=.001)
    repair = dict(cage_m=.01, max_projection_miss=0)
    calls = []

    def record(step, name, **args):
        calls.append(dict(step=step, name=name, arguments=args))

    def preview(step, frame, **options):
        args = {**camera, **options, "inline": False, "out": f"hk-{frame}.png"}
        if args.get("channel", "shaded") == "shaded":
            args.update(lighting)
        record(step, "preview", **args)

    record("brief", "inspect", source="game.sculta")
    preview("brief", "original", recipe_file="original.json")
    record("edit", "eval", code=edit, strict=True)
    preview("edit", "orange")
    preview("inspect", "tight", **rear)
    record("inspect", "eval", code=fit, strict=True)
    preview("inspect", "fitted", **rear)
    preview("inspect", "plate", zoom=3.25, focus=[.406, .545])
    record("failure", "bake", **projection, max_projection_miss=0, godot=True, out="rejected")
    # Preview the failed transfer without publishing an asset. Keep the limit on both bakes.
    preview("failure", "misses", channel="issues", **hose, **projection)
    preview("repair", "clear", channel="issues", **hose, **repair)
    preview("repair", "hose", **hose)
    record("export", "bake", **camera, **lighting, **repair, godot=True, out="baked")

    # Keep the real arguments and just the fields needed to explain each response.
    feed = "Keeper/Engine/feed"
    requests = [(call["name"], call["arguments"]) for call in calls]
    for call, reply in zip(calls, replies(requests, work), strict=True):
        data = reply["structuredContent"]
        if call["arguments"].get("out") == "rejected":
            if not reply["isError"] or feed not in data["error"] or (work / "rejected").exists():
                raise RuntimeError("Expected Patina to reject the short cage before writing files")
            call["result"] = data
            continue
        if reply["isError"]:
            raise RuntimeError(data)
        keys = ("parts", "triangles", "materials", "changes", "files", "resolution",
                "normalMap", "displacementMap", "lint", "out")
        result = call["result"] = {key: data[key] for key in keys if key in data}
        atlas = data.get("atlas", {})
        if "projection" in atlas:
            rays = atlas["projection"]
            rays["byPart"] = {feed: rays["byPart"][feed]}
            result["atlas"] = dict(projection=rays)

    baked = work / "baked"
    report = json.loads((baked / "manifest.json").read_bytes())
    if (report["triangles"] >= 25000 or report["lint"] or report["resolution"] != 2048 or
            report["atlas"]["projection"]["missedTexels"]):
        raise ValueError("HK-08 failed the brief")
    if (baked / "displacement.png").read_bytes() != (gallery / "harbor-keeper.displacement.png").read_bytes():
        raise ValueError("HK-08 should use the same geometry and displacement as HK-07")
    hashes = {name: hashlib.sha256((baked / name).read_bytes()).hexdigest()
              for name in ("model.glb", "normal.png", "displacement.png")}
    capture = json.dumps(dict(calls=calls, sha256=hashes), indent=2)
    (work / "session.json").write_text(capture + "\n", encoding="utf-8")
    with ZipFile(gallery / "hk-08-recipe.zip", "w") as archive:
        for name in ("keeper.sculta", "game.sculta", "original.json", "rescue.txt", "bake.txt",
                     "session.json", sky):
            archive.writestr(ZipInfo(name), (work / name).read_bytes(), ZIP_DEFLATED)
        for path in [baked / "recipe.json", *sorted(baked.glob("art-*.png"))]:
            archive.writestr(ZipInfo(path.name), path.read_bytes(), ZIP_DEFLATED)
        add_notices(archive)
    (gallery / "keeper-session.js").write_text("const keeperSession = " + capture + ";\n", encoding="utf-8")
    for call in calls:
        if call["name"] == "preview":
            shutil.copy(work / call["arguments"]["out"], gallery)
    shutil.copyfile(baked / "model.glb", gallery / "hk-08.glb")
    shutil.copyfile(baked / "preview.png", gallery / "hk-08.png")


def joint(work):
    """Slide one cuff in both Sculta meshes and rebind the same Patina finish."""
    with ZipFile(gallery / "harbor-keeper-recipe.zip") as archive:
        archive.extractall(work)
    code = Path("examples/harbor-keeper/joint.txt").read_text(encoding="utf-8")
    sky = "hangar_interior_2k.hdr"
    shutil.copyfile(Path("examples") / sky, work / sky)
    camera = dict(view="front", size=800, zoom=5.1, focus=[.76, .363], inline=False)
    lit = dict(camera, skybox=sky, sky_rotation=105, sky_exposure=-.45, backdrop="studio")
    positions = range(261, 382, 30)
    calls = []
    for mm in positions:
        for stem in ("game", "keeper"):
            model = (work / f"{stem}.sculta").read_text(encoding="utf-8")
            model = model.replace("_extension_mm = 0", "_extension_mm = 140")
            model = model.replace("_cuff_mm = 321", f"_cuff_mm = {mm}")
            (work / f"{stem}-{mm}.sculta").write_text(model, encoding="utf-8", newline="\n")
        state = dict(source=f"game-{mm}.sculta", high_source=f"keeper-{mm}.sculta")
        if mm == positions[0]:
            state.update(recipe_file="recipe.json", code=code, cage_m=.01, match_parts=True,
                         max_projection_miss=0)
        else:
            state.update(rebind=True)
        calls.append(("eval", dict(state, **lit, out=[f"joint-{mm}-oil.png", f"{mm}/recipe.json"])))
        calls.append(("preview", dict(camera, mask_view="contact", out=f"joint-{mm}-mask.png")))
        calls.append(("preview", dict(camera, channel="base", out=f"joint-{mm}-base.png")))
        # Show the same shaded surfaces without the grease. Restore before changing geometry.
        calls.append(("eval", dict(lit, code="remove oil", out=[f"joint-{mm}-clean.png"])))
        calls.append(("tx", dict(action="undo")))

    readings = []
    for (tool, args), reply in zip(calls, replies(calls, work), strict=True):
        result = reply["structuredContent"]
        if reply["isError"]:
            raise RuntimeError(result)
        if tool != "eval" or "source" not in args:
            continue
        mm = positions[len(readings)]
        atlas = result["atlas"]
        coverage = atlas["proximity"]["contact"]
        count = coverage["texels"]
        layer = next(i for i, layer in enumerate(result["layers"]) if layer.get("name") == "oil")
        if (not count or coverage["byPart"] != {"Keeper/Lift/lift_piston": count} or
                atlas["maskTexels"][str(layer)] != count or atlas["projection"]["missedTexels"] or
                result["lint"] or (work / str(mm) / "recipe.json").read_bytes() !=
                (work / str(positions[0]) / "recipe.json").read_bytes()):
            raise ValueError(f"Check joint at {mm} mm: {coverage}, {result['lint']}")
        readings.append(dict(mm=mm, contact=coverage, misses=atlas["projection"]["missedTexels"]))

    study = dict(code=code.strip(), readings=readings)
    (gallery / "keeper-joint.js").write_text("const keeperJoint = " + json.dumps(study, indent=2)
                                            + ";\n", encoding="utf-8")
    for frame in work.glob("joint-*.png"):
        shutil.copyfile(frame, gallery / frame.name)
    with ZipFile(gallery / "keeper-joint.zip", "w") as archive:
        for path in sorted((work / str(positions[0])).iterdir()):
            archive.writestr(ZipInfo(path.name), path.read_bytes(), ZIP_DEFLATED)
        for stem in ("keeper", "game"):
            archive.writestr(ZipInfo(f"{stem}.sculta"), (work / f"{stem}-321.sculta").read_bytes(),
                             ZIP_DEFLATED)
        archive.writestr(ZipInfo("bake.txt"), (work / "bake.txt").read_bytes(), ZIP_DEFLATED)
        archive.writestr(ZipInfo("joint.txt"), code, ZIP_DEFLATED)
        add_notices(archive)


def panel_sources():
    with ZipFile(gallery / "service-panel.zip", "w") as archive:
        for name in ("service-panel.glb", "service-panel.json", "falcon.png", "hatch.png"):
            source = Path("examples") / name
            archive.writestr(ZipInfo(name), source.read_bytes(), ZIP_DEFLATED)
            if name.endswith(".png"):
                shutil.copyfile(source, gallery / name)
        add_notices(archive)


def panel(work):
    panel_sources()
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

    # Bake once per finish and change only the camera between close-ups.
    calls = []
    for finish in ("aged", "fresh", "no-ao"):
        recipe = json.loads(Path("examples/service-panel.json").read_text())
        if finish == "no-ao":
            recipe.pop("relief_ao_m")
        if finish == "fresh":
            recipe["layers"][0].pop("dirt")
            for decal in recipe["decals"]:
                decal.pop("wear", None)
        path = work / f"{finish}.json"
        path.write_text(json.dumps(recipe))
        calls.append(("eval", dict(source="examples/service-panel.glb", recipe_file=str(path),
                                   resolution=3072)))
        for detail, x in (("badge", .242), ("id", .5), ("vent", .758)):
            if finish == "no-ao" and detail != "vent":
                continue
            out = work / f"print-{detail}-{finish}.png"
            calls.append(("preview", dict(view="top", zoom=2.75, focus=[x, .5], size=1024,
                                          inline=False, out=str(out))))
        if finish == "aged":
            calls.append(("preview", dict(view="top", zoom=2.75, focus=[.758, .5], size=1024,
                                          channel="occlusion", inline=False,
                                          out=str(work / "print-vent-ao.png"))))
    session(calls)
    for source in work.glob("print-*.png"):
        subprocess.run(["magick", source, "-strip", "-quality", "92",
                        gallery / (source.stem + ".webp")], check=True)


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


def shell_edit(preset):
    # Both example recipes start with orange paint. Run the heat bands across
    # the height of the hatch, and clear both overrides when switching away.
    tint = "#FF7028" if preset == "chipped_enamel" else "null"
    axis = "y" if preset == "heat_tinted_titanium" else "null"
    return f"set shell preset={preset} color={tint} axis={axis}"


def material_bundle(library):
    """Pack the editable examples and the exact defaults reported by this build."""
    inputs = {key: [p["roughness"], p["metallic"]] for key, p in library.items()}
    (gallery / "shell-inputs.js").write_text(
        "const shellInputs = " + json.dumps(inputs, indent=2) + ";\n", encoding="utf-8")
    with ZipFile(gallery / "smart-materials.zip", "w") as archive:
        archive.writestr(ZipInfo("presets.json"), json.dumps(library, indent=2) + "\n", ZIP_DEFLATED)
        for path in [Path("examples/materials/README.md"), Path("examples/peregrine.glb"),
                     Path("examples/rook-12/rook-12.sculta")]:
            archive.writestr(ZipInfo(path.name), path.read_bytes(), ZIP_DEFLATED)
        for asset, preset in product(("rook", "peregrine"), library):
            name = f"{asset}-{preset}.json"
            archive.writestr(ZipInfo(name), (gallery / name).read_bytes(), ZIP_DEFLATED)
        add_notices(archive)


def presets(work):
    """Change the shell on each model and export the actual recipe with every view."""
    binary = "build/patina/patina"
    library = json.loads(subprocess.check_output([binary, "inspect", "--topic", "materials"]))["presets"]
    for asset, source, zoom, focus in (
        ("rook", "examples/rook-12/rook-12.sculta", "1.74", "[0.454,0.593]"),
        ("peregrine", "examples/peregrine.glb", "1.35", "[0.381,0.535]"),
    ):
        for preset in library:
            name = f"{asset}-{preset}"
            preview = work / f"{name}.png"
            recipe = work / f"{name}.json"
            subprocess.run([binary, "eval", source, "--recipe", f"examples/materials/{asset}.json",
                            "--code", shell_edit(preset), "--strict", "--view", "low-iso",
                            "--zoom", zoom, "--focus", focus,
                            "--skybox", "examples/hangar_interior_2k.hdr", "--backdrop", "studio",
                            "--sky-rotation", "75", "--sky-exposure", "-0.45",
                            "--size", "1200", "--out", preview, "--out", recipe],
                           check=True, stdout=subprocess.DEVNULL)
            webp(preview, name)
            shutil.copyfile(recipe, gallery / recipe.name)
            print(name, flush=True)
    material_bundle(library)


def workshop(captures):
    for shot, name in (("2-open-bay", "workshop"), ("6-apron", "apron")):
        subprocess.run(["magick", captures / f"{shot}.png", "-resize", "1280x900",
                        Path("examples/comet/screenshots") / f"comet-{name}.png"], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("demo", choices=["keeper", "workflow", "joint", "breakwater", "field-notes", "lighting",
                                         "panel", "normals", "workshop", "presets", "notices"])
    parser.add_argument("--captures", type=Path, help="Workshop shots or cached Field Notes studies")
    args = parser.parse_args()
    gallery.mkdir(exist_ok=True)
    if args.demo == "notices":
        refresh_notices()
        raise SystemExit(0)
    with tempfile.TemporaryDirectory(dir="build") as folder:
        work = Path(folder).resolve().relative_to(Path.cwd())
        if args.demo == "presets":
            presets(work)
        elif args.demo == "workshop":
            workshop(args.captures or Path("out/comet-shots"))
        elif args.demo == "field-notes":
            field_notes(work, args.captures)
        elif args.demo == "keeper":
            keeper(work)
        elif args.demo == "workflow":
            workflow(work)
        elif args.demo == "joint":
            joint(work)
        elif args.demo == "breakwater":
            breakwater(work)
        elif args.demo == "lighting":
            lighting(work)
        elif args.demo == "normals":
            normals(work)
        else:
            panel(work)
