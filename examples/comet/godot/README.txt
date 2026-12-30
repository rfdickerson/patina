Comet Motor Service  /  Sculta + Patina  /  Godot 4.8 desktop

Open project.godot, let the textures import, then run the project with F6
from Forecourt.tscn or F5 from anywhere in the project.

Drag the divider across the station to compare the enamel with rust and dirt.
C shows clean paint, W shows weathering and Space restores the split view.
The comparison works in every view.

1   Entire forecourt
2   Open service bay
3   Inside the workshop
4   Closed bay glazing
5   Workbench and tool board
6   Concrete apron and oil stains outside the service bays
7   Oil and concrete close-up at bay 02

Drag away from the divider to orbit. Right-drag or middle-drag to pan. Scroll to zoom.
Press R or double-click to return to the forecourt.

The lights, camera and studio floor live in Forecourt.tscn. To use the
station alone, copy Station/model.glb into a Godot project. It embeds
the color, normal and ORM textures and emission factors. For Patina's desktop mip chains
keep the Station directory together, including its import settings and
all four DDS files.

Building this template from source? Bake examples/comet/comet.sculta with
examples/comet/finish.json and --godot --lightmap-uv 0 --dds. Put model.glb,
the four .dds files and patina_import.gd in Station/ next to this file.
The template includes the import settings for the desktop DDS maps.
For the comparison, also put clean.base.dds, clean.normal.dds and
clean.orm.dds in Station/. Bake those from showroom.txt plus clean.txt
with the same source and atlas settings. The Comet guide has the commands.
For the extra surface detail in the workshop tour, include the matching
rust.mask.png from Patina in Station/ before importing. The Godot shader
uses it to place finer chips on nearby weathered paint.

For detailed concrete and oil in the comparison, copy finish.json,
aggregate.png, oil-drips.png and old-grease.png from examples/comet into
Station/ before importing. Press 6 and W to inspect the apron.
