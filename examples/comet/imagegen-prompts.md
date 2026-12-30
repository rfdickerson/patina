# Comet texture prompts

The built-in ImageGen tool generated the six textures below. The roof and concrete aggregate are opaque. The other four decals retain their transparent backgrounds. The bake uses these saved PNGs and the procedural [pavement marks](pavement.py) offline.

## runoff.png

photorealistic-natural

transparent weathering decal for a 3D game building, diffuse color with alpha

Generate an isolated strip of authentic aged rust and rain runoff from a corroding 1950s enamel gas station sign. ONLY the stain, suspended over real transparent alpha. A wide, shallow landscape texture, roughly 3 times as wide as tall. Orthographic, flush, no perspective, no lighting. A fragmented broken line of dark umber and burnt sienna corrosion chips about 8 percent from the top, with several uneven clusters of very fine VERTICAL dark rusty orange rain dribbles and translucent tan mineral stains flowing straight down from them. Some heavier flaky patches, some very long tapering hairline drips, fine dirty pores and satellite dots, natural gaps between clusters. Uneven scale with two small focal concentrations. Streaks fade to transparent at different lengths, most in the top third. Thin clear margin around all four edges. Transparent negative spaces throughout so the original painted surface will remain visible below. No background, no underlying wall or metal, no border, no metal plate, no bolts, no letters, no objects, no light effects or shadows, no opaque color fill, no checkerboard.

## roof.png

photorealistic-natural

game-ready albedo texture, landscape 5:4 ratio. Perfectly vertical top-down orthographic scan of a flat, old modified bitumen service garage roof, a crop of an 8.5 by 6.7 metre surface. Edge-to-edge surface material only. Parallel weathered charcoal gray tar paper strips of slightly different tones running horizontally, about seven strips visible. Narrow imperfect black lap seams, a few mismatched rectangular tar repair patches with troweled black edges, subtle dusty gray soiling and small faded irregular tide marks where water has dried out, fine fine aggregate texture. A few hairline fractures. Desaturated warm and cool midgray value variation. Realistic, flat shadowless diffuse albedo, high surface detail, restrained texture readable when reduced to 400 pixels. Fill the frame completely with roofing paper. No surroundings, pipes, metal elements, machinery, vents, gutters, roof edges, borders, watermarks, writing or graphics. No shadows, directional lighting, gradients or perspective.

## oil-drips.png

```text
Use case: photorealistic-natural
Asset type: RGBA color decal for a 3D service station, square orthographic scan looking straight down.
Primary request: Isolate the irregular motor oil stains left by the engine sump of parked cars leaking a little oil onto porous cement for many years. Show ONLY the absorbed grease marks on genuine transparent alpha. One loose off-center grouping of a few overlapping faded diffuse charcoal-brown oil patches with soft mottled, semi-transparent edges, several smaller nearly black rich umber more recent drips with jagged capillary edges overlaid on them, some separate satellite drips of differing sizes trailing away. Plenty of empty space between marks. The concentrated old patch should span about a third of the full image width, with a few legible coin-sized drops around it. Subtle granular pores in the stains. Natural understated realism, uneven opacity, like a photographic transfer.
Constraints: flat diffuse color, no shine or lighting, no shadows, no wet puddle, no paint splash or radiating splatter, no objects, no actual floor, lines, text, border, white, checkerboard or solid background. Leave a clear transparent margin on all sides.
```

## aggregate.png

```text
Use case: photorealistic-natural
Asset type: edge-to-edge opaque diffuse color texture for a 3D model of an old service station forecourt, landscape 5:4.
Primary request: Perfectly vertical orthographic top-down surface scan of unpainted warm light gray buff cast concrete outdoors, wide continuous uninterrupted expanse of well-used but cared-for concrete. Subtle mineral mottling at different scales, fine exposed sand and occasional tiny aggregate flecks, faint weather-worn broom finish and pale worn patches. A few very faint irregular fine hairline craze lines. Low contrast but detailed, slightly dusty, mostly light tones with delicate variation in color and value. Realistic physical material, even shadowless overcast diffuse albedo without any lighting gradient. Fill the entire frame uniformly.
Constraints: only the surface, with NO expansion joints, seams, slabs, geometric divisions, tile pattern, large cracks, heavy grime, greasy spots, stamped marks, tire tracks, objects, debris, writing, border or perspective.
```

## old-grease.png

```text
Use case: photorealistic-natural
Asset type: Square RGBA decal for a 3D gas station garage, straight down orthographic.
Primary request: Several concentrated, aged, dark gray-brown grease marks where cars repeatedly park. Isolate only the absorbed stains on transparent alpha. A loose staggered trail of three different clusters of irregular coin to palm sized drops scattered vertically down the middle of the frame with large gaps. Deep faded charcoal umber stains, worn away in places, porous and very softly feathered uneven edges with a few darker pinpoints. Overlap a few marks. A trace of one old greasy smudge dragged diagonally away. Restrained realistic photographic transfer for layering on a separate concrete surface.
Constraints: Keep most of the square transparent. True transparent background and transparent clear margins. No large puddle, no radial splash, no reflections or highlights, no dribbling liquid, no tire tracks, no background texture, floor, shadows, text or objects.
```

## seam-oxide.png

```text
Use case: photorealistic-natural
Asset type: RGBA game decal for the lower lip of an enameled metal garage shutter. A very wide, narrow 3:1 landscape image.
Primary request: a sparse broken trail of tiny irregular umber rust freckles on pure transparency. A few dark brown chipped flecks mixed into fine granular rust particles, tenuous rusty ochre crumbs of varying sizes grouped along a thin horizontal line that is interrupted by lots of wide empty gaps. Small localized groups of pepper-like spots grow upwards above the line a little here and there. Some larger dark pitted irregular chips on one side. Fine mostly horizontal shape with no symmetry, like corrosion where water sits in an old seam. Front-on flat scan. Only dark warm brown pixels and transparent pixels.
Constraints: genuine transparent background. No light colors, no pale patches, no painted or metal backing, no haze, no underlying surface, no background color. No drips, no straight edges, no text, border, shadow, lighting, objects or reflections. Keep all of the marks fully in frame with space all around.
```
