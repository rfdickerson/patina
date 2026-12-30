# Patina 1.0.0

## Release notes

- **Codex and Claude Code.** Use the [setup helper](README.md#connect-an-mcp-client) from a checkout or an extracted ZIP. Both clients support the full and compact tool profiles. Each Patina stdio process keeps its own model and editing history.
- **Runtime ZIP.** The [runtime package](RUNTIME.md) contains the same executable and helper as the full distribution, with notices and setup instructions. It excludes the site and sample assets. Patina's original software code is [MIT licensed](LICENSE). [Asset redistribution](ASSETS.md) is pending review.

- **Game asset pipelines.** `patina build` and the MCP `build` tool run the same [versioned JSON pipeline](README.md#declarative-game-asset-pipelines). A dry run checks the selected targets in memory. A successful build writes a package per target and a shared `build.json` report.
- **Smart materials.** Twelve presets work on named parts and source materials. The [interactive comparison](docs/index.html#presets) includes each finish on Rook and Peregrine with a downloadable recipe for each view. Use `patina inspect --topic materials` for defaults. Per-layer seeds isolate surface edits. The substrate has its own roughness and metallic response.
- **Godot 4.** The opt-in [Godot export](README.md#export-to-godot-4) routes lightmap UVs, enables mip filtering and supplies an editor import script with DDS packages. A new atlas invalidates old tangents even when the original bake has no relief.
- **Normal transfer.** Projection diagnostics identify unmatched paths, missed rays and cross-part hits. The issues view highlights these areas. Use `--max-projection-miss` for a per-part limit. Patina retries edge misses at higher precision, so projected maps may differ from earlier builds.
- **Examples and delivery.** The offline demo includes Harbor Keeper’s five material views and game downloads, cockpit lighting, decal toggles and a relightable vent. Run `patina --version` to check the executable. The ZIP includes the site, recipes, example sources, dependency notices and tests.

Existing recipes keep their material behavior by default. The new preset names and fields require 1.0. Reload the MCP server after upgrading. Use the original untextured mesh and your saved recipe to rebuild an asset.

## Release checklist

1. Verify the version in CMakeLists.txt, vcpkg.json, README.md and docs/index.html.
2. Check [asset permissions](ASSETS.md) and keep the full ZIP, the repository containing the examples and the site private while asset review is pending. The runtime ZIP contains no samples. After any notice changes, run `python3 scripts/render_demos.py notices` to refresh all downloadable archives and rerun the site checks.
3. Check both Linux and Windows jobs for the candidate commit. For a local release, run the README build commands, then run `python3 register_mcp.py --check` from the checkout with Python 3.11+. Test direct Sculta loading and run the [client checks](#verify-the-installed-clients) on a machine with the clients installed.
4. Generate the archive with `cmake --build build/patina --target package`. Run `python3 tests/check_package.py PATH_TO_ZIP` with the adjacent SHA256 file. This verifies the checksum, extracted version, relocated MCP setup, demo files, preset previews, building bake and mask export. Run `python3 scripts/package_runtime.py PATH_TO_ZIP` on that same platform to extract and test the runtime ZIP. Check the adjacent SHA256 files for both artifacts.
5. Review the changes and artifact contents for machine-specific paths and credentials. Include the examples, docs, notices and test sources. Keep local builds, generated bakes and client configuration out of Git.
6. Open `docs/index.html` locally. Check the [Codex replay](docs/index.html#workflow) through the failed bake, retry and HK-08 downloads. Check the four hero comparisons, both smart material models and downloads, the demo gallery, normal mapping, the Rook layer inspector and quickstart. Links target `rfdickerson/patina`.
7. After approval to publish, use the verified platform ZIPs and checksums from the same commit. Only include material cleared for distribution, including in any source archive. The build workflow only uploads private CI artifacts.

## Verify the installed clients

With Codex CLI and Claude Code available on PATH, run from the checkout or full ZIP.

```bash
python3 tests/check_clients.py
python3 tests/check_clients.py --compact
```

These opt-in tests use temporary client settings and a disposable project. Codex executes direct app-server MCP requests. Claude Code checks its local registration, then uses a loopback-only scripted Messages endpoint to drive the real client with the same configuration. It needs local process and loopback access. No model account or API key is required. The tests verify inspection, an inline PNG, a saved recipe and a textured GLB. When both clients run, their output bytes must match. To test one installed client pass `--client codex` or `--client claude`. To exercise the runtime ZIP, extract it and add `--server /path/to/extracted/patina` to the command from the checkout or full ZIP.

## Reproduce the website examples

Run from the repository root with a Release build in `build/patina`, Sculta on PATH, Python 3.11+ and GNU time on Linux.

- `python3 scripts/render_site.py` regenerates the six Rook previews and text recipes. It overwrites those assets under `docs/`.
- Run `python3 scripts/render_demos.py field-notes` with Sculta, Blender and ImageMagick 7 to rebuild the [Field Notes comparisons](docs/index.html#field-notes), Patina code, 2K models and recipe archives. Add `--captures out/field-notes` to reuse matching studio renders. Check all three sliders and compare each saved text file with its [source recipe](examples/field-notes/README.md).
- For the [Field Notes UV comparisons](docs/index.html#uv), run `python3 scripts/benchmark_uv.py` with NumPy 2, Pillow and Shapely 2. Add `--study vera`, `--study linea` or `--study lido` to rebuild one study. The script reuses archived Meshy outputs offline. Lido’s overlap diagnostic uses a C++23 compiler and nlohmann/json headers on the include path or in `build/patina-deps/include`. Check the [measurement method](examples/field-notes/uv-study.md) before publishing.
- Render the matching 3D views with `blender -b -noaudio --factory-startup --python-exit-code 1 -P scripts/uv_checker.py -- --study vera --smart build/uv-study/vera/vera-matched.glb --meshy build/uv-study/vera/vera-meshy.glb --classes build/uv-study/vera --out docs/demos/uv-study/vera`. Replace `vera` with `lido` or `linea` for the other studies. Keep Linea’s output directory at `docs/demos/uv-study` for existing links.
- For the Rook [normal transfer study](examples/rook-12/README.md#projection-review), follow the lighter Rook commands at `--size 1000`. Use the original source without projection for the reference and add `--channel issues` to a separate low mesh render. Save the three views as `docs/demos/rook-high.png`, `rook-low.png` and `rook-issues.png`. For the hero’s plain `rook-source.png`, preview the original at 2048 with `--view low-iso --size 1200` and no recipe.
- `python3 scripts/render_demos.py presets` regenerates all 24 previews and downloadable 2K recipes from the preset catalog. The WebP previews require ImageMagick 7. Run `python3 scripts/verify_materials.py out/material-replay --all` with a fresh directory to compare the base color, ORM and normal maps from each CLI edit with its download in a fresh MCP session. Add `--resolution 512` for a faster check or omit `--all` to check just the two enamel examples. The script prints wall time and peak memory for each CLI run.
- Run `python3 scripts/render_demos.py keeper` with a current build to regenerate Harbor Keeper’s comparisons, game GLB, normal and displacement maps, recipe ZIP and offline source viewer. Extract the [recipe ZIP](docs/demos/harbor-keeper-recipe.zip) and run `patina build pipeline.json --out robots` there. Check `robots/build.json` for both finishes and compare their normal and displacement maps. The [Sculta and Patina guide](examples/harbor-keeper/README.md) describes the models. Use `lighting` and `panel` for the 24 hangar angles and eight decal combinations. Those WebP previews require ImageMagick 7.
- Run `python3 scripts/render_demos.py workflow` to record the Patina MCP calls and rebuild the HK-08 previews, GLB and recipe ZIP. It uses `docs/demos/harbor-keeper-recipe.zip` and [rescue.txt](examples/harbor-keeper/rescue.txt). Regenerate `keeper` first if the base model, artwork or finish changed.
- Run `python3 scripts/render_demos.py joint` after `keeper` to regenerate the [hydraulic lift study](docs/index.html#joint) and its recipe ZIP. Verify the slider in the four views and run `python3 tests/check_site.py` to check the five bake reports and downloads.
- `python3 scripts/render_demos.py normals` saves aligned base color and tangent-space normal previews for the interactive vent. Check the highlights move as the light rotates and disappear when the map is off.
- `python3 scripts/render_demos.py breakwater` uses the shield mesh, artwork and finish in `docs/demos/breakwater-recipe.zip` to regenerate the 16 WebP frames, slider settings and default 2K GLB. Use ImageMagick 7. Check [both rust sliders](docs/index.html#breakwater) and bake a saved JSON recipe with the extracted files.
- Follow the [Comet guide](examples/comet/README.md#edit-the-station-and-render-the-comparison) to build the full Sculta station and capture it in Godot. Include the [close-up rust mask](examples/comet/README.md#add-fine-corrosion-for-close-views) before importing. Use `--resolution 1920x1350` for the Godot verification captures. Copy `comet-source.png`, `comet-clean.png` and `comet-finish.png` to `docs/`. Check the glass in `4-glazing.png`.
- Run `python3 scripts/render_demos.py workshop --captures out/comet-shots` to update `docs/comet-workshop.png` for the standalone Comet guide.
- Use the same guide to refresh the three Patina views. Copy the clean preview, rust mask and weathered preview to `docs/comet-showroom.png`, `docs/comet-rust.png` and `docs/comet-weathered.png` respectively.
- Run `python3 scripts/benchmark_site.py > build/site-runs.json` separately from rendering. This runs three fresh 2048px GLB exports per asset. It prints each completed measurement to stderr and saves the complete report to stdout. Compare the recorded lint counts and output sizes across trials.
- When publishing new measurements, replace `docs/benchmarks.json` and update the table, platform and warning notes in `docs/index.html`. Run `python3 tests/check_site.py` and `node --check docs/patina.js`.
- For ChatGPT Sites, use the contents of `docs/` at the existing Patina site's web root. Preserve the audience and confirm the URL and file contents after deployment.
