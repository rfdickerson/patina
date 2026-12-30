# Field Notes

A reporter in Genova has two frames of film left and a ferry to catch. These three studies show the same geometry twice, first in matte grey and then with its Patina finish. Each comparison keeps the camera, lights and framing fixed.

[Open the interactive comparisons and Patina code](../../docs/index.html#field-notes) to inspect the finishes. The downloadable GLBs use 2K textures. Each ZIP includes the greyscale mesh, Sculta source and recipe at the original render resolution.

## 01 · Vera 66

![Twin-lens reflex camera in greyscale, then with blue optics, leatherette and nickel trim](camera/pair.webp)

[Compare Vera 66](../../docs/index.html#vera) · [Meshy and Patina UV maps](../../docs/index.html#uv-vera) · [Sculta model](camera/camera.sculta) · [Full Patina commands](camera/finish.txt)

The raised letters, knurled rings and crank are geometry. Two paint layers give the coated glass a blue reflection and darken just the pupils. The dial number is a decal.

```text
paint fluorite material=Optic color=#153C52 metallic=.63 roughness=.085
paint pupils part=pupil color=#050D1D metallic=.43 roughness=.048
decal counter part=index_face axis=-x kind=text text="08" size_m=[.008,.0053] color=#140D0B
```

## 02 · Linea

![Portable typewriter in greyscale, then in red lacquer with ivory keys and a typed sheet](typewriter/pair.webp)

[Compare Linea](../../docs/index.html#linea) · [Meshy and Patina UV maps](../../docs/index.html#uv-linea) · [Sculta model](typewriter/typewriter.sculta) · [Full Patina commands](typewriter/finish.txt)

One overhead decal spans the letter keys in each row. The spacing between characters matches the key pitch. The note projects onto the curved page from the front.

```text
decal upper_case part=qwerty kind=text axis=y angle=180 text="Q  W  E  R  T  Y  U  I  O  P  /" size_m=[.196333,.00745] color=#202127 thickness=.159
decal dispatch part=manuscript kind=text axis=-z center=[.501,.329] text="THE LAST FERRY LEAVES AT SIX." color=#26282B size_m=[.1624,.0073] thickness=.151 roughness=.79
```

## 03 · Lido 125

![Scooter and luggage in greyscale, then with turquoise enamel, whitewalls and leather](scooter/pair.webp)

[Compare Lido 125](../../docs/index.html#lido) · [Meshy and Patina UV maps](../../docs/index.html#uv-lido) · [Sculta model](scooter/scooter.sculta) · [Full Patina commands](scooter/finish.txt)

Multiplying a curvature mask by noise breaks the wear into separate chips. The final paint layer here applies only to the turquoise enamel. In the full recipe a second mask uses height to concentrate road dust near the tires.

```text
mask fleck op=noise seed=707 threshold=.633 falloff=.125 scale_m=.022
mask lip op=curvature mask_range=[.095,.42]
mask chip op=multiply a=lip b=fleck
paint nicks material=Lagoon use_mask=chip color=#93745C roughness=.58 metallic=.53 opacity=.9
```

## Rebuild a study

Install Sculta 0.6 and build Patina. From the repository root, use a fresh output directory for each run. Replace `camera` with `typewriter` or `scooter` to use the other models.

```bash
model=camera
src=examples/field-notes/$model
dest=out/study-$model
mkdir -p "$dest"
./build/patina/patina eval "$src/$model.sculta" --code "$(cat "$src/finish.txt")" --strict \
    --out "$dest/model.glb" --out "$dest/finish.json" --out "$dest/model.base.png" \
    --out "$dest/model.orm.png" --out "$dest/model.normal.png"
```

Each GLB embeds its own sRGB base color, linear occlusion/roughness/metallic and tangent-space +Y normal maps. Keep its baked UVs. The meshes are static. Use the original Sculta scene to change shapes or reapply the commands. Values with the `_m` suffix use metres, while the Sculta dimensions are in millimetres.

For the paired renders, [studio.py](studio.py) imports the textured GLB into Blender 5.3. The first pass overrides all materials with matte clay, including the printed details and normal maps. The second pass restores the embedded materials.

```bash
blender -b --factory-startup --python-exit-code 1 -P examples/field-notes/studio.py -- \
    "$dest/model.glb" "$dest/view" --width 1400 --samples 10 --eye -.56 1 .375 --fill .866
```

| Model | Texture size | Camera direction in Sculta coordinates | Frame fill |
| --- | ---: | --- | ---: |
| Vera 66 | 2048 × 2048 | `-.56 1 .375` | .866 |
| Linea | 3072 × 3072 | `.48 1 .78` | .874 |
| Lido 125 | 4096 × 4096 | `1 1.075 .371` | .873 |
