# Club Campestre San José layout data

`source.geojson` and `source_layout.json` contain geometry derived from OpenStreetMap.
The mapped geometry and `corrections.json` are available under the
[Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/).
Map data © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright).
The local map edits in `mapping/edits/` change that data, traced over Esri World Imagery for OpenStreetMap, and are
available under the same licence.

The author route, trial boundary, center bunker and tee positions are preliminary
interpretations of public imagery and published yardages. They require on-site
verification before use as a faithful course survey.

## Elevation

The course's own elevation comes from INEGI 1.5 m digital terrain model tiles
F12B44F3 and F12B44F4. Fuente: INEGI, used under INEGI's
[Terms of Free Use](https://www.inegi.org.mx/inegi/terminos.html). The land
beyond them comes from the Copernicus DEM GLO-30: produced using Copernicus
WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018
provided under COPERNICUS by the European Union and ESA; all rights reserved.
Neither elevation file is stored in this repository: `prepare_course_site.py`
downloads them into the course's source folder. The seabed is an estimate.
