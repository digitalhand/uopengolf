# Course design

How courses are made for this game. Start with the [Course Designer](course_designer.md): it builds a playable course
from public elevation and map data, and packages it as a download.

| Guide | What it covers |
| --- | --- |
| [Course Designer](course_designer.md) | The whole path: site recipe, download, review, build, correct, package and publish |
| [Map building standard](map_building_standard.md) | The rules every course map follows: fringes, clearances, tee sets, turf, blades |
| [Course turf recipe](../CourseTurf.md) | How the turf looks, and how to put it on a course |
| [Course vegetation](course_vegetation.md) | Trees, undergrowth and tree collision, placed by hand |
| [Club Campestre San José](campestre_san_jose.md) | The Campestre course: its map edits, recipe and state |
| [Training range](training_range.md) | The Training map, built from Campestre's practice range |
| [Hunter Ranch turf](course_turf_hunter_ranch.md) | How the first full course got its turf, with measurements |
| [Manual QGIS and Blender workflow](manual_qgis_blender_workflow.md) | Archived: finding source data, scorecards and coordinates by hand |

## Coordinates

Map outlines, tee positions and author corrections are in local metres east and north. In Unreal, X points east, Y points
south and Z up, in centimetres: `(100 × east, −100 × north, 100 × height)` from the course origin. Elevation rows run
north to south, starting at the northernmost sample centre. The Training range is the exception: its map projection is
turned so that its target line is +X.

Check a new course by standing on a known tee, facing the green, and comparing a landmark on each side with an aerial
photo. On Hunter Ranch hole 1 the creek is on the right and the lobed fairway bunker on the left. A mirrored course still
measures the same yardages.

## What makes a course look and play right

- **Ground shape.** Elevation data captures the landforms. Greens, collars and bunker edges need a close look, because
  small contour errors change every putt.
- **Agreement.** The edge you see must be the edge the ball plays. Here one outline drives the ground mesh, the turf field
  and the physical surface.
- **Continuity.** Neighbouring surfaces share their edges. Overlapping meshes flicker and collide twice.
- **Order of work.** Get outlines, tees and greens right before trees, and trees before small props.
- **Honesty.** Record what is surveyed, what is traced and what is an estimate, in the course's `NOTICE.md`.

## Other tools, for reference

Looked at on 13 November 2026 while choosing how to build courses. None is used here, and none was tested with this game.

| Tool | What it is |
| --- | --- |
| [Open Platform Course Designer](https://zerosandonesgcd.com/open-platform-course-designer/) | A Blender add-on and workflow for golf surfaces. Its licence and supported versions were not established |
| [TGC Designer Tools](https://github.com/chadrockey/TGC-Designer-Tools) | Apache-2.0 LiDAR preparation for The Golf Club 2019 |
| [GolfForge](https://github.com/GolfForge/golfforge) | An AGPL-3.0 golf simulator with its own Unreal course pipeline; its code cannot go into this MIT project |
| [crogine's course guide](https://github.com/fallahn/crogine/wiki/Creating-a-course) | A clear account of what a playable course needs beyond terrain |
| [Infinite Tees](https://itgolf.io/course-building) and [Muni Golf](https://munigolfsim.com/docs) | Commercial course builders with an Unreal hand-off |

## Glossary

| Term | Meaning here |
| --- | --- |
| DEM / DTM | Gridded elevation of the ground |
| DSM | Gridded elevation including trees and buildings |
| CRS | Coordinate reference system: where horizontal coordinates are |
| Vertical datum | What heights are measured from |
| NoData | Raster cells without a valid measurement |
| Site recipe | `Assets/Data/CourseDesign/<Course>.json`: everything the build needs to know about a course |
| Correction | An author's change to the mapped layout, kept in the course's `corrections.json` |
