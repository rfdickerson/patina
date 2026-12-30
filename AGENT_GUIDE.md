# Patina for game development agents

Patina is a local CPU texture baker. The host agent interprets a brief, edits a recipe and reviews rendered images. Patina computes UVs, masks, material maps and output files. No model service or API key is needed to run the baker.

## Connect

Build from [source](REFERENCE.md#build-on-linux) or extract the full ZIP to use the examples below. The [runtime ZIP](RUNTIME.md) is for projects with their own inputs. Use the [registration helper](REFERENCE.md#connect-an-mcp-client) with Python 3.11+ or choose a native CLI command below. Run it in the project you want Patina to access.

The offline site has [Codex setup with the Python helper](docs/index.html#start) and [manual setup for Codex and Claude Code](docs/index.html#cli). Choose the commands for your operating system and installation.

**Linux source checkout**

```bash
codex mcp add patina -- "$PWD/build/patina/patina" mcp --root "$PWD"
```

```bash
claude mcp add --transport stdio --scope local patina -- "$PWD/build/patina/patina" mcp --root "$PWD"
```

**Windows source checkout in PowerShell**

```powershell
codex mcp add patina -- "$PWD\build\patina\patina.exe" mcp --root "$PWD"
```

```powershell
claude mcp add --transport stdio --scope local patina -- "$PWD\build\patina\patina.exe" mcp --root "$PWD"
```

For an extracted ZIP, use the absolute path of the executable at its top level. Keep the project directory as the root. On either platform, add `--compact` after the root to use the [six-tool profile](REFERENCE.md#choose-an-agent-interface).

### Verify the connection

Start a fresh session in the project and check `/mcp`. Ask the agent to call Patina’s `inspect` with `{"topic":"quickstart"}`. Look for the `pipeline` topic and the `build` tool. A missing tool can mean an older binary or a cached tool list. Run `patina --version` using the exact executable in the client settings. Restart the server after changing it.

- **[Codex](https://developers.openai.com/codex/mcp/)** stores the CLI registration in the user configuration. Inspect it with `codex mcp get patina`. If you prefer project scope, place the generated TOML section in that project's `.codex/config.toml` and open the trusted project. For long bakes, set `tool_timeout_sec = 600` under `[mcp_servers.patina]`. The helper includes this when creating a new entry.
- **[Claude Code](https://code.claude.com/docs/en/mcp)** stores a local registration privately for the chosen project. Run `claude mcp get patina` there and look for a connected status. To use one session without installing, run `claude --mcp-config ./build/patina/patina-mcp.json` from the checkout. Claude Code measures its optional per-server `timeout` in milliseconds. A value of `600000` gives a call ten minutes.
- **Wrong file or folder** — use a path relative to the server's configured root, even when the current client folder differs. Check the old entry before replacing it. To remove an obsolete registration, use `codex mcp remove patina` or `claude mcp remove --scope local patina` for the corresponding scope.
- **Interrupted bake** — check the output directory for `manifest.json` or the pipeline’s `build.json` before retrying. Inspect the server process or client task if it is still busy. Pick a fresh output directory for a retry.

## Give your agent a brief

Try this first with either client and either profile. It needs only the full ZIP or checkout.

> Use Patina MCP to inspect the skin of examples/service-panel.glb. Apply chipped enamel to that part. Show a 512-pixel top preview compared with the source and report any warnings. Keep this in memory.

For a complete package from the active session, use the full profile.

> Use Patina MCP to inspect examples/relay.glb. Load examples/relay.json. Show the exposed metal mask and the shaded station. Increase the amount of ground dirt while keeping the tower windows clean. Compare with the previous finish. Bake a 2K GLB, mesh maps and DDS files under a new output directory. Report warnings and paths.

The server also advertises the `game-asset` prompt. Pass `brief` and optionally `part`. Use `inspect` with a help topic or read `patina://spec/schema` to discover recipe fields.

## Build a pipeline

Use `build` in either MCP profile to run a [declarative pipeline](REFERENCE.md#declarative-game-asset-pipelines) from disk. Save any edits you want to keep in the referenced recipe or the pipeline's `code`. Builds leave the active model, recipe and undo history intact.

| Step | MCP tool | Arguments |
| --- | --- | --- |
| Discover the format | `inspect` | `{"topic":"pipeline"}` |
| Check the game target in memory | `build` | `{"pipeline_file":"examples/relay.pipeline.json","target":"game","dry_run":true}` |
| Publish both targets | `build` | `{"pipeline_file":"examples/relay.pipeline.json","out":"out/relay-build"}` |

Pass `pipeline_file` and `out` relative to the MCP root. Keep all inputs under that root. Review each target's triangle count, map flags, `lint` and `files` in the dry run. If a check fails, fix the named target and retry it before building the set. Use `out/relay-build/build.json` to confirm completion and `out/relay-build/game/manifest.json` for detailed diagnostics.

Read `target`, `check`, `actual` and `expected` from a failed check. For `max_projection_miss`, inspect the reported `part` in the issues view and check mesh alignment and cage distance. For `max_warnings`, read the returned `lint` entries. Keep the requested thresholds when repairing the inputs.

## Recover a failed bake

To try the rescue finish with Sculta installed, extract the [HK-08 recipe ZIP](docs/demos/hk-08-recipe.zip) under your workspace root and give your agent this brief in the extracted folder.

> Load game.sculta and original.json through Patina MCP. Apply rescue.txt and check the orange enamel and HK-08 plate in a preview. Bake at 2K using keeper.sculta as the high source. Match parts and require zero misses. Start with a 1 mm cage to reproduce the failure. Inspect the issues view, adjust the cage and retry with the same zero-miss limit. Report the final miss count and the paths to the GLB and both maps.

## Reuse a material

Call `inspect` with `{"topic":"materials"}` or read `patina://spec/materials`. The `presets` object gives the exact names and defaults available on the connected server. Pick a [smart material](REFERENCE.md#smart-materials) by the effect you want. For example, use `aged_brass` for blue-green deposits in recesses or `heat_tinted_titanium` for heat bands along an exhaust.

To try two finishes on one shell, start with the Peregrine recipe. Pass this to `eval`.

```json
{"source":"examples/peregrine.glb","recipe_file":"examples/materials/peregrine.json","resolution":512,"preview":true,"view":"low-iso"}
```

Switch the shell to aged brass and compare it with the enamel in the same view. The `color=null` edit removes the orange pigment override.

```json
{"code":"set shell preset=aged_brass color=null verdigris=.72","compare":"previous","preview":true,"view":"low-iso"}
```

Tune just the corrosion with `set shell verdigris=.4`. To transfer the finish to another model, inspect its material names, then copy the preset and effect strengths to the new selector. Adjust `scale_m` for the size of the pattern and `width_m` for worn edges. For example, [Rook](docs/demos/rook-aged_brass.json) and [Peregrine](docs/demos/peregrine-aged_brass.json) use different scales with the same preset. On a masked layer the preset keeps the underlying scale, width, axis and seed.

## Keep grease on a moving piston

With Sculta installed, pass this to `eval` to [anchor the grease to the cuff](REFERENCE.md#make-grease-follow-a-joint).

```json
{"source":"examples/harbor-keeper/keeper.sculta","code":"mask contact op=proximity path=Keeper/Lift/lift_piston near_path=Keeper/Lift/lift_cuff mask_range=[.042,.004]\npaint oil all=true use_mask=contact preset=greased_steel color=#402213 roughness=.17","part":"lift_*","mask_view":"contact","preview":true}
```

Check that `atlas.proximity.contact.byPart` lists only `Keeper/Lift/lift_piston` and `texels` is positive. In compact mode, call `inspect(lint=true)` for this report. Use `eval` with `{"part":"lift_*","preview":true}` to inspect the shaded joint. After moving the cuff in Sculta, repeat the mask check with `eval` and `{"rebind":true,"part":"lift_*","mask_view":"contact","preview":true}`. The original recipe stays active.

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

- **Buildings** — [Comet Motor Service](examples/comet/README.md) demonstrates chipped enamel, corrosion around steel fittings, patched roofing and oil on the apron. Load `examples/comet/comet.sculta` and `examples/comet/finish.json`. Try `view="rear-iso"` and `mask_view="rust"`. For Godot use `godot=true` and `lightmap_uv=0`.
- **First bake** — [Northline 04](examples/relay.txt) combines ground height and local occlusion with noise. The [GLB](examples/relay.glb) and [JSON](examples/relay.json) run without Sculta.
- **Spaceships** — Load `examples/peregrine.glb` and `examples/rescue.json`. Check markings across engine seams, then inspect roughness under grazing light.
- **Robots** — [Harbor Keeper](examples/harbor-keeper/README.md) projects 121,448 triangles onto 23,796 and exports normals and displacement. Compare both meshes with `channel="wireframe"`. For a projection with misses, follow [Rook 12](examples/rook-12/README.md) and inspect contact zones around the tracks and claw.

## Hand off to the engine

For [Godot 4](REFERENCE.md#export-to-godot-4), pass `godot=true` on each export or bake. Inspect `godot.uvLayouts` and `missingLightmapParts`. Use `lightmap_uv` to require a source UV index. The GLB requests linear mip filtering. For custom mipmaps, use `bake` with both `godot=true` and `dds=true`, then assign the bundled `patina_import.gd` as the GLB's Import Script and reimport in Godot.

For normal transfer, review `atlas.projection.byPart` and `unmatchedParts`. In the issues view, magenta marks misses and cyan marks hits on a different path. Use `max_projection_miss` to enforce a per-part fraction when the project has a budget. A value of 1 clears the limit.

Use the exported GLB's UVs and tangents. Base color is sRGB. ORM uses linear red for occlusion, green for roughness and blue for metallic. Tangent-space normals use glTF +Y. DDS files include mipmaps. Keep the recipe, its artwork, the original untextured geometry and any high source and projection settings together. A GLB with baked textures cannot be used as Patina's input. Rebind geometry with `eval` and `rebind=true` to retain an active recipe.

With `high_source`, include the separate 16-bit `displacement.png` and `atlas.displacement` scale. Signed metres equal `(code - zeroCode) * metersPerCode`. The GLB already embeds the normal map. The compact profile supports `eval` and `export` for individual products such as `game.displacement.png`. Use `build` for complete packages in either profile or `bake` on the full server to package the active session.
