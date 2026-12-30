# Patina product roadmap

Our goal is to make Patina and Sculta a practical alternative to Substance 3D Painter for procedural hard-surface assets. An artist should be able to define a finish once, inspect where it lands, and reuse it across robots, vehicles and machinery. An agent should be able to reproduce the same result through MCP from files in version control.

## Working today

Sculta can generate aligned high- and low-detail variants from a parametric model. Patina unwraps the low mesh, [projects high-poly normals](README.md#bake-high-poly-normals-onto-a-low-poly-model), adds procedural relief, weathering and decals, and exports a textured GLB or compressed DDS maps. The artist currently defines the geometry variants and projection distance.

[Rook 12](examples/rook-12/README.md#bake-a-lighter-rook) is our reference asset. Its lighter build keeps all 212 named parts and 32 decals while reducing the triangle count from 55,336 to 28,072. The 2048² reference bake projected normals onto 99.71% of covered texels. Inspect missed areas as well as the percentage, especially around the claw and closely spaced track links.

[Mesh map baking](README.md#bake-mesh-maps) is available through the CLI and MCP. The six channels also work as individual recipe masks.

## Next milestone — reusable finishes driven by geometry

The [Rook mask study](examples/rook-12/README.md#inspect-composable-masks) verifies that the same recipe follows a revised hatch bevel. The smart material library is next.

| Priority | Work | Acceptance check |
| --- | --- | --- |
| 1. Mesh maps (complete) | Expose curvature, cavity, world-space normals, position, ambient occlusion and material IDs as named inputs to recipes. Add per-map preview and export through CLI and MCP. | Verify convex and concave edges, orientation and ID boundaries on simple test meshes. Inspect the same channels on Rook’s atlas. |
| 2. Composable masks (complete) | Combine map inputs, part selectors and seeded noise with thresholds, inversion, blending and falloff. Let artists inspect each intermediate mask. | On Rook, expose steel on raised edges, collect dirt in recesses and settle dust on upward-facing panels. Change a panel bevel and rebake without editing the masks. |
| 3. Smart material library | Package layered PBR recipes with adjustable scale, color, wear and seed. Start with chipped enamel, oxidized aluminum, greased steel and muddy rubber. | Apply the same enamel preset to Rook and [Peregrine](README.md#see-the-peregrine-rescue-finish) with only selection and parameter changes. Verify identical texture pixels when replaying the same inputs through CLI and MCP on the same build. |

**Release check.** Rebuild both examples from saved sources in a fresh session. Compare the low-poly result with the high-detail reference under matching lighting. Check silhouettes, seams, decal coverage and projection misses. Keep existing recipes working and record bake time and peak memory alongside visual results.

## Following milestones

### Deeper Sculta integration

Pass variant relationships, stable part IDs, material assignments and optional custom projection cages from Sculta to Patina. Use named geometry to drive proximity masks, such as grease around a hydraulic joint. Add thickness, bent normals and height maps for materials that need them.

**Acceptance check.** Move a joint in Sculta and regenerate both variants. The grease should follow the joint, neighboring parts should remain clean, and the bake report should identify missing matches or cage misses by part.

### Interactive artist preview

Add a Vulkan viewport with HDR lighting, live recipe edits, material isolation and views for individual maps and masks. Keep CPU baking available for unattended builds.

**Acceptance check.** An artist can adjust wear on an isolated Rook hatch, rotate the lighting, inspect the mask and save the recipe. Reopen it through MCP and compare the exported finish with the viewport under matching lighting.

## Longer-term exploration

Evaluate direct brush painting, tablet input, particle brushes and UDIM workflows with artists after the procedural workflow is proven. These are open directions without release commitments.
