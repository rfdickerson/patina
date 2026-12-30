# Harbor Keeper

[Compare the meshes](../../docs/index.html#bake) · [Game GLB](../../docs/demos/harbor-keeper.glb) · [Normal](../../docs/demos/harbor-keeper.normal.png) · [Displacement](../../docs/demos/harbor-keeper.displacement.png) · [Recipe ZIP](../../docs/demos/harbor-keeper-recipe.zip)

The dock robot stands 1.36 m tall. One [Sculta design](keeper.sculta) generates two static meshes in the same pose. The `_low` switch sets the number of curve segments, simplifies bevels and removes the machined lens grooves, driver slots and hose ribs. Each of the 110 part paths stays the same.

| Build | Triangles | Purpose |
| --- | ---: | --- |
| `keeper.sculta` with `_low = 0` | 121,448 | Detailed reference for projection |
| `game.sculta` with `_low = 1` | 23,796 | Game mesh with 80.4% fewer triangles |

Patina unwraps the game mesh, matches parts and casts rays up to 10 mm on each side. The 2048 × 2048 bake matched all 2,553,082 rays and changed 426,267 normals. In the demo, use **Topology** to compare the triangle counts visually. Use **Transfer** to see how the screw slots catch light on the same game mesh before and after projection. **Finish** compares the painted models under the same lighting.

The pressure hoses leave brass sockets beneath the two side intakes. The sockets and upper hose controls share the helmet’s pose. Both lower ends stay centered in the shoulder fittings. Sculta checks that the hoses seat at both ends and clear the chin on each mesh.

## Follow Codex from HK-07 to HK-08

The [offline replay](../../docs/index.html#workflow) follows Codex through a Patina MCP session. The [rescue edits](rescue.txt) change the hull to safety orange, darken the grime near the boots and update the front plate and rear number. With a deliberately short 1 mm projection cage, many rays miss the engine hose. Codex inspects the magenta marks in the issues view and retries at 10 mm, keeping the zero-miss limit.

Download the [HK-08 game model](../../docs/demos/hk-08.glb) or the [rescue recipe ZIP](../../docs/demos/hk-08-recipe.zip). Compare `original.json` with `recipe.json` and follow the tool calls in `session.json`. The two robots share the same geometry and [displacement map](../../docs/demos/harbor-keeper.displacement.png). Each GLB includes its own normal map.

## Build both variants

Extract the [Harbor Keeper pipeline ZIP](../../docs/demos/harbor-keeper-recipe.zip). From that folder, with Sculta and Patina on your PATH, run the first command to check both targets without writing files. Run the second to publish both packages.

```bash
patina build pipeline.json --dry-run
patina build pipeline.json --out builds
```

The [pipeline](../../docs/index.html#bakeRecipe) applies the five [rescue edits](rescue.txt) only to HK-08. Both targets require normal and displacement maps, at most 24,000 triangles, zero projection misses and zero warnings. If either fails, Patina writes neither package. Check `builds/build.json` for the results and open `builds/harbor/model.glb` or `builds/rescue/model.glb` to inspect the assets.

To iterate on HK-08, edit the rescue target in `pipeline.json` and run `patina build pipeline.json --target rescue --out revised`. Use a fresh output directory on each run.

## Move the lift cuff

In the [geometry-aware material demo](../../docs/index.html#joint), compare the greased piston with clean steel and inspect the contact mask. The [joint ZIP](../../docs/demos/keeper-joint.zip) includes the HK-07 finish with [three edits](joint.txt) already applied. The rod extends 140 mm to expose the joint. The orange cuff controls the grease on the piston through a [proximity mask](../../README.md#make-grease-follow-a-joint).

To reproduce the five bakes, set `_cuff_mm` to the same value in `game.sculta` and `keeper.sculta`. Use 261, 291, 321, 351 or 381. Keep `recipe.json` unchanged and run the command below for each pose. The exported GLB is static.

In a Patina MCP session, load both models once and use `eval` with `rebind=true` and both updated sources after each move. Preview `mask_view="contact"`. In `baked/manifest.json` or the MCP report, check that `atlas.proximity.contact.byPart` lists only `Keeper/Lift/lift_piston`, with no unreported texels. At 321 mm the reference bake covers 5,723 texels and misses zero projection rays.

## Rebuild a finish

Extract the recipe ZIP for the finish you want. With Sculta and a Patina build that supports displacement on PATH, run the included command from that folder.

```bash
patina bake game.sculta --high-source keeper.sculta --match-parts --cage-m 0.01 --max-projection-miss 0 --recipe recipe.json --godot --out baked
```

The ZIP includes both Sculta files, the portable Patina recipe, the two source images it references and the command in `bake.txt`. Edit the finish in `recipe.json` and choose a fresh output directory for each run. The zero miss limit rejects a bake if any part fails to project. Use `--channel issues` without that limit to inspect misses after a geometry change.

## Use the game asset

Import `baked/model.glb` with UV0 and tangents intact. It contains the static game mesh, sRGB base color, linear occlusion/roughness/metallic texture and a linear +Y tangent-space normal map. The separate normal PNG matches the embedded texture. The robot has no skeleton or animation.

Use the optional `baked/displacement.png` with a shader that supports displacement. Load it as linear, single-channel 16-bit data using the same UVs. In this bake, a sample above 32768 pushes the surface outward. To decode a normalized sample in metres, use `(sample * 65535 - 32768) * 0.01 / 32767`. Subdivide the rendered surface enough to resolve the details if you move vertices. Check seams before applying displacement across hard edges. The GLB alone uses the baked normals for lighting.

## Edit the source

The [finish commands](finish.txt) select parts by name and material. Patina reads [spray.png](spray.png) as a rain height stamp. The transparent [spall.png](spall.png) exposes primer and scratched steel at chipped edges. These [Imagegen prompts](prompts.txt) produced both source images. Patina combines their relief and surface grain with the projected normals. The displacement texture records only geometric offsets.

From the repository root, run `python3 scripts/render_demos.py keeper` to regenerate HK-07. Use `python3 scripts/render_demos.py workflow` for HK-08 and `python3 scripts/render_demos.py joint` for the moving cuff. Both use the refreshed HK-07 recipe ZIP. The shaded views use the repository’s hangar HDR for reflections. Run `python3 tests/check_site.py` to verify the triangle count, tangents, embedded normal map, contact reports and recipe files.
