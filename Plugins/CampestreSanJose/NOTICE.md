# Club Campestre San José course data

This plugin is a downloadable 18-hole course. It is cooked into its own course pack and is not part of the base
game.

- **Layout.** Course outlines are derived from OpenStreetMap data,
  © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), under the
  [Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/). The derived layout and the author
  corrections are in `Assets/Data/CourseDesign/CampestreSanJose/` under the same licence.
- **Estimated surfaces.** OpenStreetMap does not yet map the greens of holes 1 and 2 or the fairway of hole 5. Until it
  does, they are estimates in the author corrections (`features`): each green an ellipse from the published green
  depth with the course's median green area, the fairway a band along the hole with the course's median fairway start
  and width. No imagery was traced for them.
- **Holes.** Par, tee yardages, back tees and green positions follow the club's published scorecard and hole data;
  the forward tees are placed along each hole by their yardage.
- **Course elevation.** Ground heights on and around the course come from two INEGI 1.5 m digital terrain model tiles,
  F12B44F3 and F12B44F4. Fuente: INEGI. Used under INEGI's
  [Terms of Free Use](https://www.inegi.org.mx/inegi/terminos.html). The practice range's putting green and tee are
  levelled from the survey's slopes (`ground_levelling.py`), so they are not surveyed heights.
- **Surrounding elevation.** The land beyond those tiles, out to about 20 km, comes from the Copernicus DEM GLO-30:
  produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided
  under COPERNICUS by the European Union and ESA; all rights reserved. It is corrected toward the INEGI heights near
  the course.
- **Seabed.** Both elevation sources record the sea's surface. The seabed under the ocean is an estimate: it falls
  one metre in fifteen from the shore, to at most 40 m.

The ocean, its waves and its shore foam are drawn by Unreal Engine's Water plugin. The course uses the project's own
surface materials, ball, cup and flag, which keep the project's licence, and the shared materials of the base game's
`OpenGolfSavanna` plugin.
