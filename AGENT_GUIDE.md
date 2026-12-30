# Patina for game development agents

Patina is a local CPU texture baker. The host agent interprets a brief, edits a recipe and reviews rendered images. Patina computes UVs, masks, material maps and output files. No model service or API key is needed to run the baker.

## Connect

Build from [source](README.md#build-on-linux) or unpack a binary package. In the client, use the absolute path to the Patina executable, stdio transport and arguments `["mcp","--root","/absolute/path/to/workspace"]`. For these examples set the root to the directory containing `examples/`. Keep outputs under the same root. Start a fresh server after upgrading.

From a Linux source checkout with Python 3.11+, verify the generated server configuration without editing your client.

```bash
python3 register_mcp.py --check
```

For Codex with a locally built Linux binary, register from the repository root.

```bash
codex mcp add patina -- "$PWD/build/patina/patina" mcp --root "$PWD"
```

## Give your agent a brief

> Use Patina MCP to inspect examples/relay.glb. Load examples/relay.json. Show the exposed metal mask and the shaded station. Increase the amount of ground dirt while keeping the tower windows clean. Compare with the previous finish. Bake a 2K GLB, mesh maps and DDS files under a new output directory. Report warnings and paths.

The server also advertises the `game-asset` prompt. Pass `brief` and optionally `part`. Use `inspect` with a help topic or read `patina://spec/schema` to discover recipe fields.

## A reproducible tool sequence

Use one server session. Each row gives an MCP tool and its JSON arguments. Pick a fresh output path for each bake.

| Tool | Arguments |
| --- | --- |
| `inspect` | `{"source":"examples/relay.glb","features":true}` |
| `eval` | `{"recipe_file":"examples/relay.json","resolution":512,"strict":true,"preview":true}` |
| `tx` | `{"action":"checkpoint","tag":"original"}` |
| `eval` | `{"code":"set ground mask_range=[3,0.22]","mask_view":"soot","preview":true,"dry_run":true}` |
| `eval` | `{"code":"set ground mask_range=[3,0.22]","compare":"previous","preview":true,"strict":true}` |
| `preview` | `{"channel":"issues","view":"quad"}` |
| `bake` | `{"resolution":2048,"mesh_maps":true,"dds":true,"view":"iso","out":"out/relay-v1"}` |

Read `atlas.namedMaskTexels` to check each intermediate and `atlas.maskTexels` for actual layer coverage after selectors and overrides. Inspect the preview, decal coverage, undersampled details and projection misses where applicable. A zero count can mean a threshold excludes the entire surface. To recover use `tx` with `{"action":"rollback","tag":"original"}`. Rollback leaves published files alone.

## Choose an asset

- **Buildings** — [Northline 04](examples/relay.txt) combines ground height and local occlusion with noise. The [GLB](examples/relay.glb) and [JSON](examples/relay.json) run without Sculta.
- **Spaceships** — Load `examples/peregrine.glb` and `examples/rescue.json`. Check markings across engine seams, then inspect roughness under grazing light.
- **Robots** — Follow [Rook 12](examples/rook-12/README.md). Use shared part paths for high-to-low projection and inspect contact zones around the tracks and claw.

## Hand off to the engine

Use the exported GLB's UVs and tangents. Base color is sRGB. ORM uses linear red for occlusion, green for roughness and blue for metallic. Tangent-space normals use glTF +Y. DDS files include mipmaps. Keep the recipe, its artwork, the original untextured geometry and any high source and projection settings together. A GLB with baked textures cannot be used as Patina's input. Rebind geometry with `eval` and `rebind=true` to retain an active recipe.

The compact profile supports `eval` and `export` for individual products. Use the full server for the complete `bake` package and manifest.
