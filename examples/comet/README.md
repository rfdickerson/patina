# Comet Motor Service

![Comet's enamel canopy, pennants and red service pumps on a weathered concrete forecourt](screenshots/comet-finish.png)

This standalone scene study is separate from the per-model demo. Compare [clean paint](screenshots/comet-clean.png) with the [weathered finish](screenshots/comet-finish.png).

Comet is an original 1950s roadside gas station. A starburst pylon marks the entrance, three glass-topped pumps sit under a swept canopy, and a rolling tool chest stands between the two service bays. Follow the hose loops around the pumps or look for the hand crank on the oil drum. The roof has its own pipe runs and patch repairs for overhead cameras.

Bay **02** is open. Follow the striped ramps to the single-ram hydraulic lift, then look past the pressure gauge to the red steel lockers and the bench. The tools have modeled profiles, including the jaws of the spanners and the bow of the hacksaw. The rack between bays holds whitewall tires, batteries, oil tins and crates. Through the glazed door of bay **01** you can see a V8 on a wheeled stand and the compressor behind it.

| Outside the service bays | Inside bay 02 |
| --- | --- |
| [![Grease stains between the tire paths and corrosion along the shutter lips](screenshots/comet-apron.png)](screenshots/comet-apron.png) | [![The hydraulic lift, spare parts and tools in Godot](screenshots/comet-workshop.png)](screenshots/comet-workshop.png) |

Look between the tire paths for three old grease marks outside bay **01**. The darker oil near bay **02** catches more light than the surrounding concrete. Smaller drips sit under the V8 and beside the hydraulic ram.

The **21 × 17 m** station has **44,344 triangles** in **162 named parts** sharing one atlas. The doors and lift are fixed in position. The model has no collision mesh. The garage door, high side windows, rear exit and curved cashier windows use alpha-blended glass. The office has a till, counter, hanging lamps and oil display.

## Bake the weathered station

[comet.sculta](comet.sculta) defines the entire station in metres. Run from the repository root with `sculta` on PATH or set `SCULTA_EXE` to its absolute path. Patina compiles the script in strict scene mode and applies [finish.json](finish.json) and its seven local PNGs. No prebuilt mesh or network access is needed. Tested with Sculta 0.6.0, Patina 1.0.0 and Godot 4.8 Forward+.

Use a fresh output directory. To check the script, decals and UV layout first, use `validate` in place of `bake` and omit the DDS, view, size and output options.

```bash
./build/patina/patina bake examples/comet/comet.sculta --recipe examples/comet/finish.json \
  --godot --lightmap-uv 0 --dds --view rear-iso --size 1024 --out out/comet-station
```

Import `out/comet-station/model.glb` directly into Godot 4. Patina generates the paint atlas in UV0 and places each part’s Sculta unwrap in Godot UV2. The storefront faces +Z in Godot. For the custom DDS mip chains, follow the [Godot import steps](../../REFERENCE.md#export-to-godot-4). The studio image shows the baked model rendered in Godot.

### Game asset with one 4K texture

For a wider view of the service bays, export the whole station with one embedded 4096 × 4096 color atlas. Run from the repository root with a fresh output path.

```bash
./build/patina/patina export examples/comet/comet.sculta --recipe examples/comet/finish.json \
  --single-texture --godot --lightmap-uv 0 --out out/comet-game/Comet.glb
```

All 19 materials share this texture. Patina bakes ambient occlusion, rust and the five oil and grease marks into the color. Roughness and metalness are constant per material. The GLB needs no sidecar files or custom shader. The Godot flags select mip filtering and UV2 routing. Import the GLB directly into your game with standard settings.

Use view **6** in the [camera script](godot/orbit.gd) to frame both garage doors and the apron. The atlas provides about 43 texels per metre on the concrete, so the grain softens at close range. For a close-up study only, adding `--floor-detail "$(cat examples/comet/floor-detail.json)"` allocates a much larger texture.

### Inspect the workshop in Godot

The [Godot project template](godot) adds a turntable camera, four shop lights and a light over the cashier counter. The [comparison slider](godot/finish_slider.gd) uses the weathered model and three clean DDS maps. [clean.txt](clean.txt) removes the showroom wear and retains the enamel, signage and wall joints. Both finishes share the same UVs and lamp emission. Rebuild both together if the geometry or atlas settings change.

After the weathered bake, run these commands in Bash from the repository root. Use a fresh directory so Godot can build its import cache.

```bash
cp -R examples/comet/godot out/comet-game
cp examples/comet/{finish.json,aggregate.png,oil-drips.png,old-grease.png} out/comet-game/Station/
cp out/comet-station/model.glb out/comet-station/patina_import.gd out/comet-station/*.dds out/comet-game/Station/
./build/patina/patina eval examples/comet/comet.sculta \
  --code "$(cat examples/comet/showroom.txt examples/comet/clean.txt)" \
  --strict --godot --lightmap-uv 0 \
  --out out/comet-game/Station/clean.base.dds \
  --out out/comet-game/Station/clean.normal.dds \
  --out out/comet-game/Station/clean.orm.dds
godot --headless --path out/comet-game --import
godot --headless --path out/comet-game --script verify.gd
godot --path out/comet-game
```

Drag the white divider to reveal clean paint on the left and rust and dirt on the right. Press **C** for all clean, **W** for all weathered and **Space** for a 50/50 split. A project without the three clean maps opens with just the weathered station.

Drag away from the divider to orbit, right-drag to pan and scroll to zoom. Press **1** for the forecourt, **2** for the open bay, **3** for the workshop, **4** to look through the closed garage door, **5** for the tool board and **6** for the apron outside both doors. Press **R** to reset.

The [Godot check](godot/verify.gd) tests the slider, camera controls, UV2, tangents and the actual DDS texture data, including every mip. It compares both imported glass opacities to the GLB and checks for opaque geometry across the entrance and behind the windows. Run it after the first import or after changing the model.

For Patina MCP, send the following to `bake` to generate the weathered model and DDS textures.

```json
{"source":"examples/comet/comet.sculta","recipe_file":"examples/comet/finish.json","godot":true,"lightmap_uv":0,"dds":true,"view":"rear-iso","out":"out/comet-mcp"}
```

### Inspect the concrete up close

Press **7** and **W** for a close-up of the oil outside bay 02. The comparison shader uses the original concrete scan at about 560 pixels per metre and reads the stain locations from `Station/finish.json`. It adds the fine grain and oil edges missing from the atlas and fades back to the bake between 12 and 22 metres. Keep the JSON and the three source PNGs together when copying the Godot project. The standard multi-map bake uses the shared 4K atlas.

### Add fine corrosion for close views

The comparison project shares one 4K layout across the entire lot. It fits about 43 texels per metre, so a single texel spans more than two centimetres on a door frame. For the local comparison, export Patina’s rust mask alongside the clean and weathered DDS sets before the Godot import.

```bash
./build/patina/patina export examples/comet/comet.sculta --recipe examples/comet/finish.json \
  --godot --lightmap-uv 0 --mask-view rust --out out/comet-game/Station/rust.mask.png
```

The [Godot shader](godot/finish_slider.gd) uses the mask to locate corrosion. Fine noise anchored to the station breaks the broad patches into chips and varies their color, roughness and normals. The detail fades between 6 and 16 metres from the camera. It affects only the weathered side of the comparison on opaque materials. The exported GLB and clean finish stay unchanged. Regenerate the mask with both finishes if the geometry or UV layout changes.

## Compare the finishes

| Showroom enamel | Rust mask | Weathered finish |
| --- | --- | --- |
| ![Turquoise and vermilion enamel](screenshots/comet-showroom.png) | ![Metal highlighted where Patina applies oxide](screenshots/comet-rust.png) | ![Weathered Comet in the same view](screenshots/comet-weathered.png) |

All three views use Patina’s camera, which treats glass as opaque. Use the Godot scene or the studio image to check transparency. The center image shows where the two oxide layers act. White areas take the most rust. The shutter lips, rain streaks and pavement stains use separate decals.

The [showroom commands](showroom.txt) supply turquoise, vermilion and ivory enamel with light wear. The [weathering commands](weathering.txt) add corrosion, dust and stains. Both work on the same untextured mesh. Run these commands in Bash.

```bash
./build/patina/patina eval examples/comet/comet.sculta --code "$(cat examples/comet/showroom.txt)" \
  --strict --godot --lightmap-uv 0 --view rear-iso --size 1024 --out out/comet-clean.glb --out out/comet-clean.png

./build/patina/patina eval examples/comet/comet.sculta \
  --code "$(cat examples/comet/showroom.txt examples/comet/weathering.txt)" \
  --strict --view rear-iso --size 1024 --mask-view rust --out out/comet-rust.png
```

For an interactive edit, load `finish.json` and try `set corrosion opacity=.6` and `set scale opacity=.35` together. Inspect the shaded result with `compare="previous"`. The recipe uses 4K for the small meter faces, badges and raised seams. At lower resolutions, check the issues overlay before using the result.

| Detail | Where to look | How it works |
| --- | --- | --- |
| Chipped paint and rust | Door channels, canopy trim and pump bases | The `rust` mask favors exposed edges, damp recesses and steel near the ground. Chrome takes less rust than bare steel. Around the garage windows, the mask protects the flat faces of the bars and leaves the upward-facing ledges exposed. A separate [strip of oxide](seam-oxide.png) follows the lower lip of each shutter, including the raised one. |
| Sheltered steel | Lift, tools, lockers and spare parts | The `exposure` mask reduces corrosion on `Shop*` parts while letting the same paint age outdoors. The `pit_oil` layer concentrates grease around the hydraulic ram. |
| Rain streaks | Workshop lintel, side sill and canopy lettering | A transparent [runoff decal](runoff.png) adds color, roughness and shallow relief. The COMET letters are separate geometry. |
| Roof repairs | Office roof, air handler and vents | The [roofing texture](roof.png) supplies color and a low-amplitude relief stamp. The two roofs have opposite orientations. The `iron_wash` mask follows nearby pipes. |
| Concrete, tire marks and cracks | Forecourt and shop floor | [Aggregate](aggregate.png) adds surface color to both floors and fine relief to the apron. The [pavement marks](pavement.png) follow the tire paths and expansion joints. |
| Engine leaks | Both parking spots, engine stand and lift | [Old grease](old-grease.png) has a more matte finish than [fresh drips](oil-drips.png). Adjust the opacity and roughness of `bay_one_grease`, `bay_two_oil` and `bay_two_grease` independently. |

The [ImageGen prompts](imagegen-prompts.md) cover the six generated textures. To rebuild the procedural tire marks, cracks and small spills, run `python3 examples/comet/pavement.py`.

## Build a glazed door with Sculta and Patina

[door.sculta](door.sculta) is a standalone study of the closed garage door. It defines the frame, panels, window spacing, two glass opacities and source unwrap in text. [door.txt](door.txt) supplies a small Patina finish. Run from the repository root with Sculta on PATH.

```bash
./build/patina/patina eval examples/comet/door.sculta --code "$(cat examples/comet/door.txt)" \
  --strict --godot --lightmap-uv 0 --out out/comet-door.glb
```

This build takes no input meshes or images. With Sculta 0.6.0 and Patina 1.0.0, Godot 4.8 imported eight surfaces with UV2 and tangents. The main panes kept 22% opacity and the upper panes kept 31%.

## Edit the station and render the comparison

The script starts with profile, lettering and material helpers, followed by nine groups. Edit the `Garage` section for the two sectional doors, `Lift` for the hydraulic equipment, `Workbench` for the tools and `Parts` for the whitewalls, V8 and compressor. The `Pumps` section defines the island, canopy and dispensers. The street faces negative Y before GLB export.

Each named part combines separated solids of one finish before unwrapping. Preserve the material names and the `Garage*`, `Pipework*`, `Shop*`, `Bay*` and `Vinyl*` prefixes when splitting or adding parts. Keep the individual decal targets such as `Price`, `Hours`, `OilSign` and `Signboard` stable.

Keep the Sculta source, Patina commands and recipe, seven original PNGs, prompt notes and Godot template under version control. Write the generated meshes, texture maps, captures and Godot import cache under `out/`. The PNG inputs preserve the exact artwork between builds.

To render the comparison, export the neutral scene and use the imported project from above. The [comparison script](godot/compare.gd) uses the same lights and camera for all three shots. Run both Godot capture commands with a rendering display.

```bash
sculta eval --scene --strict --no-fs --out out/comet.glb examples/comet/comet.sculta
mkdir -p out/comet-shots
godot --path out/comet-game --script compare.gd -- "$PWD/out/comet.glb" "$PWD/out/comet-shots"
godot --path out/comet-game --script verify.gd -- "$PWD/out/comet-shots"
```

Use `comet-clean.png` and `comet-finish.png` together for a local comparison. The neutral mesh is `comet-source.png`. The verification script also saves `comet-slider.png` and the seven numbered camera presets. Run `python3 scripts/render_demos.py workshop --captures out/comet-shots` to refresh the two detail images above.
