# Training range data

This plugin holds the base game's Training map: the practice range of Club Campestre San José with its putting green,
and the holes beside it as scenery. The base game cooks it; it is not a course and is not listed under **Courses**.

- **Layout.** The range, its tee, rough, bunkers and putting green are mapped in
  `Assets/Data/CourseDesign/CampestreSanJose/mapping/edits/range.osc`. They and the surrounding holes are derived from OpenStreetMap
  data, © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), under the
  [Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/). The derived layout is in
  `Assets/Data/CourseDesign/TrainingRange/` under the same licence.
- **Elevation.** Ground heights on and around the range come from two INEGI 1.5 m digital terrain model tiles,
  F12B44F3 and F12B44F4. Fuente: INEGI. Used under INEGI's
  [Terms of Free Use](https://www.inegi.org.mx/inegi/terminos.html). The putting green and the tee are levelled from
  the survey's slopes (`ground_levelling.py`), so they are not surveyed heights.
- **Surrounding elevation.** The land beyond those tiles, out to about 20 km, comes from the Copernicus DEM GLO-30:
  produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided
  under COPERNICUS by the European Union and ESA; all rights reserved. It is corrected toward the INEGI heights near
  the range.
- **Seabed.** Both elevation sources record the sea's surface. The seabed under the ocean is an estimate: it falls
  one metre in fifteen from the shore, to at most 40 m.
- **Ocean materials.** `Content/Water` holds the game's own copies of the Campestre course's ocean materials, so the
  base game never needs that download.
- **Hitting area.** `Content/Turf/Textures/T_TrainingRange_Tee*` are made by `PrepareTeeScans.py` in the `OpenGolfSavanna`
  plugin from the 2K JPG maps of [Grass004 by ambientCG](https://ambientcg.com/view?id=Grass004) (archive SHA-256
  `d7d3f08e8bb1e59aed0c3dbb85ea0b46d5308481f89b6a3fd62c0ec9e862245b`),
  [Withered Grass by Poly Haven](https://polyhaven.com/a/withered_grass) and
  [Farm Soil by Poly Haven](https://polyhaven.com/a/farm_soil). All three are CC0 1.0 Universal (the full text is in that
  plugin's `LICENSES/CC0-1.0.txt`). They are pinned in its `FetchAmbientCG.py` and `FetchPolyHaven.py`.

The ocean, its waves and its shore foam are drawn by Unreal Engine's Water plugin. The map uses the project's own
surface materials, ball, cup, flag and golf bag, which keep the project's licence, and the shared materials,
trees and tee markers of the base game's `OpenGolfSavanna` plugin (see its `NOTICE.md`).
