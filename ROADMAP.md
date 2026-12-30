# Patina product roadmap

Our goal is to make Patina and Sculta a practical alternative to Substance 3D Painter for procedural hard-surface assets. An artist should be able to define a finish once, inspect where it lands, and reuse it across robots, vehicles and machinery. An agent should be able to reproduce the same result through MCP from files in version control.

## Working today

Sculta can generate aligned high- and low-detail variants from a parametric model. Patina unwraps the low mesh, [projects high-poly normals](REFERENCE.md#bake-high-poly-normals-onto-a-low-poly-model), adds procedural relief, weathering and decals, and exports a textured GLB or compressed DDS maps. The artist currently defines the geometry variants and projection distance.

[Rook 12](examples/rook-12/README.md#bake-a-lighter-rook) is our reference asset. Its lighter build keeps all 212 named parts and 32 decals while reducing the triangle count from 55,336 to 28,072. The 1.0 reference bake projected normals onto 99.84% of covered texels at 2048². Inspect the [missed areas](docs/demos/rook-issues.png), especially around the tracks and wheel rims.

[Mesh map baking](REFERENCE.md#bake-mesh-maps) is available through the CLI and MCP. The six channels also work as individual recipe masks.

[Declarative game asset pipelines](REFERENCE.md#declarative-game-asset-pipelines) let agents and CI build named targets from a versioned JSON file. The [Relay example](examples/relay.pipeline.json) separates review and game packages. [Harbor Keeper](docs/demos/harbor-keeper-recipe.zip) pairs two finishes with the same aligned meshes. A failed target blocks delivery of the set.

[Harbor Keeper’s hydraulic lift](docs/index.html#joint) demonstrates a [geometry-aware material](REFERENCE.md#make-grease-follow-a-joint). A named proximity mask measures distance to the cuff and restricts the greased steel finish to the piston. Rebinding both Sculta meshes at five cuff positions kept the recipe identical. The bake reports show zero projection misses and no grease on neighboring parts.

## Patina 1.0 — reusable finishes driven by geometry

The [Rook mask study](examples/rook-12/README.md#inspect-composable-masks) verifies that the same recipe follows a revised hatch bevel. Compare the [smart materials](docs/demos/smart-materials.zip) on Rook and Peregrine and download either recipe to adapt it to a new model.

| Priority | Work | Acceptance check |
| --- | --- | --- |
| 1. Mesh maps (complete) | Expose curvature, cavity, world-space normals, position, ambient occlusion and material IDs as named inputs to recipes. Add per-map preview and export through CLI and MCP. | Verify convex and concave edges, orientation and ID boundaries on simple test meshes. Inspect the same channels on Rook’s atlas. |
| 2. Composable masks (complete) | Combine map inputs, part selectors and seeded noise with thresholds, inversion, blending and falloff. Let artists inspect each intermediate mask. | On Rook, expose steel on raised edges, collect dirt in recesses and settle dust on upward-facing panels. Change a panel bevel and rebake without editing the masks. |
| 3. Smart material library (complete) | [Twelve PBR presets](REFERENCE.md#smart-materials) cover paint, metals, rubber, wood, carbon fiber and leather. Agents can inspect the defaults and tune individual effects through masks. | Compare each preset on [Rook and Peregrine](docs/demos/smart-materials.zip). Verify identical texture pixels when replaying the same inputs through CLI and MCP on the same build. |

**1.0 release check.** At 2048² the [Rook](docs/demos/rook-chipped_enamel.webp) and [Peregrine](docs/demos/peregrine-chipped_enamel.webp) examples reproduced the same base color, ORM and normal PNGs byte for byte through the CLI and fresh MCP sessions. On an Intel Core Ultra 7 258V running Fedora Linux 45, the CLI runs with a 900px preview took 11.86 s and 293 MiB peak RSS for Rook and 8.78 s and 159 MiB for Peregrine. These are single runs of the enamel recipes. See the [replay check](scripts/verify_materials.py), [matching high and low meshes](examples/rook-12/README.md#projection-review) and [separate GLB benchmarks](docs/index.html#benchmarks).

## Following milestones

### Optional GPU baking experiment

[OpenCL ambient occlusion](REFERENCE.md#experimental-opencl-ambient-occlusion) accelerates ray tracing for mesh maps, exposure masks and painted AO. The standard build keeps the CPU path. On an Intel Core Ultra 7 258V with integrated Intel Arc graphics running Fedora Linux 45, AO accounted for 73–81% of CPU bake time on these four examples.

| 2048² bake | CPU | OpenCL | Speedup |
| --- | ---: | ---: | ---: |
| [Relay](examples/relay.json) | 7.82 s | 2.69 s | 2.90× |
| [Peregrine rescue](examples/rescue.json) | 7.79 s | 2.32 s | 3.36× |
| [Rook enamel](examples/materials/rook.json) | 10.62 s | 3.98 s | 2.67× |
| [Harbor Keeper high-to-low](docs/demos/harbor-keeper-recipe.zip) | 13.69 s | 5.22 s | 2.62× |

Each time is the median of three fresh CLI processes using the same Release binary with `PATINA_AO_BACKEND=cpu` or `opencl`. The [Relay command](REFERENCE.md#experimental-opencl-ambient-occlusion) includes startup and GLB output. The Sculta cases also include conversion. Harbor Keeper used matching parts and a 0.01 m cage. All GLBs matched the original CPU build byte for byte. Laptop timings varied between runs. At 256², Relay took about 0.19 s on either backend.

**Before wider rollout**, repeat the [parity test](tests/test_opencl.py) and measurements on additional drivers and Windows. Keep the CPU as the reference for release builds.

### Deeper Sculta integration

Pass variant relationships, stable part IDs, material assignments and optional custom projection cages from Sculta to Patina. Add thickness, bent normals and height maps for materials that need them.

**Acceptance check.** Rename a joint in Sculta and regenerate both variants. Resolve the material by stable ID and report missing matches or cage misses by part.

### Interactive artist preview

Add a Vulkan viewport with HDR lighting, live recipe edits, material isolation and views for individual maps and masks. Keep CPU baking available for unattended builds.

**Acceptance check.** An artist can adjust wear on an isolated Rook hatch, rotate the lighting, inspect the mask and save the recipe. Reopen it through MCP and compare the exported finish with the viewport under matching lighting.

## Longer-term exploration

Evaluate direct brush painting, tablet input, particle brushes and UDIM workflows with artists after the procedural workflow is proven. These are open directions without release commitments.
