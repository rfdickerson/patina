# Rook / 12

![Rook's camera, salvage claw, inspection probe and cable winch in a Blender studio render](../../docs/rook-12.png)

Rook is a tracked municipal recovery robot in a fixed working pose. The model has 212 named parts in five assemblies. The finish uses a 4096 × 4096 atlas, 40 material layers and 32 decals. Look for primer showing through the front hatch, oil at the cable fairlead and road spray above the tracks.

## Bake a lighter Rook

The `_low` switch reduces curve segments and removes small bevels while preserving all 212 part paths. The default build has 55,336 triangles. The lighter one has 28,072.

From the repository root, generate a low mesh and project the full-detail Sculta model onto it. Use a fresh directory.

```bash
mkdir -p out/rook-study-lod
sed 's/^_low = 0$/_low = 1/' examples/rook-12/rook-12.sculta > out/rook-study-lod/low.sculta
patina eval out/rook-study-lod/low.sculta --high-source examples/rook-12/rook-12.sculta \
  --match-parts --cage-m 0.04 --code "$(cat examples/rook-12/finish.txt)" --resolution 2048 \
  --view low-iso --size 1280 --out out/rook-study-lod/rook.glb \
  --out out/rook-study-lod/rook.normal.png --out out/rook-study-lod/preview.png
```

For MCP, send the model code with `_low = 1` to Sculta’s `eval` with `scene=true` and `out=["out/rook-study-lod/low.glb"]`. Send that GLB as `source` and the finish commands as `code` to Patina’s `eval`. Then call Patina’s `bake` with

```json
{"high_source":"examples/rook-12/rook-12.sculta","match_parts":true,"cage_m":0.04,"resolution":2048,"view":"low-iso","out":"out/rook-study-lod/baked"}
```

### Projection review

| Full detail · 55,336 triangles | Game mesh · 28,072 triangles | Issues on the game mesh |
| --- | --- | --- |
| ![Rook under studio lighting](../../docs/demos/rook-high.png) | ![Rook with projected normals under the same light](../../docs/demos/rook-low.png) | ![Missed samples in magenta around the wheels and fine detail in red](../../docs/demos/rook-issues.png) |
| 22.04 s · 345 MiB peak | 16.77 s · 262 MiB peak | 3,775 misses · 0 cross-part hits |

These single Patina 1.0 runs on an Intel Core Ultra 7 258V with Fedora Linux 45 used the 2048² atlas, three pixels of padding, `finish.txt`, a 1000px low-iso preview, a normal PNG and a textured GLB. The game mesh keeps the front panel seams and the claw markings. The lens rim and round joints have more angular silhouettes. All 32 decals sampled paint on both meshes. The smallest coverage was 143 texels on the original and 158 on the game mesh.

The matched 40 mm cage hit 2,341,562 of 2,345,337 rays. The track belts account for 1,712 misses and the rim flange for 1,098, or 9.54% of the flange’s samples. The other warnings are separate. Red highlights detail narrower than the texture sampling allows, and eight triangles on the game mesh lack a dedicated texel. Keep the same recipe and padding when switching to `--channel issues` to reproduce this view.

## Rebuild with MCP

Start both servers with the repository as their shared root. Send the contents of [rook-12.sculta](rook-12.sculta) as `code` to Sculta’s `eval` with `scene=true`, `strict=true` and `out=["out/rook-study/source.glb"]`.

In Patina’s `eval`, use that GLB as `source` and the contents of [finish.txt](finish.txt) as `code`. Set `strict=true`, `preview=true` and `view="low-iso"`. Use `out=["out/rook-study/rook-12.glb","out/rook-study/rook-12.json"]` to save the textured model and portable recipe.

## Rebuild from a shell

With both programs on your path, run this from the repository root. Pick a fresh directory on each run.

```bash
patina eval examples/rook-12/rook-12.sculta \
  --code "$(cat examples/rook-12/finish.txt)" --strict --view low-iso --size 1800 \
  --out out/rook-rebuild/rook-12.glb --out out/rook-rebuild/rook-12.json \
  --out out/rook-rebuild/rook-12.png --out out/rook-rebuild/textures/rook-12.base.png \
  --out out/rook-rebuild/textures/rook-12.orm.png --out out/rook-rebuild/textures/rook-12.normal.png
```

The GLB embeds the base color, occlusion/roughness/metallic and tangent-space normal maps. Keep the seven `rook-12.art-*.png` files beside the exported JSON when moving the recipe. Patina produces the low-angle preview. The image above shows the same model rendered in Blender.

## Inspect composable masks

Append [masks.txt](masks.txt) to the original finish to expose steel, trap dirt and settle dust. From the repository root with Sculta installed, run the following in Bash.

```bash
patina eval examples/rook-12/rook-12.sculta --code "$(cat examples/rook-12/finish.txt examples/rook-12/masks.txt)" --resolution 2048 --mask-view steel_exposure --view low-iso --out out/rook-edge.png --out out/rook-edge.mask.png --out out/rook-finish.json
```

With MCP, use the same commands in one `eval` call. Preview `steel_exposure`, `trapped_dirt` and `settled_dust` using `mask_view`. To check a geometry change, double the last argument of the chest hatch’s `fascia` from .011 to .022 in a copy and pass that file as `source` with `rebind=true`. Inspect the edge mask on `part="chest_hatch"` again.
