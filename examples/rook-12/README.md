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
