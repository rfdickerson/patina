# Patina smart materials

Extract `smart-materials.zip` and run these examples from the extracted folder with Patina on your path. The Peregrine spacecraft uses a GLB. Rook 12 also needs the Sculta CLI.

```sh
patina preview peregrine.glb --recipe peregrine-aged_brass.json --view low-iso --out brass.png
patina preview rook-12.sculta --recipe rook-weathered_wood.json --view low-iso --out wood.png
```

Each model has a 2K recipe for every preset. The `shell` layer selects the main panels. The other layers and markings stay with the model. To produce a game asset, choose a fresh output folder.

```sh
patina bake peregrine.glb --recipe peregrine-carbon_fiber.json --out carbon-ship
```

## Try an edit through MCP

Start a session rooted in the extracted folder. Pass each request to Patina's `eval` tool in order.

```json
{"source":"peregrine.glb","recipe_file":"peregrine-chipped_enamel.json","preview":true,"view":"low-iso"}
```

```json
{"code":"set shell preset=aged_brass color=null verdigris=.72","compare":"previous","preview":true,"view":"low-iso"}
```

## Reuse a finish

Use `patina inspect --topic materials` to discover the installed presets. The archive's `presets.json` is a snapshot of their defaults. For a new model, choose a matching selector and use the preset name on a paint layer. For instance, apply `paint trim part=handle preset=worn_leather leather=.85` to a part named `handle`.

Adjust `scale_m` and `width_m` in metres to fit the object. Set `axis` to orient the pattern and `seed` to repeat it. On masked layers, set these properties on the underlying surface. Remove a previous color override with `color=null` when switching to the new pigment.
