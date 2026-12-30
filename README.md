# Patina 1.0.0

Patina turns a GLB or Sculta model into a game-ready PBR asset. Describe the finish in Codex or Claude Code. Patina unwraps the mesh, applies materials and decals, and bakes the textures locally.

Import the textured GLB directly or export **BC7 and BC5 DDS textures with full mipmap chains**. Patina bakes tangent-space normal maps and ray-traced ambient occlusion (AO). It also packs occlusion, roughness and metalness into a single ORM texture.

[Interactive demo](https://rfdickerson.github.io/patina/) · [Download](https://github.com/rfdickerson/patina/releases/latest) · [Technical reference](REFERENCE.md)

![Peregrine spacecraft with blue and orange rescue paint](docs/peregrine-finish.png)

## Install in Codex or Claude Code

Open your project in either client and paste this prompt.

> Follow https://raw.githubusercontent.com/rfdickerson/patina/main/docs/agent-setup.md to install Patina MCP for this project.

The setup helper uses Python 3.11+ and a prebuilt runtime for Linux x64 or Windows x64. Start a new session and check `/mcp`. With an untextured `prop.glb` in your project, try this prompt.

> Give prop.glb a worn blue enamel finish. Show me a before-and-after preview, then export the textured GLB and recipe to a new folder.

[Manual installation](RUNTIME.md) · [Agent guide](AGENT_GUIDE.md)

## Model in Sculta, texture in Patina

Harbor Keeper’s Sculta model names its lens rim `objective_rim`. The finish picks that part by name.

```text
paint glint part=objective_rim color=#6791AB
```

Reshape the rim in Sculta and rebake with the same recipe while the name stays the same. [See the model and finish together](https://rfdickerson.github.io/patina/#sculta).

## First CLI bake

With the extracted runtime on your PATH, run this from the repository root.

```sh
patina bake examples/relay.glb --recipe examples/relay.json --dds --mesh-maps --out out/relay
```

Open `out/relay/preview.png` or import `out/relay/model.glb` into your engine. The GLB embeds PNGs. The `--dds` flag writes compressed textures alongside it, and `--mesh-maps` adds separate PNGs for AO, curvature, cavity, world normals, position and material IDs. Use a fresh output path for each bake. [Build from source on Linux](REFERENCE.md#build-on-linux) or [Windows](REFERENCE.md#build-on-windows).

## Explore the demos

- [Game-ready exports](https://rfdickerson.github.io/patina/#harbor-keeper) with a downloadable GLB, an AO preview and a command for baking DDS textures
- [Six finishes](https://rfdickerson.github.io/patina/#finishes) on one robot
- [UV mapping](https://rfdickerson.github.io/patina/#uv) with stretch and atlas views
- [Decals and relief](https://rfdickerson.github.io/patina/#decals) with weathering and ambient occlusion
- [Normal maps](https://rfdickerson.github.io/patina/#normals) on a low-poly model

Patina’s software is [MIT licensed](LICENSE). See separate [terms for example assets](ASSETS.md).
