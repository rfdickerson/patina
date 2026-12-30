# Comet Motor Service

![Comet's enamel canopy, pennants and red service pumps on a weathered concrete forecourt](../../docs/comet-finish.png)

[Compare clean paint with rust and dirt](../../docs/index.html#comet) in the local demo. Drag the divider across the canopy, the door frames and the concrete apron.

Comet is an original 1950s roadside gas station. A starburst pylon marks the entrance, three glass-topped pumps sit under a swept canopy, and a rolling tool chest stands between the two service bays. Follow the hose loops around the pumps or look for the hand crank on the oil drum. The roof has its own pipe runs and patch repairs for overhead cameras.

Bay **02** is open. Follow the striped ramps to the single-ram hydraulic lift, then look past the pressure gauge to the red steel lockers and the bench. The tools have modeled profiles, including the jaws of the spanners and the bow of the hacksaw. The rack between bays holds whitewall tires, batteries, oil tins and crates. Through the glazed door of bay **01** you can see a V8 on a wheeled stand and the compressor behind it.

![The hydraulic lift, spare parts and tools in Godot](../../docs/comet-workshop.png)

The **21 × 17 m** station has **44,344 triangles** in **162 named parts** sharing one atlas. The doors and lift are fixed in position. The model has no collision mesh. The garage door, high side windows, rear exit and curved cashier windows use alpha-blended glass. The office has a till, counter, hanging lamps and oil display.

## Bake the weathered station

[comet.sculta](comet.sculta) defines the entire station in metres. Run from the repository root with `sculta` on PATH or set `SCULTA_EXE` to its absolute path. Patina compiles the script in strict scene mode and applies [finish.json](finish.json) and its three local PNGs. No prebuilt mesh or network access is needed. Tested with Sculta 0.6.0, Patina 1.0.0 and Godot 4.8 Forward+.

Use a fresh output directory. To check the script, decals and UV layout first, use `validate` in place of `bake` and omit the DDS, view, size and output options.

```bash
./build/patina/patina bake examples/comet/comet.sculta --recipe examples/comet/finish.json \
  --godot --lightmap-uv 0 --dds --view rear-iso --size 1024 --out out/comet-station
```

Import `out/comet-station/model.glb` directly into Godot 4. Patina generates the paint atlas in UV0 and places each part’s Sculta unwrap in Godot UV2. The storefront faces +Z in Godot. For the custom DDS mip chains, follow the [Godot import steps](../../README.md#export-to-godot-4). The studio image shows the baked model rendered in Godot.

### Inspect the workshop in Godot

The [Godot project template](godot) adds a turntable camera, four shop lights and a light over the cashier counter. The [comparison slider](godot/finish_slider.gd) uses the weathered model and three clean DDS maps. [clean.txt](clean.txt) removes the showroom wear and retains the enamel, signage and wall joints. Both finishes share the same UVs and lamp emission. Rebuild both together if the geometry or atlas settings change.

After the weathered bake, run these commands in Bash from the repository root. Use a fresh directory so Godot can build its import cache.

```bash
cp -R examples/comet/godot out/comet-game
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

Drag away from the divider to orbit, right-drag to pan and scroll to zoom. Press **1** for the forecourt, **2** for the open bay, **3** for the workshop, **4** to look through the closed garage door and **5** for the tool board. Press **R** to reset.

The [Godot check](godot/verify.gd) tests the slider, camera controls, UV2, tangents and the actual DDS texture data, including every mip. It compares both imported glass opacities to the GLB and checks for opaque geometry across the entrance and behind the windows. Run it after the first import or after changing the model.

For Patina MCP, send the following to `bake` to generate the weathered model and DDS textures.

```json
{"source":"examples/comet/comet.sculta","recipe_file":"examples/comet/finish.json","godot":true,"lightmap_uv":0,"dds":true,"view":"rear-iso","out":"out/comet-mcp"}
```

### Add fine corrosion for close views

The station shares one 4K atlas across the entire lot. It fits about 43 texels per metre, so a single texel spans more than two centimetres on a door frame. For the website tour, export Patina’s rust mask alongside the clean and weathered DDS sets before the Godot import.

```bash
./build/patina/patina export examples/comet/comet.sculta --recipe examples/comet/finish.json \
  --godot --lightmap-uv 0 --mask-view rust --out out/comet-game/Station/rust.mask.png
```

The [Godot shader](godot/finish_slider.gd) uses the mask to locate corrosion. Fine noise anchored to the station breaks the broad patches into chips and varies their color, roughness and normals. The detail fades between 6 and 16 metres from the camera. It affects only the weathered side of the comparison on opaque materials. The exported GLB and clean finish stay unchanged. Regenerate the mask with both finishes if the geometry or UV layout changes.

## Compare the finishes

| Showroom enamel | Rust mask | Weathered finish |
| --- | --- | --- |
| ![Turquoise and vermilion enamel](../../docs/comet-showroom.png) | ![Metal highlighted where Patina applies oxide](../../docs/comet-rust.png) | ![Weathered Comet in the same view](../../docs/comet-weathered.png) |

All three views use Patina’s camera, which treats glass as opaque. Use the Godot scene or the studio image to check transparency. The center image shows where the two oxide layers act. White areas on the alloy fittings and door frames take the most rust. The rain streaks and pavement stains are separate decals.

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
| Chipped paint and rust | Door channels, canopy trim and pump bases | The `rust` mask combines surface curvature, proximity to the ground, occlusion and two noise scales. Dark pitting and orange oxide have separate layers. The mask excludes vinyl pennants, cones and price plates. |
| Sheltered steel | Lift, tools, lockers and spare parts | The `exposure` mask reduces corrosion on `Shop*` parts while letting the same paint age outdoors. The `pit_oil` layer concentrates grease around the hydraulic ram. |
| Rain streaks | Workshop lintel, side sill and canopy lettering | A transparent [runoff decal](runoff.png) adds color, roughness and shallow relief. The COMET letters are separate geometry. |
| Roof repairs | Office roof, air handler and vents | The [roofing texture](roof.png) supplies color and a low-amplitude relief stamp. The two roofs have opposite orientations. The `iron_wash` mask follows nearby pipes. |
| Oil, tire marks and cracks | Pump approaches and both service bays | [Pavement art](pavement.png) projects downward over the slab. Its generator uses wheel spacing, bay positions and the expansion joint offsets in the recipe. |

The [imagegen prompts](imagegen-prompts.md) record how the roofing and runoff textures were generated. The pavement pattern is procedural. To rebuild that PNG, run `python3 examples/comet/pavement.py`.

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

Keep the Sculta source, Patina commands and recipe, three original PNGs, prompt notes and Godot template under version control. Write the generated meshes, texture maps, captures and Godot import cache under `out/`. The PNG inputs preserve the exact artwork between builds.

To render the comparison, export the neutral scene and use the imported project from above. The [comparison script](godot/compare.gd) uses the same lights and camera for all three shots. Run both Godot capture commands with a rendering display.

```bash
sculta eval --scene --strict --no-fs --out out/comet.glb examples/comet/comet.sculta
mkdir -p out/comet-shots
godot --path out/comet-game --script compare.gd -- "$PWD/out/comet.glb" "$PWD/out/comet-shots"
godot --path out/comet-game --script verify.gd -- "$PWD/out/comet-shots"
```

Use `comet-clean.png` and `comet-finish.png` together in the website slider. The neutral mesh is `comet-source.png`. The verification script also saves `comet-slider.png` and the five numbered camera presets.
