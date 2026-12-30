# Field Notes UV comparisons

Each archive compares one saved Meshy UV Unwrap export with Patina Smart UV on the same geometry. Vera 66 and Lido 125 exceed Meshy’s 40,000-face limit, so their uploads use fewer segments on curves and bevels. The original showcase meshes are unchanged. Linea fits at full detail.

| Model | Original triangles | Uploaded | Returned and compared |
| --- | ---: | ---: | ---: |
| Vera 66 camera | 48,426 | 38,170 | 38,002 |
| Linea typewriter | 31,688 | 31,688 | 31,678 |
| Lido 125 scooter | 62,710 | 38,708 | 38,686 |

Meshy changes the triangle count during export. We unwrap its returned geometry in Patina, then verify that every world-space triangle corner matches before measuring either layout.

- The file ending in `-upload.glb` is the actual neutral upload. The Vera and Lido archives also include the lighter Sculta source.
- The file ending in `-meshy.glb` is the unmodified Meshy result. The file hashes and measured results are in `results.json`.
- `meshy-uv.glb` removes the placeholder texture and retains Meshy’s coordinates.
- `smart-uv.glb` uses Patina’s smart unwrap on that mesh. Compare `TEXCOORD_0` in both files. Patina retains the incoming UVs in `TEXCOORD_1`.

## Reproduce the measurements

Run these commands in the extracted folder with Patina 1.0.0 on your path. The first two test each frozen layout. The third regenerates the smart layout.

```sh
patina eval meshy-uv.glb --uv-mode preserve --resolution 3072 --uv-padding 2 --strict --dry-run
patina eval smart-uv.glb --uv-mode preserve --resolution 3072 --uv-padding 2 --strict --dry-run
patina eval meshy-uv.glb --uv-mode smart --resolution 3072 --uv-padding 2 --strict --out rebuilt.glb
```

**Lido exception.** The first command stops on overlapping UVs. See the diagnostic below. Five of the six layouts pass strict validation.

Change the resolution on the preserve commands to 1024, 2048 or 4096 for the other grids. Meshy’s spacing stays fixed. Patina packed its layout with two pixels of padding at 3072. Each test counts triangles without a dedicated texel. Pixel centers have priority, and the nearest intersecting face can claim a remaining perimeter pixel. A finer grid can move centers off a thin face, so the count can sometimes rise.

Use Python 3 and NumPy 2 to compare geometric stretch and texel density. Add `--audit` with Shapely 2 installed to measure seams, islands and overlaps independently.

```sh
python3 uv_metrics.py meshy-uv.glb smart-uv.glb
```

A stretch ratio of 1 preserves a circle. The ratio is the larger singular value of the triangle’s surface-to-UV transform divided by the smaller. We weight percentiles and the share above 1.25 by 3D surface area. Density compares each triangle’s linear texel density with the model’s root-mean-square density. Atlas usage is the union of triangle interiors, excluding padding. Subtract `overlapArea` from `uvArea` to get the fraction used.

## Lido diagnostic

Meshy’s unmodified Lido layout has 30 pairs of triangles with intersecting UV interiors. Shared edges and vertices do not count. The excess area is about 0.000237% of the atlas. Changing a UV to fix this would change the study.

The Lido ZIP includes a read-only probe for both layouts. Run it on Linux with a C++23 compiler and nlohmann/json headers available on the compiler’s include path. The probe feeds the original coordinates, in draw order, into Patina’s UvRaster and counts triangles without a dedicated texel. The smart layout’s counts agree with strict validation at all four sizes. The probe does not produce a bake or make an overlapping layout valid.

```sh
python3 uv_metrics.py meshy-uv.glb smart-uv.glb --audit
python3 uv_probe.py
```

These results measure three models and one Meshy export per model. They describe UV layouts and sampling in Patina. Texture artistry and final shaded appearance are outside the test.
