# Patina 1.0.0

**Turn a plain 3D model into a textured game asset.** Give Codex or Claude Code a static GLB or Sculta model and describe the finish. Patina unwraps the mesh, applies materials and decals, and bakes a GLB with embedded textures on your machine. Save the recipe to repeat the bake from the command line.

[Interactive demo](https://rfdickerson.github.io/patina/) · [Download Patina](https://github.com/rfdickerson/patina/releases/latest) · [Agent guide](AGENT_GUIDE.md) · [CLI quickstart](#first-bake) · [Linux build](#build-on-linux) · [Windows build](#build-on-windows)

| Peregrine · spacecraft | Harbor Keeper · robot | Rook 12 · robot |
| --- | --- | --- |
| ![Peregrine](docs/peregrine-finish.png) | ![Harbor Keeper](docs/keeper-finish.png) | ![Rook](docs/rook-finish.png) |
| [Rescue finish](examples/rescue.json) | [Bake the lens and fittings](examples/harbor-keeper/README.md) | [High-to-low workflow](examples/rook-12/README.md) |

## Install in Codex or Claude Code

Open your project and paste this prompt. The setup helper uses Python 3.11+ on Linux x64 or Windows x64.

> Follow https://raw.githubusercontent.com/rfdickerson/patina/main/docs/agent-setup.md to install Patina MCP for this project.

Start a new session and check `/mcp`. With an untextured `prop.glb` in your project, try this request.

> Use Patina to give prop.glb a worn blue enamel finish. Show me a before-and-after preview, then export the textured GLB and recipe to a new folder.

Prefer a manual install? [Download a runtime ZIP and its checksum](https://github.com/rfdickerson/patina/releases/latest) and follow the [runtime guide](RUNTIME.md). The small runtime works with your own models. The [examples folder](examples/) includes sample models and recipes. See the [MIT license for the software](LICENSE) and [separate asset terms](ASSETS.md).

## Explore the demos

**[Field Notes · From greyscale mesh to PBR](https://rfdickerson.github.io/patina/#field-notes)** · Drag the comparison slider over a twin-lens camera, a portable typewriter and a motor scooter under matching studio lights. Read the Patina code alongside each model or browse the [Sculta sources and recipes](examples/field-notes/README.md).

[Try six finishes on Rook](https://rfdickerson.github.io/patina/#finishes), [toggle the service panel decals](https://rfdickerson.github.io/patina/#decals) and [compare normal mapping on the low-poly lens](https://rfdickerson.github.io/patina/#normals). The [PBR channels](https://rfdickerson.github.io/patina/#harbor-keeper) and [lighting demo](https://rfdickerson.github.io/patina/#lighting) also work offline.

**[Weather the Breakwater shield](https://rfdickerson.github.io/patina/#breakwater)** · Adjust the rust amount and color on the iron rim and boss. The browser blends 16 Patina previews. Choose **Save recipe** to keep your settings. Extract the [source ZIP](docs/demos/breakwater-recipe.zip), put `breakwater.json` beside `shield.glb`, and run `patina bake shield.glb --recipe breakwater.json --view back --out game` there. The [2K GLB](docs/demos/breakwater.glb) uses the default finish.

**[Try the high-to-low bake](https://rfdickerson.github.io/patina/#bake)** · One [Harbor Keeper design](examples/harbor-keeper/README.md) produces a 121,448-triangle reference and a 23,796-triangle game mesh. Compare the wireframes and inspect the screw slots before and after transfer. Download the [GLB](docs/demos/harbor-keeper.glb), [2K normal map](docs/demos/harbor-keeper.normal.png), [16-bit displacement map](docs/demos/harbor-keeper.displacement.png) or [both Sculta sources and the Patina recipe](docs/demos/harbor-keeper-recipe.zip).

**New in 1.0** · [Game asset pipelines](#declarative-game-asset-pipelines), [reusable smart materials](#smart-materials), [Godot 4 delivery](#export-to-godot-4), regenerated tangents when UVs change, and [per-part normal transfer checks](#bake-high-poly-normals-onto-a-low-poly-model). Existing recipes retain their original material defaults. See the [release notes](RELEASING.md).

## First bake

For this example, build from source or put the extracted runtime on your PATH and replace `./build/patina/patina` with `patina`. Run from the repository root. Use a fresh output directory. This example needs no Sculta installation.

```bash
./build/patina/patina bake examples/relay.glb --recipe examples/relay.json --mesh-maps --dds --out out/relay
```

On Windows use `./build/patina/patina.exe`. In a binary package use `./patina` or `./patina.exe`. Open `out/relay/preview.png` and import `model.glb` into the engine. The package contains [mesh maps](#bake-mesh-maps), [GPU textures](#export-gpu-textures), a portable recipe and diagnostics.

## Declarative game asset pipelines

A recipe describes a finish. A pipeline pairs it with source meshes, names the packages to build and sets checks for delivery. Keep the JSON alongside the inputs so an agent and CI can run the same build. Try the [Relay pipeline](examples/relay.pipeline.json) without Sculta.

```bash
./build/patina/patina build examples/relay.pipeline.json --target review --dry-run
./build/patina/patina build examples/relay.pipeline.json --out out/relay-build
```

A dry run bakes the selected targets in memory and checks actual texel coverage. Omit `--target` to run every target. With `--out`, choose a new or empty directory. Each target gets a [bake package](#read-a-bake) under its name, such as `out/relay-build/game/model.glb`. Patina stages the packages together. If a target fails, it publishes none of them. Use the final `build.json` as the completion marker for the whole build. It contains the same JSON report as stdout.

For a high-to-low example, extract the [Harbor Keeper ZIP](docs/demos/harbor-keeper-recipe.zip). With Sculta and Patina on PATH, run `patina build pipeline.json --out robots` in that folder to build both `harbor` and `rescue`. A minimal pipeline for just the base finish uses these same inputs.

```json
{
  "version": 1,
  "source": "game.sculta",
  "high_source": "keeper.sculta",
  "recipe_file": "recipe.json",
  "bake": {"match_parts": true, "cage_m": 0.01, "max_projection_miss": 0},
  "checks": {"max_triangles": 24000, "require_normal": true, "require_displacement": true},
  "targets": [{"name": "harbor", "bake": {"godot": true}}]
}
```

- Set `version` to `1` and give `targets` one to eight entries. Each `name` starts with an ASCII letter or digit and can contain letters, digits, `_` and `-` up to 64 characters. Avoid Windows device names. Names must be unique ignoring case.
- Each target needs a `source` of its own or one inherited from the pipeline. `high_source`, `recipe_file` and [Patina edits](#edit-by-name) in `code` are optional. Resolve inputs and images named in `code` relative to the pipeline file. Artwork inside a recipe stays relative to that recipe.
- Target fields override shared defaults. A target's `code` replaces shared edits. Patina loads the recipe, applies the edits and then applies bake options. Targets can override individual keys in `bake` and `checks`.
- Set atlas options (`resolution`, `uv_mode`, `uv_padding`, `texels_per_meter`), preview options (`view`, `size`), projection options (`cage_m`, `match_parts`, `max_projection_miss`) and delivery options (`mesh_maps`, `dds`, `godot`, `lightmap_uv`) under `bake`.
- Under `checks`, `max_triangles` limits the game mesh and `max_warnings` limits the number of `lint` entries. One entry can cover many texels. Set `require_normal` or `require_displacement` to demand those maps. For a per-part limit on missed rays use `bake.max_projection_miss`.

Run `patina schema pipeline` for the JSON Schema or `patina inspect --topic pipeline` for help. Both MCP profiles support the [build workflow](AGENT_GUIDE.md#build-a-pipeline).

## Smart materials

Try the same chipped enamel on a [spacecraft](examples/materials/peregrine.json) and a [robot](examples/materials/rook.json). Both recipes paint a layer called `shell` with the same orange tint, wear and seed. They select different source materials and adjust the grain and edge widths to fit each machine. The ship runs directly from the included GLB. The robot requires Sculta.

```bash
./build/patina/patina inspect --topic materials
./build/patina/patina preview examples/peregrine.glb --recipe examples/materials/peregrine.json --view low-iso --out out/enamel-ship.png
./build/patina/patina preview examples/rook-12/rook-12.sculta --recipe examples/materials/rook.json --view low-iso --out out/enamel-rook.png
```

[Download the library](docs/demos/smart-materials.zip) with both source models, the preset defaults and all 24 recipes. Each effect strength accepts a value from 0 to 1. You can also use any of these controls directly on a paint layer.

| Layer preset | What to look for | Adjustable effect |
| --- | --- | --- |
| `chipped_enamel` | Broken paint reveals the substrate near raised edges. | `chips` scales flaking with `wear`. |
| `salt_stained_paint` | Pale mineral crusts trace drying marks on teal enamel. | `salt` |
| `oxidized_aluminum` | Rough, pale oxidation gives way to polished metal along worn edges. | `oxide` |
| `rusted_iron` | Rough orange pits cluster in recesses on dark iron. | `rust` |
| `aged_brass` | Blue-green corrosion gathers in recesses while edges stay bright. | `verdigris` |
| `greased_steel` | A dark, glossy oil film pools in recesses. | `grease` |
| `brushed_steel` | Fine parallel lines give steel a satin finish. | `brushing` |
| `heat_tinted_titanium` | Heat shifts the metal from gold through violet to blue along the chosen axis. | `heat` |
| `muddy_rubber` | Damp earth collects near the ground and in the tread. Scuffs remain dielectric. | `mud` |
| `weathered_wood` | Irregular growth rings and pores follow the grain axis. | `wood` |
| `carbon_fiber` | Dark fiber bundles cross in a two-over, two-under twill. | `weave` |
| `worn_leather` | Dark creases mark the pebbled hide and scuffs lighten raised edges. | `leather` |

In MCP, use `inspect(topic="materials")` or read `patina://spec/materials` for the exact defaults. Try this `eval` request on a fresh source.

```json
{"source":"examples/peregrine.glb","code":"paint shell material=\"06 Ceramic\" preset=chipped_enamel color=#FF7028 scale_m=.32 width_m=.07 wear=.97 seed=126","view":"low-iso","preview":true}
```

To compare finishes, send this second `eval` request in the same session. It clears the orange tint, keeps the original wear and seed, and runs the brush lines across the ship.

```json
{"code":"set shell preset=brushed_steel color=null brushing=.82 axis=x","compare":"previous","view":"low-iso","preview":true}
```

Use `set shell brushing=.35` to soften the lines or `set shell brushing=null` to restore the preset strength. When switching presets, remove any effect overrides you no longer want. In JSON, put `"preset": "brushed_steel"` alongside the layer’s `select` object. The portable recipe stores the preset name and your overrides.

On an unmasked layer, a preset replaces the paint fields, pattern scale and wear width with its defaults, then applies your overrides. With `mask` or `use_mask`, Patina blends the preset’s paint fields and your paint overrides at each texel. Set scale, width, axis, relief and seed on an unmasked layer. These effects act before decals. Use `dirt` for deposits over lettering.

### Make grease follow a joint

[Slide the cuff in the demo](https://rfdickerson.github.io/patina/#joint) or [download the two Sculta models and full recipe](docs/demos/keeper-joint.zip). Compare the grease, bare steel, base color and mask at five positions. Patina recomputes the mask at bake time.

On [Harbor Keeper](examples/harbor-keeper/keeper.sculta), `near_path` identifies the cuff and `path` limits the grease to its piston. The mask is strongest within 4 mm of the cuff and fades to zero at 42 mm. Move the cuff in Sculta and rebake to move the grease with it.

```text
mask contact op=proximity path=Keeper/Lift/lift_piston near_path=Keeper/Lift/lift_cuff mask_range=[.042,.004]
paint oil all=true use_mask=contact preset=greased_steel color=#402213 roughness=.17
```

For either `mask=proximity` or `op=proximity`, combine one or more of `near_path`, `near_part`, `near_group`, `near_material`, `near_surface` and `near_emissive`. All must match the same anchor geometry. A named proximity mask can also restrict its receiving triangles with ordinary selectors. In JSON, nest those selectors in `select` and keep the `near_*` fields alongside `op`. Even with `invert=true`, unselected triangles stay at zero.

Inspect `mask_view="contact"` and check `atlas.proximity.contact` after a full bake. `texels` counts nonzero mask samples before layer opacity and overrides. `byPart` groups them by path for the first 4,096 primitives. `unreportedTexels` counts hits beyond that limit. When both meshes change, pass `{"rebind":true,"source":"game.sculta","high_source":"keeper.sculta"}` to `eval` to refresh both in the active session.

## Export to Godot 4

For a scene with multiple props, bake each reusable model separately. Instance the finished GLBs in the engine so each model keeps its own UV layout and texture budget.

Add `--godot` to `validate`, `eval`, `export` or `bake`. The preset applies to that request. It keeps the portable finish recipe independent of the target engine. In MCP use `godot=true` and see `inspect(topic="godot")`.

```bash
./build/patina/patina bake examples/service-panel.glb --recipe examples/service-panel.json \
  --godot --dds --resolution 1024 --out out/panel-godot
```

**Embedded textures.** Import just `model.glb`. The Godot preset requests linear mip filtering and clamp addressing. Godot generates mips from the embedded PNGs. The default export without `--godot` retains the original bilinear sampler. Review seams and lettering at the intended camera distance.

**Patina's DDS mip chains.** On desktop, use `bake --godot --dds` to include a Godot editor import script. Copy `model.glb`, all its `.dds` files and `patina_import.gd` into one folder per asset in the Godot project. Keep built-in StandardMaterial3D materials. Select the GLB, set **Import → Import Script → Path** to that folder's script and click **Reimport**. Repeat the reimport if the maps change. The script binds base color, linear ORM, optional +Y BC5 normals and scaled emission. It preserves tint and transparency. A missing map or inconsistent map dimensions leaves the original GLB materials in place and reports an import error. Keep the script with its bake because it contains the emission scale.

**Blender lightmaps.** Check the mapping before export with `patina validate prop.glb --godot`. For generated layouts the atlas occupies `TEXCOORD_0`. When present, the original `TEXCOORD_1` stays in Godot UV2 and the old paint UVs move to `TEXCOORD_2`. Choose a different source index with `--lightmap-uv N` (MCP `lightmap_uv`). An explicit index must exist on every primitive. Preserve mode keeps the original numbering and accepts only index 1 for UV2. See `godot.uvLayouts` and `godot.missingLightmapParts` in the report. With no second source set, check or generate UV2 in Godot before baking lights. Patina does not generate a separate lightmap unwrap.

To include an actual headless Godot import in CTest, configure with `-DPATINA_GODOT_EXECUTABLE=/absolute/path/to/godot`. The test imports embedded and DDS materials into a temporary project and verifies the saved scenes, sampler state, channel bindings, emission and DDS mip payloads.

## See the Peregrine rescue finish

The [Rescue recipe](examples/rescue.json) uses five surface masks. A cream stripe wraps around each inlet, warning bands follow the curved engine housings, and one text stencil labels both sides of the nose. The small **07** behind the cockpit uses automatic placement on both sides.

Run these commands in PowerShell from the extracted Windows package. The first command writes the 4096² textures, self-contained model, recipe, artwork, four views and diagnostics. The next two render faster studies at lower texture resolution.

```powershell
.\patina.exe bake examples\peregrine.glb --recipe examples\rescue.json --size 2048 --out rescue
.\patina.exe preview examples\peregrine.glb --recipe examples\rescue.json --resolution 1536 --channel coverage --view iso --out paint.png
.\patina.exe preview examples\peregrine.glb --recipe examples\rescue.json --resolution 2048 --view right --zoom 2.33 --focus '[0.71,0.535]' --compare decals --out markings.png
```

From a source checkout, substitute `.\build\patina\patina.exe` for `.\patina.exe` in the examples. Existing 0.3 recipes still use planar projection and uniform material layers by default.

### Export GPU textures

`bake --dds` adds separate [DX10 DDS](https://learn.microsoft.com/en-us/windows/win32/direct3ddds/dds-header-dxt10) textures to a normal bake. The GLB keeps its embedded PNGs and original material emission. Each DDS contains one square atlas, top-left origin, UV set 0, through the 1×1 level. Use the UVs and tangents of the **baked** GLB.

```powershell
.\patina.exe bake examples\peregrine.glb --recipe examples\rescue.json --dds --mip 0 --view iso --out rescue-dds
.\patina.exe preview examples\peregrine.glb --recipe examples\rescue.json --compare dds --mip 2 --view iso --out check.png
.\patina.exe export examples\peregrine.glb --recipe examples\rescue.json --out ship.base.dds
```

| File | Format | Sample in the shader |
| --- | --- | --- |
| `baseColor.dds` | BC7_UNORM_SRGB | Read sRGB as linear RGB and apply vertex tint. Retain material opacity. |
| `orm.dds` | BC7_UNORM | R occlusion, G roughness, B metallic. |
| `normal.dds` | BC5_UNORM | When relief exists, unpack XY as `2 * rg - 1`. Use glTF +Y and reconstruct Z with `sqrt(max(0, 1 - dot(xy, xy)))`. Normalize the vector. |
| `emissive.dds` | BC7_UNORM_SRGB | When any part emits light, multiply the linear sample by `dds.emissionScale` from the manifest or export report. This already includes material emission and strength. |

Ignore texture alpha. The DDS headers specify opaque data. Use clamp addressing. For individual maps, use the suffixes `.base.dds` (or `.baseColor.dds`), `.orm.dds`, `.normal.dds` and `.emissive.dds`. Each export includes the entire mip chain. MCP accepts `dds=true` on `bake` and the same suffixes in `export.paths` and `eval.out`. See `inspect(topic="dds")`.

`--mip N` renders the decoded compressed blocks at one fixed level, starting at 0. `--compare dds` puts the uncompressed filtered image on the left and the compressed result on the right at that level. It defaults to level 0. These controls only affect rendered material views. They do not change the source recipe, the maps written or the GLB. UV, coverage and issue overlays use the original atlas. A preview with no DDS file request compresses only the selected level.

Each reduction averages color and emission in linear light, averages squared roughness before taking its square root, averages occlusion and metallic directly, and renormalizes tangent normals. Filtering uses the UV island covering the most area in each footprint. Padding is excluded from averages and dilated again before block compression. Fine islands can disappear at coarse levels and bilinear samples can still cross boundaries. Check `dds.levels[].mixedIslandTexels` for competing islands. The report lists the size, file offset and block bytes per level through the last level processed. Each 4×4 block occupies 16 bytes, including the final partial blocks. At 4096², four full chains occupy about 85.3 MiB.

### Add weathering

The [weathering commands](examples/rescue-weathering.txt) layer deposits around the intake lips, hardware, exhaust collars, wing roots and cargo ramp. They leave the original Rescue recipe intact. From the extracted package in PowerShell, run

```powershell
$weather = Get-Content -Raw examples\rescue-weathering.txt
.\patina.exe eval examples\peregrine.glb --recipe examples\rescue.json --code $weather --strict --view iso --out weathered.glb --out weathered.json --out weathered.png
.\patina.exe preview examples\peregrine.glb --recipe weathered.json --view iso --zoom 2.35 --focus '[0.60,0.64]' --out engine.png
```

In MCP, load the Rescue recipe and pass the text as `eval.code` with `preview=true` and `compare=previous`. Use `grime` for the underlying buildup in creases and `dirt` for surface deposits over decals. Dirt changes color, roughness and metallic response. It collects in seams and around rivets, and uses ambient visibility when AO is enabled. Adjust `scale_m` for the size of the flecks and `axis` for the direction of streaks. The default strength is zero.

### Light the canopy with a skybox

After saving `weathered.json` above, try the included aircraft hangar. The first shot shows the open bay reflected along the glass. The second turns the ship's lighting toward the ceiling windows. The last keeps the same reflections as the first against a neutral background.

```powershell
$sky = 'examples\hangar_interior_2k.hdr'
.\patina.exe preview examples\peregrine.glb --recipe weathered.json --skybox $sky --sky-rotation -138 --sky-exposure -0.65 --view low-iso --zoom 2.12 --focus '[0.334,0.507]' --out hangar.png
.\patina.exe preview examples\peregrine.glb --recipe weathered.json --skybox $sky --sky-rotation 148 --sky-exposure -0.45 --view low-iso --zoom 2.12 --focus '[0.334,0.507]' --out skylights.png
.\patina.exe preview examples\peregrine.glb --recipe weathered.json --skybox $sky --sky-rotation -138 --sky-exposure -0.65 --view low-iso --backdrop studio --out profile.png
```

For an active MCP session, pass these arguments to `preview`, or include them in an `eval`, `export` or `bake` that renders a shaded PNG. Paths are relative to the MCP root. Both sides of a comparison share the same skybox.

```json
{"skybox":"examples/hangar_interior_2k.hdr","sky_rotation":-138,"sky_exposure":-0.65,"view":"iso","zoom":2.87,"focus":[0.266,0.593]}
```

- Use a 2:1 equirectangular Radiance RGBE `.hdr` panorama (standard `-Y +X` orientation, up to 4096 × 2048 and 64 MiB). The middle of the panorama faces +Z, and +Y is up. Rotate about +Y by −360 to 360 degrees and adjust exposure by −16 to 16 stops. Both default to zero.
- The same panorama drives diffuse light, the main shadow direction and reflections. Normal maps bend the reflected rays. Rough paint blurs highlights more than polished glass. The model stays orthographic, and the camera frames a softly focused section of the panorama behind it. Use `--backdrop studio` to hide the panorama while keeping its lighting.
- Omit the skybox to restore the original studio lighting. Lighting is per shot and leaves the cached textures, recipe and GLB unchanged. The preview treats glass as opaque. It does not simulate transmission or reflections of other parts of the model.

The included [Hangar Interior](https://polyhaven.com/a/hangar_interior) panorama is a [2K HDR file](https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/2k/hangar_interior_2k.hdr) from Poly Haven, photographed by Dimitrios Savva and processed by Jarod Guest, released under [CC0](https://creativecommons.org/publicdomain/zero/1.0/).

## Smart UV mapping

[Compare Meshy UV Unwrap and Patina Smart UV](https://rfdickerson.github.io/patina/#uv) on three Field Notes models. Both layouts use the geometry returned by Meshy. Vera and Lido use lighter copies to fit the 40,000-face upload limit. Stretch measures the percentage of 3D surface above a 1.25× ratio. Atlas usage excludes padding and counts overlapping areas once.

| Study | Matched triangles | Stretch, Meshy / Patina | Atlas used, Meshy / Patina | Layouts and measurements |
| --- | ---: | ---: | ---: | --- |
| [Vera 66](https://rfdickerson.github.io/patina/#uv-vera) | 38,002 | 22.32% / 4.24% | 62.39% / 76.55% | [Camera ZIP](docs/demos/uv-study/vera/vera-uv.zip) |
| [Linea](https://rfdickerson.github.io/patina/#uv-linea) | 31,678 | 20.46% / 3.69% | 66.05% / 82.45% | [Typewriter ZIP](docs/demos/uv-study/linea-uv.zip) |
| [Lido 125](https://rfdickerson.github.io/patina/#uv-lido) | 38,686 | 5.07% / 16.38% | 45.01% / 55.34% | [Scooter ZIP](docs/demos/uv-study/lido/lido-uv.zip) |

Meshy has lower stretch on Lido. Its Lido export contains 30 overlapping UV triangle pairs, so strict validation stops. The site labels both Lido sampling counts as diagnostics. See [how to replay the tests](examples/field-notes/uv-study.md).

New bakes use `uv_mode=smart` by default, including recipes that omit the setting. Patina unfolds smooth connected strips along shared edges. It opens regular rings into ribbons when the fit stays within the distortion limit. Branching or folded patches use checked planar projections. The packer tests three orientations for the set of islands, protects narrow triangles and probes small adjustments inside the reserved rectangles to improve sampling. Decal filtering follows each face's actual UV scale.

From the extracted package, inspect the checker and run an exact coverage check with the same settings.

```powershell
.\patina.exe preview examples\peregrine.glb --resolution 4096 --channel uv --out seams.png
.\patina.exe eval examples\peregrine.glb --resolution 4096 --strict --dry-run
.\patina.exe inspect --topic uv
```

| CLI | Recipe or MCP field | Behavior |
| --- | --- | --- |
| `--uv-mode` | `uv_mode` | `smart` fits the geometry, `legacy` reproduces the 0.4 projection, and `preserve` bakes onto the original `TEXCOORD_0`. |
| `--uv-padding` | `uv_padding` | Reserve 1–32 pixels around every generated island and extend paint into the gutter. Defaults to 1 below 1024² and 2 otherwise. With preserved UVs this only fills unused pixels. |
| `--texels-per-meter` | `texels_per_meter` | Zero fits automatically. A positive target sets the nominal packing density and disables local resizing and grid adjustments. Integer pixel rounding and projection affect actual density. A target that cannot fit raises an error. |

These fields also work in `settings` commands. For example, `settings resolution=2048 uv_mode=smart uv_padding=4 texels_per_meter=0` requests automatic fitting with wider gutters. Use `settings uv_padding=null` to restore the resolution-based default. Layout changes rebuild the UVs and tangents. Paint-only edits reuse the layout.

Preservation requires nonoverlapping, nondegenerate coordinates within [0,1] on every primitive, including instances. Mirrored winding is allowed. Provide enough space between islands for bilinear filtering. Patina checks for triangle overlap and leaves spacing as authored. A positive density target is incompatible with preservation.

The UV checker shows a 128 × 128 grid across the atlas, orange lines at cuts and open boundaries, and red faces without a dedicated texel. Check `atlas.charts`, `coverage` (fraction of the atlas covered by triangle interiors), `seamEdges` and `seamLength_m` (cuts between paired faces). `boostedCharts` counts islands given extra density and `alignedCharts` counts islands adjusted to cover more faces. Use `strict=true` or render a preview to measure `trianglesWithoutOwnTexel`. Lower resolutions can still miss tiny features.

## Finish the example panel

Run these commands in PowerShell from the extracted package. The examples include GLBs, so this first pass needs only `patina.exe` and the x64 Visual C++ runtime. Use fresh output paths on each run.

```powershell
.\patina.exe inspect --topic code
.\patina.exe inspect examples\service-panel.glb --part skin --lint --limit 8
.\patina.exe eval examples\service-panel.glb --code "settings resolution=512; paint enamel part=skin color=#E9D7B2 wear=.5; decal id part=skin kind=text text=07 color=#194255 size_m=[.65,.4] height_m=.003" --strict --out panel.glb --out panel.png --view top
```

Open `panel.png` to check the number and the edges. The model in `panel.glb` carries its textures and tangents. Each CLI process starts fresh. To replay a full design or compare just its raised details, run the following commands.

```powershell
.\patina.exe bake examples\service-panel.glb --recipe examples\service-panel.json --view top --out panel-files
.\patina.exe preview examples\service-panel.glb --recipe examples\service-panel.json --view top --channel relief --out relief.png
.\patina.exe bake examples\peregrine.glb --recipe examples\airmail.json --out courier
```

Compare `panel-files\preview.png` with `relief.png`. The ship's contact sheet is `courier\preview.png`.

## From Sculta to Patina

- **Source file.** Substitute `examples\peregrine.sculta` for the ship's GLB. Patina runs the installed Sculta CLI with `--json --no-fs --strict --scene`, imports a temporary GLB and reports source warnings. Set `SCULTA_EXE` to the absolute path to your executable to override discovery in the per-user Sculta bin and PATH. Sculta 0.7.0 was tested.
- **Live Sculta session.** Export the whole scene to a GLB under the shared workspace root, then load it in Patina. This also works for scripts with disk imports that `--no-fs` would block. Each server has its own scene and history.
- **Stable selection.** Name the Sculta parts, assign `group("Peregrine/Freight lock")` and keep the material labels. For example, `part=ramp_doors` addresses the doors and `group="Freight lock"` addresses the assembly. Selections survive changes in mesh order. Use `inspect` before reapplying a recipe to revised geometry.
- **Coordinates.** Patina uses the imported glTF world frame in metres. For the Peregrine, Sculta's +Z up becomes +Y and +Y forward becomes -Z. The top of the ship faces `axis=y`. Sculta analytic surface kinds allow selectors such as `surface=plane`.

## Bake high-poly normals onto a low-poly model

Pass the low mesh as `source` and an aligned detail mesh as `high_source`. Each can be a Sculta script or an untextured GLB. Patina unwraps the low mesh, samples the high mesh in world space and writes glTF +Y tangent-space normals. The exported GLB keeps the low geometry, materials and silhouette. Layers and decals target the low mesh. Their relief combines with the transferred normals before padding and DDS compression.

```bash
patina bake low.glb --high-source high.sculta --cage-m 0.02 --resolution 2048 --out baked
```

The equivalent MCP `bake` arguments are

```json
{"source":"low.glb","high_source":"high.sculta","cage_m":0.02,"resolution":2048,"out":"baked"}
```

- For each covered texel, a ray starts `cage_m` metres outside the low surface and ends that far inside it. The first hit with a compatible shading normal wins. Start with the default 0.02 m and adjust for the scale of the detail.
- Use `--match-parts` or `match_parts=true` for assemblies with identical full part paths. Leave it off to project separate high-poly details onto a simpler hull.
- Use `validate` with `--match-parts` to preflight `atlas.projection.unmatchedParts`. A full bake or `eval --strict --dry-run` reports hits, misses, changes, `crossPartTexels` and `missFraction` overall and under `atlas.projection.byPart` by low mesh path. A null fraction means the part had no ray samples. Cross-part hits can be intentional when projecting separate details. Misses retain the low surface and procedural relief. A full bake fails if every ray misses.
- To enforce a budget, add e.g. `--max-projection-miss 0.02` (MCP `max_projection_miss`). This runs the full texel check and rejects any part over 2% missed rays before publishing files. With part matching, an absent donor also fails. Use 0 to require every ray to hit, or 1 to clear the limit. Without a limit, partial misses produce warnings. In MCP this limit follows the high source through edits and undo.
- MCP retains the loaded detail mesh across edits, undo and rebind. Pass `high_source` again to refresh it. Opening a fresh `source` clears the pairing. The bake manifest records the pairing. Supply it again when replaying a finish recipe in a new session.

### Export geometric displacement

With a high source, `bake` also writes `displacement.png` on the game mesh’s UV0. Each texel stores the distance from the low surface to the same hit used for normal transfer, along the interpolated low normal. Outward is positive. The normal map also includes the recipe’s grain, panel relief and height stamps. Those finish details leave the geometry offsets unchanged.

```bash
patina export low.glb --high-source high.sculta --cage-m 0.02 --out asset.displacement.png
patina preview low.glb --high-source high.sculta --channel displacement --out offsets.png
patina preview low.glb --channel wireframe --out topology.png
```

Use the linear grayscale16 PNG in a displacement shader. Decode the unsigned sample with `metres = (code - 32768) * cage_m / 32767`. For a normalized texture sample, use `code = sample * 65535`. A miss or unused pixel starts at neutral gray. Padding extends neighboring samples into the gutters. The manifest’s `atlas.displacement` records the zero code, metres per code and measured minimum and maximum. The preview displays an 8-bit view on the mesh. The raw 16-bit texture is separate from the GLB and DDS set.

The [Harbor Keeper recipe](examples/harbor-keeper/README.md) shows a complete matched bake. The [Rook example](examples/rook-12/README.md) shows how to inspect missed rays.

## Bake mesh maps

Use `--mesh-maps` to include six linear RGB8 PNGs in a bake directory. For a single atlas, use the channel name as a filename suffix. For a view of the map on the model, use the same name as a preview channel.

```bash
patina bake examples/service-panel.glb --mesh-maps --resolution 1024 --out panel-maps
patina export examples/service-panel.glb --out panel.curvature.png
patina preview examples/service-panel.glb --channel curvature --out panel-edges.png
```

Through MCP, call `bake` with `mesh_maps=true`, `export` with paths such as `panel.ao.png`, or `preview` with `channel="ao"`. A compact server can use `eval` with `out=["panel.ao.png","panel-view.png"]` and `channel="ao"`. The package setting persists in the recipe. Single-map previews and suffixes work without enabling the package setting.

| Channel | What the PNG stores |
| --- | --- |
| `curvature` | Signed crease strength mapped from −1…1 to black…white. Flat is 128. Convex and open edges are bright. |
| `cavity` | Inward crease strength. White marks strong concavity. Both edge maps use the layer’s `width_m` falloff. |
| `world_normal` | Interpolated world XYZ normal encoded as RGB with each component remapped from −1…1 to 0…1. |
| `position` | World XYZ scaled independently to the entire model’s bounds. A flat axis is 128. |
| `ao` | Ray-traced visibility before weathering. White is open. With material AO disabled the standalone map uses a 0.1 m radius. |
| `material_id` | Unique RGB code for each source material index. Sample with nearest filtering. Black is reserved for unused space. |

The maps share the baked GLB’s UVs and padding. They describe the receiving mesh before paint, decals and normal transfer. A high source supplies the separate tangent-space normal map. For grime in gaps between separate parts, use inverted AO. Cavity measures creases within connected geometry. The existing `occlusion` preview shows the finished ORM red channel.

Read `atlas.meshMaps` in the report or manifest for channel names, position bounds in metres, AO settings and the material index/name/RGB legend. The PNGs are sidecars and do not change the GLB or DDS payloads. At 4096², six RGB images require 288 MiB of extra pixel storage.

## Connect an MCP client

### Codex and Claude Code

Start in the checkout after building, or inside the extracted ZIP. With Python 3.11+, run the local check and **one** install command for the client you use. On Windows use `py -3` in place of `python3`.

```bash
python3 register_mcp.py --check
python3 register_mcp.py --install --client codex
```

For Claude Code, use this install command instead.

```bash
python3 register_mcp.py --install --client claude
```

The helper defaults to the directory containing the script. Add `--root "/path/to/project"` to work on your own models or when using the [runtime-only ZIP](RUNTIME.md). The root is fixed even if you launch the client elsewhere. Use paths relative to that root for inputs and outputs. Restart the client session after installing or upgrading. Check `/mcp` and try the [first agent brief](AGENT_GUIDE.md#give-your-agent-a-brief).

- `--check` starts Patina over stdio without reading or writing client settings. With the bundled examples it also selects a part, paints a raised decal and verifies the inline PNG and normal map. For other roots it checks discovery without opening project assets.
- `--install --client codex` adds a user entry to `$CODEX_HOME/config.toml` (default `~/.codex/config.toml`). A new entry gives tools 600 seconds for multi-target bakes. Existing entries are preserved. Check the path with `codex mcp get patina`.
- `--install --client claude` uses the installed Claude Code CLI with local scope in the selected project. In that directory, run `claude mcp get patina` to check the connection.
- Replace `--install` with `--print` to inspect or copy the TOML or JSON. Use `--server /absolute/path/to/patina` for a custom build directory. A standard checkout build also generates `build/patina/patina-mcp.toml` and `build/patina/patina-mcp.json`. These contain local paths and stay out of the ZIPs.

Without Python, launch the absolute path to `patina` (`patina.exe` on Windows) with arguments `["mcp","--root","/absolute/path/to/project"]`. Patina reads one JSON-RPC message per line. See the [native client commands and troubleshooting](AGENT_GUIDE.md#connect).

### Choose an agent interface

The default server offers nine tools. Start it with `mcp --compact --root DIRECTORY` for six tools and smaller replies. This profile keeps `eval`, `inspect`, `export`, `tx`, `imagegen` and `build`. Use `eval(preview=true)` to render, `eval(dry_run=true,strict=true)` to validate and `export(paths=[...])` to save several products. Compact edits return counts, changed matches, texel density and warnings. Use `inspect(lint=true)` for full diagnostics or `inspect()` for the recipe. The default profile adds standalone `preview`, `validate` and `bake` tools and includes full match reports. Both use the same recipe and baker.

Clients can discover four optional MCP prompts. Start with `game-asset` for a game art brief. Use `finish-sculta` for a complete finish, `imagegen-decal` to fit artwork or relief and `surface-review` to evaluate an existing design. Each accepts optional `part` and `brief` strings. Prompts give the host a workflow and leave execution to the agent.

Read the JSON resources `patina://spec` for examples, `patina://spec/code` for commands, `patina://spec/schema` for the recipe schema and `patina://session/recipe` for the current source and recipe. Each help topic other than quickstart has its own `patina://spec/<topic>` URI. Clients without resource support can request the same information through `inspect`.

### Run a complete MCP session from PowerShell

Run this block once in a fresh extracted package. It uses the supplied service panel, checks the target, paints it, requests an inline PNG and writes three files under `results`. It needs no client registration. Each line of input is one JSON-RPC message.

```powershell
@'
{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"panel-demo","version":"1"}}}
{"jsonrpc":"2.0","method":"notifications/initialized"}
{"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"inspect","arguments":{"source":"examples/service-panel.glb","part":"skin"}}}
{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"eval","arguments":{"code":"settings resolution=512\npaint enamel part=skin color=#E9D7B2 wear=.5\ndecal id part=skin kind=text text=07 color=#194255 size_m=[.65,.4] height_m=.003","strict":true,"preview":true,"view":"top","size":512}}}
{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"export","arguments":{"paths":["results/panel.glb","results/panel.json","results/panel.png"],"view":"top","inline":false}}}
'@ | .\patina.exe mcp --root $PWD.Path | ForEach-Object {
    $reply = $_ | ConvertFrom-Json
    if ($reply.error) { throw $reply.error.message }
    if ($reply.result.isError) { throw $reply.result.content[0].text }
    if ($reply.result.content) { $reply.result.content[0].text }
}
```

The loop prints only the text report. An image-capable client can show the `image/png` block in `result.content`. Set `"preview":true` on `eval` to request an image without a rendered PNG destination. Set `"inline":false` to skip embedding image data in a reply. It does not suppress requested files.

### Discover parts and commands

Call `inspect` with `{"topic":"quickstart"}` even before loading a model. The available topics are `quickstart`, `code`, `selectors`, `materials`, `masks`, `decals`, `review`, `uv`, `normals`, `imagegen`, `dds`, `godot`, `export`, `pipeline`, `tx`, `limits` and `schema`. The last returns the full recipe schema. Use `patina schema` on the CLI.

**By default, supplying `source` starts a fresh recipe.** Omit it on later calls. The examples below use the extracted package or source checkout as the server root.

| MCP tool | Arguments | Purpose |
| --- | --- | --- |
| `inspect` | `{"source":"examples/peregrine.glb"}` | Load the ship and discover groups, materials and surfaces |
| `inspect` | `{"part":"ramp_*","limit":4}` | Return a page of matching parts under `features` |
| `inspect` | `{"features":true,"select":{"group":"Freight lock","emissive":false},"offset":0,"limit":8}` | Query the assembly with several filters |
| `inspect` | `{"details":true,"select":{"part":"ramp_doors"}}` | Read the Sculta metadata and original material values |
| `inspect` | `{}` | Read the active recipe and model summary |
| `eval` | `{"recipe_file":"examples/peregrine.json","resolution":512}` | Load a saved recipe for quick iteration |
| `eval` | `{"code":"paint doors part=ramp_doors color=#216C70 wear=.8","preview":true,"view":"rear-iso","size":512}` | Change only the doors and render the scene |
| `preview` | `{"select":{"group":"Freight lock"},"view":"rear-iso","size":512}` | Inspect one assembly with the full scene's baked occlusion |
| `validate` | `{"resolution":2048}` | Check selection, topology and atlas at the new working resolution |
| `inspect` | `{"lint":true}` | Run a full bake in memory and read warnings |

`part` is shorthand for a part-name selector. When inspecting, it also requests features. Each `features.items` entry gives selected triangle count, world `bounds_m` and `size_m` in XYZ order, surface kinds, and suggested decal axes ranked by projected area. Occluders can still hide the surface. Roughness and metallic reflect the resolved layers before procedural effects and decals. Mixed values appear as `[minimum,maximum]`. Pass `features.nextOffset` as `offset` until it is null. `features.total` counts matching parts. Set `limit` from 1 to 64.

### Keep a finish across Sculta revisions

After Sculta changes the geometry, call `eval` with `{"rebind":true,"preview":true}` to reload the same file. Supply `source` as well to switch to another revision. Patina keeps the working recipe and the PNGs it already decoded, resolves the selectors again and runs a full bake. A missing part or an empty decal cancels the change. You can fix a renamed part in that same request, for example with `{"rebind":true,"source":"revised.glb","code":"set crest part=case","preview":true}`. Use `dry_run` to test the fit or `tx` undo to return to the prior geometry and finish.

## Edit by name

Pass commands in `eval.code`, separated by newlines or semicolons. Strings may be bare or JSON double-quoted. Use double quotes for names with spaces and numeric arrays for coordinates. This batch assumes the service panel is loaded.

```text
settings seed=37 resolution=1024
paint enamel part=skin color=#E9D7B2 roughness=.46
paint corners group=Hardware metallic=.75 grime=.2
decal id part=skin kind=text text="BAY 07" center=[.5,.5] size_m=[.96,.2] color=#194255
set enamel wear=.55 width_m=.012
set id angle=-8 height_m=.003
move corners 0
```

- `settings` changes top-level recipe fields. `paint` and `decal` create a named entry or replace its entire definition. Names must be unique across masks, layers and decals.
- `set enamel roughness=.35` keeps other fields. `set enamel wear=null` drops the wear override. Use `set @layer:0 grain=.1` or `set @decal:0 angle=15` for an unnamed entry in an existing recipe.
- `move corners 0` moves that entry to the front of its own stack. Indices start at zero. `remove corners` drops one entry. `clear` clears the recipe.
- Use `all=true` to deliberately target everything. Material commands require a selector and a finish property. A top-level `part` or `select` passed to `eval` filters the rendered view. Put selectors in the commands themselves to control painting.

Passing `recipe` or `recipe_file` replaces the active recipe by default. Set `"append":true` to merge settings and add layers and decals in order. If you also supply `code`, the commands run after loading the recipe. On the Peregrine these `eval` arguments add a named layer.

```json
{"append":true,"recipe":{"layers":[{"name":"cargo","select":{"part":"ramp_doors"},"wear":0.8}]}}
```

### Test, recover and save

`eval` checks selectors and the atlas automatically. Use `{"code":"set enamel wear=.9","strict":true,"dry_run":true}` to test a complete bake without changing the service panel's active state. A dry run forbids `out`. Strict baking catches a decal covering zero texels. Lint warnings remain advisory. Check that narrow grooves or small labels survive at the final atlas resolution.

When an MCP tool returns `isError`, read the message and pass its `help` object to `inspect`. A failed edit leaves the previous recipe active. For a syntax error check the reported line and column. If a selector misses, try the suggested spelling or use `inspect` to check case, spaces and material prefixes. For an invisible decal, isolate one part, try one of its recommended axes and check its projected size. If an output exists, choose a fresh destination.

Use `tx` with `{"action":"checkpoint","tag":"clean"}` before a larger revision and `{"action":"rollback","tag":"clean"}` to restore it. `undo` and `redo` move through edits. `list` shows checkpoints, `drop` removes a tag, and `reset` clears the session. Omit `tag` on both calls for the default checkpoint. Snapshots preserve the source, recipe and input artwork in memory. They leave exported files alone. Save the recipe to resume after the server exits.

### Choose outputs

- `export` accepts `{"path":"results/ship.glb"}`, the previous `{"out":"results/ship.glb"}` form or a `paths` array. The model always contains the full scene. To edit and export in one call, use `eval` with `"out":["results/ship.glb","results/ship.png"]`. On the CLI repeat `--out` for `eval`.
- Request `.json` for a portable recipe with artwork alongside it. Use `.base.png`, `.orm.png` and, with relief enabled, `.normal.png` for raw texture atlases. Any other `.png` renders the requested view and channel. `part` and `select` isolate the rendered view only.
- `bake` with `{"out":"results/courier"}` creates a complete package including the manifest and a four-view preview. Choose a new or empty directory. Replay recipes against the original untextured model.
- `build` with `{"pipeline_file":"examples/relay.pipeline.json","out":"results/relay"}` builds every target from disk and leaves the active finish and history intact.

Groups of up to twelve paths are staged together. Patina publishes each file without overwriting existing files and rolls back its own files on handled failures. A process crash can leave an incomplete group. For automated ingestion check for `manifest.json` after a single bake or `build.json` after a pipeline.

## Generate artwork with an agent

An agent with the built-in ImageGen tool handles generation. Patina runs locally, measures the target and prepares the prompt, inspects returned PNGs and applies them. It has no API key, network client or dependency on a particular generation service. The example recipes work offline.

1. Load `examples/service-panel.glb` with `inspect`. Call `imagegen` with `{"part":"skin","axis":"y","subject":"an original navy peregrine and a single orange star"}`. Use `select` for more filters and `"mode":"height"` for a grayscale relief stamp.
2. Pass the returned `imagegen` object to the host's built-in image generator. Preserve alpha for decals and keep height data opaque. Save the resulting PNG in the workspace. In the Windows demo the existing `examples/falcon.png` and `examples/hatch.png` can stand in for this step. Their exact prompts are in the matching `*-prompt.txt` files.
3. Call `imagegen` again with the same arguments plus `"image":"examples/falcon.png"`. It reports dimensions and alpha coverage and refits the stamp to the artwork aspect ratio. A low-resolution depth pass considers other parts when finding space. The estimate applies only to the selected axis. Hidden areas and gaps between mirrored parts reduce `visibleFraction`.
4. Pass `evalArguments` from that response to `eval`. Use `preview` with `{"view":"top","channel":"shaded"}` and again with `"channel":"relief"`. Check the full assembly from a second angle before baking. Roll back or undo before retrying a placement.
5. Call `bake` with `{"out":"results/new-panel","view":"top"}`. The package includes the input art once per distinct path and rewrites the recipe to local `art-N.png` files. Replay by supplying that JSON and the original model. The exported GLB needs no external files.

The CLI also prints a placement plan. For example, from the extracted package in PowerShell 7, run

```powershell
.\patina.exe imagegen examples\peregrine.glb --part mid_cowl --axis y --image examples\falcon.png
```

## JSON recipe reference

The following example targets the Peregrine. Keep source material names intact, including their numeric prefixes.

```json
{
  "seed": 37,
  "resolution": 1024,
  "ao_radius_m": 0.18,
  "ao_samples": 8,
  "layers": [
    {"select": {"material": "06 Ceramic"}, "color": "#EDE4CE", "grain": 0.25},
    {"select": {"group": "Freight lock", "emissive": false}, "wear": 0.72, "grime": 0.45},
    {"select": {"part": "latches", "surface": "plane"}, "roughness": 0.22},
    {"select": {"group": "Exhaust", "emissive": false}, "heat": 0.8, "axis": "z"}
  ]
}
```

The starting values come from the Sculta material. Later layers override only the fields they specify. Each selector combines its fields with AND. Strings support case-sensitive `*` and `?` globs. An explicit `{}` selects everything. Patina rejects a layer that selects zero triangles. `patina schema` prints the machine-readable recipe schema.

| Selector | Matches |
| --- | --- |
| `part`, `path` | Leaf node name or full slash-separated path |
| `group` | Any ancestor's name or full path |
| `material` | Original material name, including a numeric prefix if present |
| `surface` | Sculta analytic surface kind, e.g. `plane`, `cyl`, `cone`, `torus`, or `other` for unclassified triangles |
| `emissive` | Boolean derived from the source emissive factor and strength |

| Finish field | Meaning |
| --- | --- |
| `preset` | Apply a [smart material](#smart-materials) before this layer's explicit fields |
| `seed` | Unsigned integer from 0 to 4294967295 on an unmasked layer. Overrides the recipe seed for paint, deposits and bump on selected triangles. Named mask noise still uses the recipe and mask seeds. |
| `color`, `substrate` | sRGB `#RRGGBB` paint and exposed surface |
| `substrate_metallic`, `substrate_roughness` | Response of worn and scratched areas, from 0 to 1. Defaults without a preset are 0.93 and 0.40. Set substrate metallic to 0 for rubber or plastic. |
| `chips`, `oxide`, `grease`, `mud`, `rust`, `verdigris`, `salt` | Maskable weathering strengths from 0 to 1. Each defaults to zero without a preset. |
| `brushing`, `wood`, `weave`, `leather` | Maskable surface pattern strengths from 0 to 1. Each defaults to zero without a preset. See [Smart materials](#smart-materials). |
| `metallic`, `roughness` | Linear PBR factors from 0 to 1 |
| `grain`, `wear`, `grime`, `dirt`, `scratches`, `heat` | Strengths from 0 to 1. Wear follows convex edges. Grime collects in concavities. Dirt settles over markings. Heat progresses along the selected axis. |
| `width_m`, `scale_m` | Wear band width and pattern scale in metres, default 0.015 and 0.2 |
| `axis` | Signed glTF direction for brushing, wood grain, weave, scratches, streaks and heat. Choose `x`, `y`, `z`, `-x`, `-y` or `-z`. Default `z` points aft on the Peregrine. |

Set `relief_ao_m` at the recipe root to approximate ambient occlusion from decal heights. The service panel uses a 0.055 m radius for the vent. Patina samples eight directions on the UV chart and multiplies visibility into the red channel of the packed ORM map. This combines with mesh AO from `ao_radius_m`. The default of zero disables relief occlusion.

Resolution ranges from 256 to 4096. Preview sizes range from 64 to 2048. The available views are `iso`, `low-iso`, `rear-iso`, `front`, `back`, `left`, `right`, `top` and `quad`. The CLI accepts `--select` followed by a JSON selector on `inspect` and `preview`. The latter isolates parts after baking the entire scene. Set `ao_radius_m` above zero to enable ray-traced ambient occlusion. `ao_samples` accepts 1 to 64. The CPU is the default. See [optional GPU acceleration](#experimental-opencl-ambient-occlusion) for large bakes. For quick changes start at 512 with AO off.

## Compose named masks

Add `mask` commands in dependency order. The equivalent JSON is a top-level `masks` array. Each object has a unique `name`, an `op` and its options. [Northline’s recipe](examples/relay.json) shows the complete format. The original layer-level `mask` syntax still works.

```text
mask painted op=select material=Shell
mask rim op=curvature mask_range=[.07,.64]
mask flakes op=noise scale_m=.092 seed=8 threshold=.48 falloff=.18
mask chips op=multiply a=rim b=flakes
mask exposed op=multiply a=chips b=painted
paint steel all=true use_mask=exposed color=#6A7878 roughness=.39 metallic=.86
```

| Operation | Inputs |
| --- | --- |
| [Surface masks](#paint-through-a-surface-mask) | Use the same input names and options, including `mask_axis`, `material_index` and `near_part`. AO needs positive `ao_radius_m`. |
| `select` | Part, path, group, material, emissive or surface selectors. JSON uses a nested `select` object. |
| `noise` | World-space value noise. `scale_m` defaults to 0.1 m. Node `seed` adds to the recipe seed. |
| `copy` | An earlier mask named by `a`. |
| `multiply`, `add`, `subtract`, `min`, `max` | Two earlier masks named by `a` and `b`. Subtraction computes a minus b. |
| `mix` | Blend from `a` to `b` using `weight` from 0 to 1, default 0.5. |

Each node maps its raw value through an optional smooth `mask_range` or a hard `threshold`. Positive `falloff` smooths the threshold over that distance on either side. Proximity uses a distance range. Without a remap, values clamp to [0,1]. Apply `invert=true` last. Use a range to preserve negative curvature or signed normals. A layer using `use_mask` can further narrow its selector and adjust opacity.

The graph supports up to 64 nodes. Missing or forward references fail validation. Use `set`, `move` and `remove` by name. Inspect any step with MCP `mask_view` or the CLI. The atlas suffix is `.mask.png`. The server caches intermediate images up to 64 MiB and rebakes on demand for larger graphs.

```bash
patina preview examples/relay.glb --recipe examples/relay.json --mask-view exposed --out edge-view.png
patina export examples/relay.glb --recipe examples/relay.json --mask-view soot --out station.mask.png
```

| Exposed edges | Dirt near the ground and in recesses |
| --- | --- |
| ![Edges](docs/relay-exposed.png) | ![Soot](docs/relay-soot.png) |

## Paint through a surface mask

The selector chooses triangles. A mask blends individual texels on those triangles. Use the same flat keys in layer JSON or `eval.code`. For example, on the service panel the following batch darkens paint around the mounting bolts.

```text
settings resolution=512 ao_radius_m=.18
paint coat part=skin color=#EEE1C3 width_m=.04
paint hardware part=skin mask=proximity near_part=bolts mask_range=[.24,.04] color=#904424 opacity=.6
paint scuff part=skin mask=curvature mask_range=[.05,.8] wear=.92
```

`mask_range=[zero,full]` defines a smooth transition between two distinct values. Reverse the endpoints to invert it. The default is [0,1] except for proximity. `opacity` scales the result from 0 to 1. The optional `mask_axis` uses a signed glTF direction and defaults to y.

| Mask | Input |
| --- | --- |
| `position` | Position normalized per axis to the model bounds, dotted with `mask_axis` |
| `world_normal` | Alias of `facing`. Uses signed components before PNG encoding |
| `cavity` | Inward crease strength from 0 to 1 |
| `ao` | Alias of `exposure`. Set a positive `ao_radius_m` for this mask |
| `material_id` | 1 for the source `material_index` you specify and 0 elsewhere |
| `height` | World position along `mask_axis` in metres from the origin |
| `facing` | Interpolated surface normal dotted with `mask_axis`, from −1 to 1 |
| `curvature` | Signed crease strength near the edges used by wear and grime. Positive is convex. Negative is concave. Set the falloff with `width_m` on an unmasked layer |
| `proximity` | Shortest distance to triangles matching the [anchor selectors](#make-grease-follow-a-joint). Defaults to [0.2,0] metres. A surface can match itself |
| `exposure` | Ambient visibility from 0 to 1 before material shading. Requires positive `ao_radius_m` and shares the AO samples |

Masks blend `color`, `substrate`, `roughness`, `metallic`, `substrate_roughness`, `substrate_metallic`, `wear`, `grime`, `dirt`, `scratches`, `grain` and every [smart material effect](#smart-materials) in layer order before procedural shading. Color blends in linear light. Set pattern dimensions, relief and direction on ordinary layers. A later uniform layer replaces the fields it supplies. Part summaries show the uniform values before masks.

A strict bake reports nonzero mask samples by zero-based layer index in `atlas.maskTexels`. An empty mask raises a warning, including when later uniform edits replaced all its fields. The baker allows eight million masked triangle references and two million proximity target triangles across distinct anchor selections.

## Decals and relief

`examples/service-panel.json` combines transparent color artwork, painted type, hazard stripes, a grayscale vent stamp, and procedural relief. A minimal recipe for the same panel follows.

```json
{
  "resolution": 1024,
  "layers": [
    {"select": {"part": "skin"}, "panel_m": 1.05, "panel_offset_m": [0.525, 0, 0.54],
     "seam_m": 0.012, "recess_m": 0.003, "rivet_m": 0.024, "rivet_height_m": 0.004,
     "bump_m": 0.0005}
  ],
  "decals": [
    {"select": {"part": "skin"}, "kind": "image", "image": "falcon.png",
     "center": [0.21, 0.5], "size_m": [0.86, 0.86], "height_m": 0.002},
    {"select": {"part": "skin"}, "kind": "text", "text": "07",
     "center": [0.5, 0.5], "size_m": [0.7, 0.45], "color": "#12344E"},
    {"select": {"part": "skin"}, "kind": "height", "image": "hatch.png",
     "center": [0.79, 0.5], "size_m": [0.84, 0.84], "height_m": 0.027}
  ]
}
```

Material layers resolve first. Up to 32 decal entries then paint in array order, each with an optional reflected copy. The selector can identify a single Sculta face kind, part or assembly. Decals use the imported glTF frame, with +Y up and -Z forward for the Peregrine.

### Fit, reflect or wrap a decal

```text
decal fleet part=turtleback kind=text text=07 axis=x mirror=x auto_place=true
decal band part=engine_band kind=hazard projection=cylinder axis=z origin_m=[2.65,.02,0] radius_m=1.02 mirror=x count=16 size=[1,.72] color=#FFF3D3
```

- `auto_place=true` fits a planar mark into the largest visible rectangle of its aspect ratio on the chosen axis. Omit center and both sizes. The fit accounts for rotation, artwork proportions, other parts, depth and facing. A 320-cell depth pass estimates visibility and limits through-painting. Check narrow gaps in a preview. The report gives `center`, `size_m` and `visibleFraction`. The fit is recalculated when geometry changes.
- `mirror=x`, `y` or `z` reflects the projection across that coordinate's zero plane. The selection must include both sides. Text keeps readable glyphs. Artwork and stencils reflect geometrically. Automatic placement tests both sides together. Manual copies can overlap and paint twice. A strict bake requires pixels on **each** copy. `atlas.decalTexels` includes both, and `atlas.mirrorTexels` gives the reflected count by entry index.
- `projection=cylinder` uses `axis` as the cylinder's length direction. U measures arc length around the cylinder and V increases along the axis. Viewed from the signed axis, U=0.5 is twelve o'clock and increases clockwise. For Y axes the screen right vector is +X. The seam is at six o'clock. Marks can cross it. A fractional width of 1 covers the circumference. V=0 starts at the lowest selected coordinate along the axis.
- A cylinder defaults to the selection's projected bounding-box center and maximum radius. For paired engines specify both `origin_m` (a point on the first axis) and `radius_m`. `depth_m` limits radial deviation from that radius, defaulting to one quarter of it. `min_facing` tests the outward radial direction. Cylinders support tapered housings within this tolerance. Use planar projection for end caps.

| Field | Effect |
| --- | --- |
| `kind` | `image` uses the PNG's RGB and alpha. `height` converts grayscale to signed relief without changing the paint. Procedural kinds include `text`, `stripe`, `hazard`, `chevron`, `ring`, `arrow` and `target`. |
| `image` | PNG path relative to the JSON file or, for an inline MCP recipe, relative to the server root. Limit per PNG is 32 MiB and 16 megapixels. Fully transparent files are rejected. |
| `axis`, `min_facing`, `depth_m` | Project from one of `x`, `-x`, `y`, `-y`, `z`, `-z`. Default `y` is top. The minimum normal dot product is 0.25. Limit depth from the front of the selected bounds to exclude more distant surfaces. |
| `center`, `angle` | [u,v] fraction of the selection's projected bounds. Origin is upper left. Defaults to [0.5,0.5]. Angle is clockwise in degrees. |
| `size_m`, `size` | Use [width,height] in metres or fractions of the selection. Omit both to auto-fit. A disconnected selection can include empty space. |
| `wear` | From 0 (intact, default) to 1 (heavy wear). Chips follow the ink outline, including holes in letters. The recipe seed controls abrasion across the model. Layer `dirt` deposits grime over the remaining ink and exposed surface. |
| `color`, `opacity`, `roughness`, `metallic` | Color tints image decals or fills stencils. Paint blends in linear light and changes the ORM channels by coverage. |
| `count`, `text`, `thickness` | Repetitions for chevrons and hazard stripes. Stencils support A-Z, digits, spaces, slash, period and hyphen. A width of 0.8 times height per character works well. Thickness controls stroke width. |
| `height_m` | Positive raises the mark, negative engraves it. Overlapping heights add. A height-only stamp requires a nonzero value. |

Set `panel_m` for square panel spacing in metres. `panel_offset_m` shifts the grid in XYZ. `seam_m` is full joint width, `recess_m` the depth, `rivet_m` the head diameter and `rivet_height_m` the rise. Panel spacing must exceed seam width plus four rivet diameters. `bump_m` adds seeded grain, with frequencies controlled by `scale_m`.

Use `preview --channel` or the MCP `channel` property to switch between `shaded`, `base`, `occlusion`, `roughness`, `metallic`, `normal` and `relief`. The last view lights a neutral material to reveal fine detail. The normal channel shows tangent-space values on the model. These views reuse the cached bake.

## Inspect a finish

All rendered previews accept `zoom` from 1 to 16 and `focus=[u,v]` in the original camera square, measured from the upper left. The default center is [0.5,0.5]. With `part` or `select` the camera frames the subset first. In `quad` each camera uses the same relative focus.

- `channel=coverage` shows the strongest mask weight in orange and decal coverage in cyan over neutral geometry. `channel=issues` marks undersampled relief in red, triangles without a dedicated texel in yellow, missed projection rays in magenta and hits on a different part path in cyan. The overlays stay out of the exported textures.
- `compare=source` shows the unpainted model on the left and the current finish on the right. `compare=decals` keeps the paint and removes decals on the left. In an MCP session `compare=previous` shows the prior finish on the same geometry, including the pre-edit state during an edit. Both halves use the current UV layout, resolution and camera. Render separate `channel=uv` shots to compare layouts. The image is twice as wide as `size`. Only the current finish goes into the GLB and recipe.
- Check `atlas.missedByPart` for small faces and `atlas.undersampledByPart` for the part path, setting, last layer, affected texels and suggested minimum width. A texel can be affected by several fields. When panel spacing permits, `atlas.suggestedCode` combines explicit layer edits across parts. Check `samplingHint` for default fields or spacing conflicts. Try the code with `strict=true,dry_run=true` and review the result before keeping it. The baker never changes the design automatically.

## Read a bake

| Output | What to check |
| --- | --- |
| `model.glb` | Atlas textures use UV set 0. Generated layouts shift existing UVs up one index by default. The [Godot preset](#export-to-godot-4) reserves UV2 for lightmaps. Preserved layouts keep the original set numbering. Changing UV0 rebuilds imported tangents even for paint-only exports. Positions, normals, vertex colors, transforms, material names, emission and Sculta extras survive export. Instances can split into separate meshes for different finishes. |
| `baseColor.png` and `orm.png` | Base color uses sRGB. Linear ORM packs occlusion in red, roughness in green and metallic in blue. The default GLB requests bilinear filtering without cross-island mipmaps. |
| `normal.png` | Optional linear RGB8 glTF tangent-space normals (+Y). The exporter generates tangents for the atlas. Relief affects lighting while mesh silhouettes and collision shapes stay unchanged. |
| `displacement.png` | Linear grayscale16 geometric offsets for high-to-low bakes. Use the scale in `atlas.displacement` and the exported GLB’s UV0. |
| `preview.png` | Four views with studio lighting by default. An optional HDR skybox lights the shaded channel. The preview and AO treat all geometry as opaque, including glass. |
| `recipe.json` | Effective settings, layers and decals. Keep the referenced PNGs with this file to replay it against the source. |
| `manifest.json` | Source diagnostics, matches, atlas coverage and crease counts. Check `atlas.decalTexels` for stamp coverage in order. |

`subpixelTriangles` counts triangles covering less than a texel of UV area. `trianglesWithoutOwnTexel` counts triangles that share nearby samples after rasterization. `atlas.relief.undersampledTexels` flags areas with details narrower than two texels. Increase resolution or broaden the pattern if these affect visible features.

## Limits

- Use a single-scene, static, uncompressed triangle GLB with untextured materials. The importer accepts up to 512 MiB and two million triangles including instances. Animated, skinned, sparse, textured and degenerate inputs are unsupported.
- Each command batch accepts up to 64 KiB and 512 statements. Entry names can contain up to 64 bytes. A recipe can hold 128 material layers and 32 decals. JSON recipe files and single MCP requests are limited to 1 MiB each.
- Choose up to 12 output paths per request. Patina produces GLB, PNG, DDS and JSON files. On parts with over 4,096 sharp edge entries the wear mask uses local triangle edges to bound processing time.

## Build on Linux

Install a C++23 compiler, CMake 3.25+, Ninja, nlohmann-json and stb development headers. The tests also need Python 3.10+. From the repository root:

```bash
cmake -S . -B build/patina -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/patina
ctest --test-dir build/patina --output-on-failure
```

Then [connect Codex or Claude Code](#connect-an-mcp-client).

Use an output filesystem that supports unnamed temporary files (`O_TMPFILE`), such as Btrfs or ext4. Install Sculta in `~/.local/bin` or on `PATH` to enable direct `.sculta` imports. The integration test also looks for `sculta-mcp` on `PATH`.

### Experimental OpenCL ambient occlusion

The standard build and release ZIPs stay CPU-only. To try GPU ray tracing, install the OpenCL development files, including `CL/opencl.hpp`, and use a separate build directory. This build needs the OpenCL loader at launch even in CPU mode. The GPU driver must compile OpenCL C 1.2 and support FP32 denormals and correctly rounded division.

```bash
cmake -S . -B build/patina-opencl -G Ninja -DCMAKE_BUILD_TYPE=Release -DPATINA_OPENCL=ON
cmake --build build/patina-opencl
ctest --test-dir build/patina-opencl -L gpu --output-on-failure
PATINA_AO_BACKEND=opencl PATINA_AO_LOG=1 build/patina-opencl/patina eval examples/relay.glb \
  --recipe examples/relay.json --resolution 2048 --strict --out out/relay-gpu.glb
```

Set `PATINA_AO_BACKEND` for the CLI or the MCP server process. In Codex or Claude Code, point the server command at the OpenCL build and set the variable in the server environment. Restart the session after a change. Recipes and tool arguments stay the same.

| Value | When a bake needs AO |
| --- | --- |
| `cpu` or unset | Run on the CPU without probing devices. |
| `auto` | Try the GPU when atlas pixels × samples reaches 1,048,576. Use the CPU for smaller jobs or if OpenCL fails. |
| `opencl` | Require a GPU for every AO pass. Report an error if unavailable. |

`PATINA_AO_LOG=1` prints the GPU name to stderr after each successful dispatch. Leave it unset when parsing CLI errors as JSON. The GPU test compares raw AO, packed ORM, GLBs and MCP diagnostics against the CPU. Run it on each target driver before relying on byte-identical results. On a build machine without a GPU, use `ctest --test-dir build/patina-opencl -LE gpu` for the other checks.

Only the AO rays move to the GPU. UV layout, sampling, material evaluation, high-to-low projection and export still run on the CPU. A bake with no AO work sees no speedup. See [timings for four 2048² bakes](ROADMAP.md#optional-gpu-baking-experiment).

## Build on Windows

Install Visual Studio with the x64 C++ tools, Clang for Windows, CMake 3.25+ and Ninja. Tests use Python 3.10+ with the standard library. Sculta is optional for GLB workflows. The tests that run live Sculta commands skip when the relevant executable is unavailable.

Set `VCPKG_ROOT` to a bootstrapped vcpkg checkout. CMake uses [vcpkg.json](vcpkg.json) to install nlohmann-json and stb. If both are already installed, set `PATINA_DEPS` to the installed `x64-windows` prefix instead. From the repository root, run the build, tests and an example bake in PowerShell.

```powershell
.\build.cmd
$p = '.\build\patina\patina.exe'
& $p inspect examples\peregrine.glb --details
& $p validate examples\peregrine.glb --recipe examples\peregrine.json
& $p bake examples\peregrine.glb --recipe examples\rescue.json --dds --mip 0 --view iso --out build\my-courier
```

The project uses C++23 and clang-cl. Set `BUILD_TESTING=OFF` when configuring CMake without the test environment. Run `cmake --build build/patina --target package` in the developer shell to create the Windows ZIP. Keep the included dependency notices with the executable.

The CPU codecs include [bc7enc](https://github.com/richgel999/bc7enc_rdo), [bcdec](https://github.com/iOrange/bcdec) and stb_dxt. The source tree vendors the first two under `third_party`. The ZIP includes their licenses.

The [Peregrine source](examples/peregrine.sculta) and [untextured model](examples/peregrine.glb) are included with the example finishes.
