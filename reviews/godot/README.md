# Patina to Godot · Hard-surface asset review

**1.0 follow-up.** The [release comparison](../../examples/rook-12/README.md#projection-review) uses the same cage with higher precision for missed edge samples. Misses fell from 6,745 to 3,775. The measurements below document the earlier review and first retest.

## P0 retest after implementation

All four fixes passed on Linux with Blender 5.3.1 and Godot 4.8. The new [Godot preset](../../REFERENCE.md#export-to-godot-4) is opt-in. Tangent repair and projection diagnostics apply to ordinary exports too.

| Check | Baseline | Retest |
| --- | --- | --- |
| Blender lightmap in Godot UV2, smart layout | 0 of 6 meshes | 6 of 6 with `--godot`. Maximum UV error across the six test configurations was 0.000022 or less. |
| Misaligned tangent frames, paint-only GLB | 864 of 1,512 triangles | 0 of 1,512. All 3,936 runtime vertices matched the relief bake's geometry, UVs and tangent frames. |
| Deliberately renamed high-poly hatch | No new warning | Report identified `Rook/Body/chest_hatch`, with 26,676 misses out of 26,676 rays. A 0.99 per-part limit stopped publication. |
| GLB surfaces with mip sampling enabled | 0 of 262 | 262 of 262 with `--godot`. Mean change per camera step fell from 4.46 to 2.47. With the generated DDS import script it was 2.32. |

| Normal map assigned after import | Deliberate naming failure |
| --- | --- |
| ![Blender fuse box in Godot under grazing light with the relief material applied after export](late-normal.png) | ![Patina issues view highlighting the unmatched battery hatch in magenta](renamed-hatch.png) |

The panel rendered with the generated DDS import script matched the earlier manual DDS setup pixel for pixel. I also checked scaled emission on Peregrine, vertex tint and alpha on a modified panel, and fallback to embedded maps when a DDS file was missing or the wrong size.

**Remaining risk.** The matched Rook normal map stayed byte-identical. Of its 6,745 missed rays, 1,098 belonged to the rim flange, or 9.54% of samples there. The new checks make that visible. Cage and geometry adjustments remain an artist decision. This retest checked the UV data and Forward+ renders under software Vulkan. It excluded LightmapGI baking, hardware performance, mobile and web.

## Original review at `f32f793`

**Fix the handoff first.** Patina produced convincing paint, relief and wear on all four assets. The most expensive mistakes were easy to miss in a shaded preview. A lightmap moved to the wrong channel, tangents survived a UV change, and a renamed part lost thousands of normal samples without a new warning.

This is an independent assessment. I used the public [Blender Bros Accelerator](https://www.blenderbros.com/accelerator) outline for the bevel, weighted-normal, material and mech workflow. Their [game asset course outline](https://www.blenderbros.com/gameasset) also covers unwrapping, simplification, triangulation and baking. The tests below use original and repository assets. The priorities are my recommendations.

![Rook 12 in Godot Forward+, with the original imported materials and two directional lights](rook-godot.png)

*Rook 12 in Godot 4.8 Forward+. The 2K bake retained 32 decals, 212 named parts and 28,072 triangles. The chest warning is readable here. Its distance test is below.*

## What I would ship today

For an untextured static prop, apply the intended bevels, weighted normals and triangulation in Blender. Use `preserve` when the paint UVs are unique and the existing lightmap matters. Otherwise use smart UVs and check or regenerate UV2 in Godot. Bake the normal map with the finish. Import only the baked GLB first, then inspect a moving camera at the smallest intended screen size. If you want Patina's custom mips, bind the DDS files explicitly and test both lettering and island edges with mip filtering enabled.

## Fix first · Prevent silent errors

| Priority | What happened | Change and acceptance test |
| --- | --- | --- |
| 1. Keep Blender lightmaps in Godot UV2 | Smart unwrapping inserted a new atlas at `TEXCOORD_0`. On all six fuse-box meshes, Godot received the old paint UVs in UV2 and the authored lightmap in `CUSTOM0`. Preserve mode kept UV2 correct. | Let the artist choose which source set goes to `TEXCOORD_1`. Print the mapping before export. Reimport both modes and compare Godot UV2 with the authored lightmap within 0.0001. [Godot reserves UV2 for baked light](https://docs.godotengine.org/en/stable/tutorials/3d/global_illumination/using_lightmap_gi.html). |
| 2. Rebuild tangents when UV0 changes | In a smart bake **without** a normal map, the original tangents persisted. In Godot, 864 of 1,512 triangles deviated over 45° from the new projected +U direction at all three corners. The largest four were nearly 180° off. The source and smart bake with relief each had zero such faces. | Regenerate tangents or omit stale ones so the importer can rebuild them. Assign the same asymmetric normal stamp to both bakes in Godot and compare under raking light. This matters when a normal map is added later. |
| 3. Report projection failures per part | Rook's 40 mm matched cage hit 99.71% of samples. Renaming only the high mesh's `chest_hatch` increased misses from 6,745 to 33,417. Strict evaluation succeeded with the same warnings. `missedByPart` describes UV sampling, a separate issue. | Check part paths before casting. Show missed rays, wrong-part hits and a heatmap per part. Let builds fail on missing required pairs or a chosen miss limit. The rename test should identify the hatch by name. |
| 4. Offer a tested Godot import preset | All 262 surfaces across the four main imports used linear filtering without mip sampling. Godot still generated mip chains for the embedded textures. Standalone DDS files loaded intact but required manual assignment. | Offer an explicit choice between the existing GLB sampler and mipmapped delivery. Generate a material or import script for the DDS option. Verify texture bindings, filter, clamp, normal direction, opacity and emission after a clean reimport. |

### What the engine actually sampled

The 1K [service panel](../../examples/service-panel.json) imported with shared ORM correctly wired to red occlusion, green roughness and blue metallic. Godot enabled the normal map with strength 1 and left green unchanged, consistent with its [positive-Y normal convention](https://docs.godotengine.org/en/stable/tutorials/3d/standard_material_3d.html#normal-map). Keep that behavior.

| Panel material | Base / ORM / normal on this machine | Levels present | Mean change per ¼-pixel camera step |
| --- | --- | ---: | ---: |
| Imported GLB | BC1 / BC1 / BC5 | 11 | 4.46 |
| Same material, only mip filtering enabled | BC1 / BC1 / BC5 | 11 | 2.47 |
| Patina DDS bound manually, mip filtering enabled | BC7 sRGB / BC7 linear / BC5 | 11 | 2.32 |

The panel was 120 pixels wide. I averaged absolute changes per 8-bit RGB channel over the central 106 × 52 pixels and four horizontal steps. This measures sensitivity to motion. Softer imagery can also lower the score. The largest improvement came from changing the filter. Godot returned all three compressed DDS payloads byte-for-byte, including the final 1 × 1 level. See [Godot texture filters](https://docs.godotengine.org/en/stable/classes/class_basematerial3d.html#enum-basematerial3d-texturefilter) and [DDS loading](https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/importing_images.html).

## Next · Keep important details readable

**5. Budget UV space by part and viewing distance.** At 1K the beveled Blender fuse box had 74 triangles without a dedicated texel in smart mode, 284 with Blender's layout preserved and 368 in legacy mode. Every smart miss was on a bolt. Reducing just the bolt bevels from three segments to one took the mesh from 1,512 to 648 triangles and eliminated all 74 misses. The label kept its 5,206 painted texels. A 3 mm matched cage missed only six projection samples on that low mesh.

Show the artist a choice of simplifying tiny bevels, reserving density for hero surfaces or increasing resolution. Compare physical widths alongside suggested edits. Patina's proposed 2K fix for Rook widened a 3 mm bonnet seam to 11.32 mm.

| Rook low mesh, smart UVs | Atlas coverage | Nominal texels/m | Triangles without own texel | Chest warning texels |
| --- | ---: | ---: | ---: | ---: |
| 1K, 3 px padding | 26.3% | 54.9 | 1,485 | 31 |
| 2K, 1 px | 77.5% | 212.3 | 0 | 385 |
| 2K, 3 px | 54.9% | 176.5 | 8 | 275 |
| 2K, 8 px | 12.4% | 77.9 | 418 | 79 |
| 4K, 3 px | 71.7% | 415.5 | 0 | 1,077 |

**6. Warn about bleed at the first unsafe mip.** In a controlled 1K atlas with a four-pixel gap between black and white metallic islands, the black edge sampled 30/255 at mip 3 and 79/255 at mip 4. Patina reported zero mixed island texels at both levels. The filtered uncompressed and BC7 previews agreed. The current metric counts islands competing during downsampling. It misses neighboring samples blended during display. Add a bilinear footprint overlay. Widening the actual gap to 16 pixels kept that edge black through mip 4. With preserved UVs, changing padding alone cannot move the islands.

**7. Check final decal visibility.** A panel test painted `OFF` and then completely covered it with a stripe. Strict evaluation counted 1,943 text texels. Removing the text produced byte-identical base and ORM maps. Report surviving contributions separately for color, roughness, metal and height. Warn when a required label is covered. Show projected stroke width and a mip preview for critical lettering.

| Full resolution | Mip 2 |
| --- | --- |
| ![KEEP CLEAR visible before and after BC7 at full resolution](hatch-0.png) | ![KEEP CLEAR unreadable in both versions at mip 2](hatch-2.png) |

*Each Patina preview pairs filtered source on the left with decoded BC7 on the right. Rook's warning is about eight texels tall at the base level and two at mip 2. Both halves lose the words. Changing the codec alone would miss the problem.*

**8. Anchor markings to the part.** The fuse-box parent was rotated by 0.13 radians. I had to counter-rotate the world-projected label by 7.45° to align it. Offer object-local and face-aligned projection alongside the current world and cylindrical controls. A rotated hatch should keep its label square while dust still settles from above.

## Materials and delivery

**9. Give exposed surfaces their own PBR values.** With every material set to zero metallic, turning wear from 0 to 1 on the rubber case alone raised peak metallic from 0 to 237/255. The [wear calculation](../../src/bake.cpp) drives exposed surfaces toward 0.93 metallic and 0.40 roughness. Add substrate metallic and roughness controls. Test scuffed rubber, scratched plastic and chipped enamel over steel under the same light. Rubber should stay dielectric.

**10. Separate deposits and protect selected markings.** The relay station already responds well to AO, height and noise. Raising the dirt band and increasing grime darkened the lower walls while keeping the windows clear. The final dirt pass also crosses printed marks. Let artists adjust dry dust, greasy joints and runoff separately, mask the deposits by decal, and preview their roughness effect. Check that soot follows a moved vent and a protected bay number keeps its contrast.

![Patina relay comparison, original on left and stronger ground dirt on right](soot.png)

*At 1K the weather layer grew from 224,732 to 230,957 affected texels. I changed the ground range to [3.2, 0.42] m, housing dirt to 0.80 and grime to 0.75, and weather roughness, opacity and metallic to 0.92, 0.93 and 0.02.*

**11. Batch static geometry by compatible material.** A Godot experiment combined fixed parts after import. The viewport's visible draw calls fell from 212 to 13 for Rook and from 37 to 5 for the relay. Rook kept all 28,072 triangles. Offer this as an opt-in export, keep editable source paths, and exclude moving assemblies, special pivots and collision nodes. Check silhouettes, emission and culling in several views. These counts describe one view and do not predict frame rate.

**12. Explain Blender import blockers before baking.** A placeholder image texture blocked import. Linked bolts with stacked UVs failed preservation with triangle numbers. Smart mode expanded three shared meshes into six. List material names, unsupported slots, overlapping object pairs and projected mesh growth. Offer explicit choices to strip placeholders on a copy, repack UVs, or keep shared geometry where the finish permits it.

## Test scope and repeat checks

Patina 0.7.0 at `f32f793`, Blender 5.3.1 and Godot 4.8 stable on Linux. I used Patina MCP and CLI, Godot's scene importer and Forward+ with Vulkan software rendering. The test covers static props. Mobile, web, hardware performance and a full LightmapGI bake remain untested.

- **Geometry** · A custom six-mesh Blender fixture used weighted normals, triangulated bevels, a rotated parent and separate paint and lightmap UVs. Inspect Godot's UV, UV2, custom and tangent arrays after a fresh import.
- **Normal transfer** · Follow the [low Rook recipe](../../examples/rook-12/README.md#bake-a-lighter-rook) at 2K with 3 px padding. For the rename control, use the same geometry, padding and 40 mm matched cage without paint. Rename only the high hatch and compare `atlas.projection` and lint.
- **Filtering** · Bake the [panel](../../examples/service-panel.glb) with its recipe at 1024 and `--dds`. Import the GLB alone first. Compare the same view after enabling mip filtering, then rebind the three DDS files. On Rook use the low mesh and saved finish with `--channel base --view low-iso --zoom 6 --focus '[0.399,0.654]' --compare dds` at mips 0 and 2.
- **Weathering** · Start with [the relay recipe](../../examples/relay.json). Inspect the named soot mask, the layer's affected texels and the shaded result separately. The mask can extend beyond the selected material.
