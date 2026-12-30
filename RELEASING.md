# Patina 1.0.0

## Release notes

- **Smart materials.** Four presets work on named parts and source materials. Use `patina inspect --topic materials` for defaults. The [example recipes](examples/materials) and [interactive comparison](docs/index.html#presets) use the same chipped enamel on two models. Per-layer seeds isolate surface edits. The substrate has its own roughness and metallic response.
- **Godot 4.** The opt-in [Godot export](README.md#export-to-godot-4) routes lightmap UVs, enables mip filtering and supplies an editor import script with DDS packages. A new atlas invalidates old tangents even when the original bake has no relief.
- **Normal transfer.** Projection diagnostics identify unmatched paths, missed rays and cross-part hits. The issues view highlights these areas. Use `--max-projection-miss` for a per-part limit. Patina retries edge misses at higher precision, so projected maps may differ from earlier builds.
- **Examples and delivery.** The offline demo includes the Coast 88 radio, Comet workshop, cockpit lighting, decal toggles and a relightable vent. Run `patina --version` to check the executable. The ZIP includes the site, recipes, example sources, dependency notices and tests.

Existing recipes keep their material behavior by default. The new preset names and fields require 1.0. Reload the MCP server after upgrading. Use the original untextured mesh and your saved recipe to rebuild an asset.

## Release checklist

1. Verify the version in CMakeLists.txt, vcpkg.json, README.md and docs/index.html.
2. Confirm project licensing and distribution rights for the code, example models and artwork. The repository contains dependency notices and a CC0 environment credit. No project-wide license has been selected.
3. Check the Linux and Windows builds in the GitHub Actions workflow. For a local release, run the README build commands, then run `python3 register_mcp.py --check` from the checkout. Test direct Sculta loading on a machine with Sculta installed.
4. Generate the archive with `cmake --build build/patina --target package`. Run `python3 tests/check_package.py PATH_TO_ZIP` with the adjacent SHA256 file. This verifies the checksum, extracted version, demo files, preset previews, building bake and mask export.
5. Review the changes and artifact contents for machine-specific paths and credentials. Include the examples, docs, notices and test sources. Keep local builds, generated bakes and client configuration out of Git.
6. Open `docs/index.html` locally. Check all four comparison slider assets, both smart material models and downloads, the demo gallery, normal mapping, the Rook layer inspector and quickstart. Links target `rfdickerson/patina`.
7. After approval to publish, tag the tested commit and attach the verified platform ZIPs and checksums to its release. The build workflow only uploads CI artifacts.

## Reproduce the website examples

Run from the repository root with a Release build in `build/patina`, Sculta on PATH, Python 3.11+ and GNU time on Linux.

- `python3 scripts/render_site.py` regenerates the six Rook previews and text recipes. It overwrites those assets under `docs/`.
- For the Rook [normal transfer study](examples/rook-12/README.md#projection-review), follow the lighter Rook commands at `--size 1000`. Use the original source without projection for the reference and add `--channel issues` to a separate low mesh render. Save the three views as `docs/demos/rook-high.png`, `rook-low.png` and `rook-issues.png`. For the hero’s plain `rook-source.png`, preview the original at 2048 with `--view low-iso --size 1200` and no recipe.
- `python3 scripts/render_demos.py presets` regenerates the eight 2K material studies and downloadable JSON recipes. Run `python3 scripts/verify_materials.py out/material-replay` with a fresh directory to compare all three texture atlases from each enamel example against its download in a fresh MCP session. The script prints wall time and peak memory for each CLI run.
- Run `python3 scripts/render_demos.py radio`, then repeat with `lighting` and `panel` to refresh the radio comparison, downloadable example, channel views, 24 hangar angles and eight decal combinations. The script uses ImageMagick 7 with WebP support to encode the gallery previews.
- `python3 scripts/render_demos.py normals` saves aligned base color and tangent-space normal previews for the interactive vent. Check the highlights move as the light rotates and disappear when the map is off.
- Follow the [Comet guide](examples/comet/README.md#edit-the-station-and-render-the-comparison) to build the full Sculta station and capture it in Godot. Include the [close-up rust mask](examples/comet/README.md#add-fine-corrosion-for-close-views) before importing. Use `--resolution 1920x1350` for the Godot verification captures. Copy `comet-source.png`, `comet-clean.png` and `comet-finish.png` to `docs/`. Check the glass in `4-glazing.png`.
- Run `python3 scripts/render_demos.py workshop --captures out/comet-shots` to update the four workshop views and `docs/comet-workshop.png` from those Godot captures.
- Use the same guide to refresh the three Patina views. Copy the clean preview, rust mask and weathered preview to `docs/comet-showroom.png`, `docs/comet-rust.png` and `docs/comet-weathered.png` respectively.
- Run `python3 scripts/benchmark_site.py > build/site-runs.json` separately from rendering. This runs three fresh 2048px GLB exports per asset. It prints each completed measurement to stderr and saves the complete report to stdout. Compare the recorded lint counts and output sizes across trials.
- When publishing new measurements, replace `docs/benchmarks.json` and update the table, platform and warning notes in `docs/index.html`. Run `python3 tests/check_site.py` and `node --check docs/patina.js`.
- For ChatGPT Sites, use the contents of `docs/` at the existing Patina site's web root. Preserve the audience and confirm the URL and file contents after deployment.
