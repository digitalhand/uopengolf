# Course Designer: build a real course in Unreal

This is the way to recreate a real course. Hunter Ranch (Paso Robles, California) was the first course built this way,
and [Club Campestre San José](campestre_san_jose.md) and the [Training range](training_range.md) followed. The archived
[manual workflow](manual_qgis_blender_workflow.md) covers finding source data and scorecards.

## Table of contents

- [What you need](#what-you-need)
- [The files of a course](#the-files-of-a-course)
- [1. Write the site recipe](#1-write-the-site-recipe)
- [Map holes in iD as local edits](#map-holes-in-id-as-local-edits)
- [2. Prepare the site](#2-prepare-the-site)
- [3. Review the layout on the aerial](#3-review-the-layout-on-the-aerial)
- [4. Build the course map](#4-build-the-course-map)
- [5. Edit and play in the Course Designer](#5-edit-and-play-in-the-course-designer)
- [6. Test](#6-test)
- [7. Package and publish](#7-package-and-publish)
- [How the ground is built](#how-the-ground-is-built)
- [Editing the generated ground](#editing-the-generated-ground)
- [Out-of-bounds lines](#out-of-bounds-lines)
- [Checklist for the next course](#checklist-for-the-next-course)
- [Hunter Ranch as built](#hunter-ranch-as-built)
- [Limits](#limits)

## What you need

- Unreal Editor for this project (one editor at a time).
- Python 3 outside Unreal with the GDAL bindings (`osgeo`), NumPy, Pillow and shapely. The Course Designer runs the
  preparation with `python3`, or with the interpreter named by `OPENGOLF_GIS_PYTHON`. On Windows, a uv environment
  with Christoph Gohlke's GDAL wheel (github.com/cgohlke/geospatial-wheels) works; point `OPENGOLF_GIS_PYTHON` at its
  `python.exe`:

  ```powershell
  uv venv Saved/Python/CourseGis --python 3.12
  uv pip install --python Saved/Python/CourseGis/Scripts/python.exe <gdal-…-cp312-win_amd64.whl> numpy pillow shapely
  ```
- Network access the first time a site is prepared. Every download is cached, so later runs work offline.

## The files of a course

| File | Purpose | In Git |
| --- | --- | --- |
| `Assets/Data/CourseDesign/<Course>.json` | Site recipe: sources, origin, scorecard, name | Yes |
| `Assets/Data/CourseDesign/<Course>/corrections.json` | Author fixes: cup, tee and aim positions, outlines, lakes, out-of-bounds lines ([below](#cup-tee-and-aim-positions)) | Yes, under ODbL (see its `LICENSE.md`) |
| `Assets/Data/CourseDesign/<Course>/mapping/edits/hole_NN.osc` | Map edits made in iD and saved locally, one file per hole: its green, bunkers, tee boxes and rough outline ([Map holes in iD](#map-holes-in-id-as-local-edits)) | Yes, under ODbL |
| `Assets/Data/CourseDesign/<Course>/mapping/helpers.geojson` | Helper layer for iD: lines of play, tees, cups and estimates. Made by `mapping_kit.py` | Yes |
| `Assets/Data/CourseDesign/<Course>/mapping/mapping_checklist.md` | What to map on each hole and how to tag it. Made by `mapping_kit.py --checklist`, then edited by hand | Yes |
| `Assets/Data/CourseDesign/<Course>/source_layout.json`, `source.geojson` | The prepared layout and map extract the map was last built from. `build_course.py` copies them here after every build; the release workflows publish them beside the pack | Yes, under ODbL; commit them with the map |
| `Plugins/<Course>/Images/T_<Course>_Preview_D.png` | The course card image in **Courses**: 5:3, 1000 × 600. `build_course.py` imports it into the course definition | Yes |
| `Saved/CourseDesign/<Course>/` | Downloads, prepared ground, layout and review images | No |
| `Plugins/<Course>/` | Content plugin (category **Golf courses**) holding the course map and assets | Yes; packaged as a separate download |

`Saved/` is not committed. It holds only what preparing and building make again from the files above, so never keep
anything you author there: put map edits, corrections and images in the course's `Assets/Data/CourseDesign/<Course>/`
folder or its plugin. Write the recipe and every JSON file as UTF-8. The tools read them as UTF-8 on every system, so a
name such as "San José" survives.

### Cup, tee and aim positions

There is no separate file for pins. `corrections.json` holds them, by hole number:

```json
{"holes": {"2": {"cup_m": [512.4, -604.1],
                 "tees_m": {"Blue": [455.0, -566.2], "Red": [470.3, -580.9]},
                 "aim_m": [[480.0, -590.0]],
                 "reviewed": "2026-12-15: cup moved to the back tier, as on the aerial"}}}
```

Positions are local metres east and north of the recipe's `origin_m`. `cup_m` replaces the cup, `tees_m` replaces
the named tee sets and keeps the others, and `aim_m` replaces the aim points between the back tee and the cup. A
hole without an entry gets its cup on flat ground at least 4 m inside the green, and its tees in the mapped tee boxes
or along the route by yardage ([2. Prepare the site](#2-prepare-the-site)). The prepared `source_layout.json` records
where each ended up. Moving the markers in the Course Designer and choosing **Save corrections** writes this file;
editing it by hand works too. Prepare the site again after a hand edit.

## 1. Write the site recipe

Copy `Assets/Data/CourseDesign/HunterRanch.json` and change:

- `name`: the course's short name.
- `crs`, `origin_m` and `sample_bounds_m`: a projected coordinate system in metres, the course origin (east, north,
  height) and the rectangle to sample. `spacing_m` is the distance between samples: 1 m for Hunter Ranch, 1.5 m for
  Campestre's survey. The rectangle holds at most 16 million samples, and all its ground must lie from 256 m below the
  origin's height to 255.99 m above it.
- `elevation_url`: a bare-earth elevation tile that covers the whole rectangle, as a GeoTIFF or a zip holding one. Check
  its actual footprint. `elevation_urls` lists several tiles, which are joined first. `elevation_metadata` is a link kept
  for reference.
- `osm_url` and `boundary_way`: an OpenStreetMap extract and the ID of the course's `leisure=golf_course` way.
- `aerial`: an image service for review (optional).
- `scorecard`: a link to the club's card, kept for reference.
- `hole_count`, `par` and `tee_yards`: from the club's scorecard. `tee_yards` always names the four standard sets,
  Black (the tips), Blue, White and Red, longest first. Fill them from the card by rank, whatever the club calls
  them: the longest card set is Black, the next is Blue, and so on. Leave out extra card sets such as Combo or Gold.
  Hunter Ranch's card Blue, White, Silver and Red are its Black, Blue, White and Red.
- `corrections`: the corrections file, relative to the recipe.
- `author_routes_lonlat` (optional): hole routes by hole number, each a list of `[lon, lat]` points from the back tee
  to the green, for holes the map data has no `golf=hole` route for. An author's route replaces the map's route of
  that hole.
- `out_of_bounds` (optional): the out-of-bounds lines, each `{"id": "Property", "from": "course_boundary"}` (the
  map's course boundary) or `{"id": "Hole17Edge", "outline_lonlat": [...], "holes": [17]}`; `"side": "out"` makes a
  plot inside the line out of bounds. A line without `holes` is played on every hole. Without any, the course
  boundary alone judges out of bounds, with no stakes. See [Out-of-bounds lines](#out-of-bounds-lines). A course
  prepared before its recipe had lines gets lines that follow the course boundary without preparing again:
  `python Plugins/OpenGolfCourse/Scripts/course_bounds.py refresh Assets/Data/CourseDesign/<Course>.json` rewrites
  the committed layout beside the recipe.
- `location` and `designer`: where the course is and who designed it, for the round setup's Course information.
- `display_name`: the course's name on its card in **Courses** and in the round setup.
- `publish_definition`: the course definition's full object path. It registers the course for
  [publishing](#7-package-and-publish).
- `turf` (optional): the course's turf.
  - `surface_presets` names a preset for each surface. A surface without one takes the course kit's.
  - `bake_from_layout`, when `true`, makes the turf from the prepared layout as part of the build, as Campestre and the
    Training range do. Otherwise make it with `ApplyCourseTurf.py` and list its presets, as Hunter Ranch does.
  - `mowing_collection` is the parameter collection that takes the mowing direction.
  - `native_sand` names the desert's sand.
- `backdrop` and `ocean` (optional): the land to the horizon and the sea. An ocean needs a backdrop. See
  [Campestre's surroundings](campestre_san_jose.md#surroundings-land-to-the-horizon-and-the-sea).
- `osm_edits` (optional): a folder of iD edits saved as osmChange files, relative to the recipe, such as
  `"<Course>/mapping/edits"` ([Map holes in iD](#map-holes-in-id-as-local-edits)). A list of folders applies them in
  order.
- `extends` (optional): another recipe beside this one to start from. This recipe's keys replace its keys, and a key
  set to `null` is dropped.
- `practice_ground` (optional): the course has a practice range mapped with `tee=range_tee`, `fairway=range` and
  `green=range_green`. Its `green_slope` and `tee_slope` are the median slopes the putting green and the tee are
  levelled to. The range is built with the course, and no hole takes its tee, green or rough.
- `practice_range` (optional): build a practice range instead of a course, as the [Training range](training_range.md)
  does.

## Map holes in iD as local edits

When the map data lacks greens, bunkers, tee boxes or the rough, draw them in the iD editor and save them as files
instead of uploading. The course then builds from your edits before anyone reviews them on OpenStreetMap.

Each hole's edits include its **rough outline** (`golf=rough`): one area round the hole's grass, along the line where
it meets the native ground. It is part of the standard set for every hole, with the green, bunkers and tee boxes. A
hole without one keeps the automatic band of rough, which fades into the native ground and looks soft next to the
crisp edge of a mapped rough. Once a course maps a rough, the review flags every hole that lacks one ("no mapped rough
outline").

1. Prepare the site once (step 2), then make the mapping kit:

   ```bash
   python Plugins/OpenGolfCourse/Scripts/mapping_kit.py Saved/CourseDesign/<Course> Assets/Data/CourseDesign/<Course>/mapping --checklist
   ```

   It writes `helpers.geojson` and `mapping_checklist.md`, with an iD link per hole, and the `edits` folder. Run it
   again without `--checklist` to refresh only the helper layer, so your notes in the checklist stay.
2. Open a hole's link. Load `helpers.geojson` in iD's **Map Data** panel under **Custom Map Data**.
3. Tag as the checklist says. Bunkers carry `golf=bunker`, `surface=sand` and `bunker_type=fairway_bunker` or
   `greenside_bunker`. Tee boxes carry the game's colours back to front, `tee=black`, `blue`, `white`, `red`, whatever the
   club calls its tees. A fairway that is a multipolygon keeps its tags on the relation, never on the outer way.
4. Trace over **Esri World Imagery** or **Bing** only. Never trace from Google Maps or screenshots: their licence
   does not allow it.
5. Click **Save**, then **Download osmChange file** at the bottom of the upload panel. Save it as
   `Assets/Data/CourseDesign/<Course>/mapping/edits/hole_NN.osc` (`hole_01.osc`, `hole_02.osc`). Before the next hole,
   undo that hole's edits (or reload iD and decline to restore them), so each file holds one hole.
6. Set the recipe's `"osm_edits": "<Course>/mapping/edits"` once, and prepare the site again.

Preparing applies every `.osc` file in the folder in name order (`apply_osm_changes.py`) to the cached map extract,
writes `Saved/CourseDesign/<Course>/source-edited.osm` and lays out from it; its summary lists the files applied. iD
numbers new elements from −1 in every file, so each file's new elements are renumbered (the second file's −1 becomes
−100001). Two files may delete the same element, as when two holes share an old fairway; the second delete is
skipped. The prepare stops, naming the way, if the edits leave a way pointing at a node the extract lacks: edits made
on a newer map than the cached extract can do that. JOSM opens osmChange files, if you upload them later; once they
are on OpenStreetMap, remove the files and fetch the extract again (move `source.osm` aside before preparing).

## 2. Prepare the site

```bash
python3 Plugins/OpenGolfCourse/Scripts/prepare_course_site.py Assets/Data/CourseDesign/HunterRanch.json Saved/CourseDesign/HunterRanch
```

The Course Designer's **Prepare site data…** button runs the same command. It:

- checks the recipe's scorecard and the `.osc` edits first, before it downloads or writes anything
  (`course_validate.py`). It stops with every problem listed: a missing or extra tee set, sets out of rank order, a set
  shorter than the next one on a hole, a par or tee list of the wrong length, and bunkers, tee boxes or multipolygon
  fairways not tagged as [step 3 above](#map-holes-in-id-as-local-edits) says. Two sets of the same length on a hole, or
  90 yd or more apart, are only named (`COURSE_CHECK`): check them against the club's scorecard. To run the check
  alone: `python Plugins/OpenGolfCourse/Scripts/course_validate.py Assets/Data/CourseDesign/<Course>.json`
- clips and resamples the elevation to a 1 m grid and writes the Unreal copy to `ground_east_south.oge`
- reads fairways, greens, bunkers, tees, rough, hole routes and lakes from the map data, including multipolygon fairways,
  and adds the surfaces under `corrections.json` `features`: author outlines in local metres, such as an estimated
  green the map data lacks, cleaned with the mapped ones. A feature the map data now holds (30 % of it under a mapped
  surface of its kind) is left out, and the summary names it so you can delete it
- cleans the outlines so none cross, following the [map building standard](map_building_standard.md):
  - every green gets a 2 m fringe ring, which narrows beside a close bunker or tee;
  - a fairway stops 1 m short of the fringe, as on Training;
  - a fairway grows a collar around a tee that crosses it and steps back from a bunker;
  - a bunker or tee gives way to a green it crosses or comes nearer than the narrowest fringe, 1.1 m clear of it.
- places one cup per green on flat ground at least 4 m from the edge
- puts each tee set in the mapped tee box (`golf=tee`) beside the start of its route whose yardage to the green is
  within 20 m of the set's. A box needs no tee colour; several sets can share one. A box tagged with colours
  (`tee=red`, or `tee=blue;white` for a shared box) holds those sets whatever its yardage, up to 60 m from the line
  of play instead of 30 m; the review notes a box more than 20 m from its set's yardage. A mapped tee area over
  2,000 m² is not taken for a box. Where the hole has boxes but none fits a set, the review notes say so.
- places every other tee set along the route by its published yardage. It then moves the set onto nearby level ground
  whose pad stays 7 m clear of every lake: up to 60 m away for a tee that lands in a lake or beside one.
- adds a tee pad for every tee set outside a mapped tee box; the box is the pad of a set inside it. A tee you moved in
  `corrections.json` gets its pad where you put it.
- makes a mapped rough (`golf=rough`) its hole's grass (`course_layout.shape_with_rough`). Without one, the native
  ground draws rough within 12 m of every surface, fading to desert by 16 m. A rough that holds most of a hole's green
  or fairway replaces that band for the hole:
  - it is rough all through, its blades included, right up to its outline, whose hooks and notches narrower than
    3 m are rounded off (a rough strip narrower than that all along is kept as mapped);
  - bare desert (`bare` regions) lies right outside it, so the desert meets its edge;
  - a bunker of the hole within 3 m of its edge, outside it or across it, joins it (`_join_bunkers`): the rough
    closes the strip between and comes up to the sand, 5 cm off, on the hole's side, and the desert meets the sand
    behind it. No outline may cross another, and a rough holding the sand kept a rim of grass behind it, so the sand
    is drawn on the desert, which holds it: kept clear of the sand, the desert left native ground behind it, and the
    band drew that as rough with blades. The desert's edge runs through the 5 cm seam, 1 cm off the sand, so the seam
    is native ground and reads as grass; where the desert lies under the whole rough, a native region is drawn over the
    seam. Past the bunker's ends, the strip of native ground between the rough and the desert narrows evenly into the
    seam over 0.5 m. A bay of the sand up to 3 m wide that opens onto the grass is grass. A bunker just inside
    the edge joins too: mapped grass thinner than 0.5 m between its sand and the desert goes. A bunker deeper inside
    is left as mapped, with the grass traced behind it;
  - the hole's surfaces outside it stand in that desert, which comes right up to them; so do its tees on its line
    of play however far back they are. The review notes its tees, greens and fairways out there, and, once any hole
    has a mapped rough, every hole without one.

  Other holes keep their band, 16 m clear of the bare ground. A rough under another surface, such as grass in a
  bunker, is left out; a [practice range](training_range.md) keeps one inside its fairway. Reshape a rough in the map and prepare again; **Save corrections** does not keep rough or bare
  outlines.
- outlines the play area: the course boundary grown by 25 m and around any surface that reaches past it
- writes `source_layout.json`, plus `route_review.json` for holes whose route was split in the map data

`source_layout.json` keeps the tee and cup positions estimated from the map data. **Save corrections** compares the
course against these estimates, so your corrections stay in `corrections.json` and are never folded into the map data.

For an older prepared site, run **Prepare site data…** once before rebuilding. The map builder
requires the east/south elevation grid. Source outlines and saved corrections use east/north.
See [Coordinates](README.md#coordinates) for the tee-view landmark check.

## 3. Review the layout on the aerial

A recipe without an `aerial` block is drawn over shaded relief of its survey instead.

```bash
python3 Plugins/OpenGolfCourse/Scripts/review_course_layout.py Saved/CourseDesign/HunterRanch
```

This writes one image per hole to `review/` and the problems it finds to `review/checks.json`. `--holes 2 10` redraws only
those holes. It finds:

- tees off a tee pad, out of bounds, in water or on slopes of 5 % or more
- tee pads within 1 m of a lake
- tees more than 20 m off the line of play on a pad made for them, not a mapped tee box. The review takes a tee on a
  hole you corrected as placed.
- cups off the green or near its edge
- routes more than 5 % from the published back-tee yardage

Fix each problem in `corrections.json` (keyed by hole number and map feature ID), add a `reviewed` note that says
what you checked. For a surface the map data lacks, add it under `features`, for example
`"author/green/1": {"surface": "green", "outline_m": [...], "note": "estimate: why and from what"}`, and remove it once
the map data has it. After correcting a tee or adding a feature, prepare the site again (step 2) so the layout follows,
then run the review again. Repeat until it is clean. For Hunter Ranch, holes 2 and 10 needed tee corrections on 2026-11-24.

## 4. Build the course map

The Course Designer's **Build course** button builds into an empty content folder, such as `/HunterRanch/Course`. The
folder may keep its ground squares (`Generated/Tiles`) from an earlier build: a square whose content has not changed
keeps its folder and files, so the rebuild adds nothing to Git LFS for it. After the map saves, the build removes the
squares it no longer uses and logs `COURSE_TILES reused=<n> built=<n> removed=<n>`.
Before it creates the map it checks that every tee, surface preset and baked turf field file it needs is there, so a
build refused for one of them leaves the folder empty.
Without an editor open, run the same script headless:

```bash
OPENGOLF_DESIGN_SOURCE=$PWD/Saved/CourseDesign/HunterRanch OPENGOLF_DESIGN_DEST=/HunterRanch/Course \
  <engine>/Engine/Binaries/Linux/UnrealEditor $PWD/UOpenGolf.uproject -nullrhi -unattended -nosound \
  -DisablePlugins=ModelContextProtocol -ExecutePythonScript=$PWD/Plugins/OpenGolfCourse/Scripts/build_course.py
```

It creates, named by [Content naming](../ContentNaming.md):

- the course map `L_<Course>` (`/HunterRanch/Course/L_HunterRanch`);
- the terrain definition `DA_<Course>_Terrain`;
- the ground squares, `Generated/Tiles/Tile_<x>_<y>_<key>/SM_<Surface>_Tile_<x>_<y>`, each actor labelled like its
  mesh and filed under `Terrain/<Surface>` in the Outliner;
- a water body for each lake, `Water_Lake<NN>`, filed under `Water`, its level just under the lowest bank and its bed
  carved into the terrain before the squares are built;
- an out-of-bounds actor for each line of the recipe's `out_of_bounds`, `OutOfBounds_<id>`, filed under
  `Rules/OutOfBounds`, with white stakes along it;
- the range controller (`RangeSettings`) with daylight (`Environment_Daylight`) and flag;
- the view the editor opens the map at: 25 m behind hole 1's back tee and 12 m above the ground, looking down its
  line of play (`UOpenGolfTerrainBuilder::SetStartView`). It also replaces your own last view of the map, which the
  editor otherwise prefers;
- the course definition `DA_<Course>` with every hole, tee set, cup and the boundary. Its name is the course's ID
  in menus, saved setups and downloads, so keep it once the course is published. The definition also gets the round setup's Course information:
  the recipe's `location` and `designer`, and the elevation, which preparing the site measures as the median ground height
  inside the course boundary.

Move an existing build out of the way first; the builder refuses a folder that already has assets. Record hand-placed actors
before you do, with `course_actors.py --record <file> --map <map>`, and put them back after the build with
`course_actors.py --restore <file>`.

## 5. Edit and play in the Course Designer

Open **Tools → Golf → Course Designer**, enter the course definition (for example
`/HunterRanch/Course/DA_HunterRanch`) and choose **Open course**.

- Pick a hole and tee set. Drag a yellow marker to move the tee, an aim point or the cup, or drag an outline vertex
  to reshape a surface. Moving an outline rebuilds only the ground squares it touches. **Ctrl+Z** undoes an edit.
- Dragging a tee moves only the tee, not its tee pad. Either drag the pad's outline too, or save corrections, prepare
  the site again and build again.
- **Play hole** starts Play on the selected hole and tee set.
- **Save** saves the map, course and terrain, then removes ground squares that the saved map no longer uses.
- **Save corrections** writes your changes into `corrections.json`, so the next build and the next import keep them.

## 6. Test

```bash
bash Assets/Scripts/ue.sh test --engine-root <engine> --filter UOpenGolf.Course.HunterRanch
```

`HunterRanch.Round` checks every hole and plays a scored round from 1 to 18. `HunterRanch.Water` chips a ball into
the lake, checks that it goes into the water, and checks the penalty stroke and the replay. Campestre has
`CampestreSanJose.Round`, `.PracticeRange` and `.Surroundings`. See [Tests and validation](../Testing.md).

A course built before water bodies drew each lake as a mesh. Convert it in the map, keeping your edits, with
`MigrateCourseWater.py --map <map>`, then run it again with `--saved` to delete the unused folders. It reads the lakes
from the course's committed layout and rebuilds the squares round them. A course that places its blades while playing
needs nothing more; one with baked blades bakes them again afterwards
([Course turf](../CourseTurf.md#a-course-built-in-squares), step 5).

## 7. Package and publish

1. Commit the course content plugin, map and layout snapshot in `Assets/Data/CourseDesign/<Course>/`. Register the course by setting `publish_definition` in its site recipe to its full Unreal object path, for example `/HunterRanch/Course/DA_HunterRanch.DA_HunterRanch`. Check the recipe's display name and hole count.
2. Merge the course changes into `main`. Open **Actions → Publish course → Run workflow**. Choose `main`, enter the course ID (for example `HunterRanch`) and the published game tag to support. Choose a release with course-build records for both platforms.
3. The workflow builds one numbered revision for Windows and Linux. It checks install and play using the released game. Both platforms must pass before the catalog lists the revision. The layout and its licence travel with the packs.
4. Check the workflow result, then open **Courses** in a compatible game. A new course offers **Download** and an installed course offers **Update**. Restart after an update to play the new version offline.

If a build record is missing, choose a release that includes records for both platforms. For a failed course check, inspect the platform job and correct the course content. Retry an interrupted publication. To correct a revision that players already received, publish a higher revision with the corrected content. See [Course packs](../Releases.md#course-packs) for release setup.

To check a pack by hand before tagging:

```bash
python3 Assets/Scripts/package_course.py --engine <engine> --platform Linux --version 1 --host Saved/CourseHosting
python3 Assets/Scripts/check_course_install.py Saved/CoursePackaging/Base/Linux/UOpenGolf.sh Saved/CourseHosting Saved/Automation/CourseInstall
```

`check_course_install.py` serves that folder locally and runs the packaged game to check that the course:

- is absent before install
- downloads, installs and plays without a restart
- retains its thumbnail and plays offline after a restart and a compatible game version change
- can be reinstalled offline immediately after uninstall
- can be uninstalled and is gone at the next start

Players see the catalog in **Courses** through `[CourseDownloads] BaseUrl` in `Config/DefaultGame.ini`.

## How the ground is built

The ground is built in 64 m squares. Each square is triangulated with every surface outline as a fixed edge, so
surface borders follow the outlines exactly. Neighbouring squares share identical vertices along their common edge,
so the ground and its collision have no gaps.

| Surface | Spacing |
| --- | --- |
| Green, bunker | 0.5 m |
| Tee, fairway | 1 m |
| Rough in the play area | 2 m |
| Rough beyond the play area | 4 m |
| Square edges | 0.5 m |

Heights come from the 1 m elevation grid, so the finer spacing smooths edges and contours rather than adding detail.
Every vertex takes its normal from the same grid, so lighting matches across square and surface edges. The ground is
lit dynamically, so its meshes have no lightmap UVs.

The play area is a rough region named `PlayArea`. It is built, not map data, so **Save corrections** ignores it.
Rough farther out is out of play and mostly seen from a distance, so the coarser spacing there keeps the course
download and its memory smaller.

Each surface of each square is one mesh with its own collision, so a square has one to five meshes. A rebuilt
square goes to the folder named by its new content (`Generated/Tiles/Tile_<x>_<y>_<key>`), and
**Save** removes the folders the map no longer uses. Moving an outline back finds its earlier folder, if it is still there. The `Tile_<x>_<y>` actor tag, not the label, tells a rebuild which
actors to replace.

## Editing the generated ground

The ground square meshes (`SM_<Surface>_Tile_<x>_<y>`) are generated:
- a full build replaces every one of them;
- a Course Designer outline edit rebuilds the squares it touches.

Change what they are built from, not the meshes themselves.

| To change | Do this | Kept by a rebuild? |
| --- | --- | --- |
| Where a surface ends | Drag outline points in the Course Designer ([section 5](#5-edit-and-play-in-the-course-designer)), then **Save** and **Save corrections** | Yes, through `corrections.json` |
| A green's fringe ring | Move the green. The ring follows only after **Save corrections**, a new prepare and a new build, because the layout makes it ([map building standard](map_building_standard.md)) | Yes |
| The look of every square of a surface | On a course with its own turf (Hunter Ranch), edit its instance under `/<Course>/Turf/Materials`, such as `MI_HunterRanch_TurfRough`; [Course turf](../CourseTurf.md#a-course-built-in-squares) makes them. Otherwise edit the kit's instance, such as `/OpenGolfCourse/Terrain/Materials/MI_TerrainSurface_Rough`, which every course using the kit shares | Yes. `build_course.py` takes each surface's preset from the site recipe's `turf` block, falling back to the kit's. A new `ApplyCourseTurf.py` run sets the course field settings and its own overrides again |
| Where a hole's grass meets the desert | Map its rough (`golf=rough`) round the hole, then prepare and build again | Yes, from the map data |
| The desert sand beyond the course | Name a sand from `BuildSavannaGround.SANDS` in the site recipe's `turf` block (`"native_sand": "Ground079L"`), then prepare and build again; `ApplyCourseTurf.native_ground` sets it on a built map without a rebuild | Yes. Every full build sets the recipe's sand; without one the ground is Training's red sand |
| Which preset a surface uses | Change the site recipe's `turf` block (`surface_presets`), then prepare and build again. `ApplyCourseGrass.py --surface-preset` swaps one in place ([Course vegetation](course_vegetation.md)) | The recipe, yes. An in-place swap stays through Course Designer edits, but a full build sets the recipe's presets again |
| Mesh build settings, such as **Distance Field Resolution Scale** | Filter the Content Browser for `SM_Rough_Tile`, select all, then **Asset Actions → Bulk Edit via Property Matrix** | No. Use it to try a value; to keep one, set it in `OpenGolfTerrainBuilder.cpp` where the square meshes are made |
| Ground heights | No tool yet. Heights come from the 1 m lidar grid | — |
| Where out of bounds is | Move the points of an `OutOfBounds_<id>` actor's spline ([Out-of-bounds lines](#out-of-bounds-lines)), then save the map and run `SaveCourseCorrections.py` | Yes, through `corrections.json` `out_of_bounds` |

**Avoid sculpting the square meshes** in Modeling Mode:
- **Seams.** Every surface mesh in a square, and every neighbouring square, shares its edge points. Moving one mesh's
  points opens cracks and steps in the ground and in its collision, which is the mesh itself.
- **Hidden from placement.** The search for flat ground for cups and tee pads, and the hole map's heights, read the
  elevation grid, so they would not see the edit. Only the ball and the cup in Play, which trace the collision, would.
- **Lost.** The next rebuild of the square discards the edit.

Hand-shaped ground, such as a green's contours, needs a height correction that the build applies to the grid. None
exists yet.

## Out-of-bounds lines

Out of bounds is a set of closed spline actors (`AOpenGolfOutOfBounds`) in the course map, each marked by white
stakes with no collision. The hole map draws the lines played on the current hole.

- A line without holes is the property line and is played on every hole. Listing holes (published numbers) makes it
  a local rule for those holes only. A ball is in bounds only where every line played on its hole agrees, so a
  hole's own edge is drawn beside the property line rather than instead of it.
- **Side**: `InsideInBounds` (the default) or `InsideOutOfBounds`, for a plot such as a house inside the property.
- As in the Rules of Golf, a ball is out only when all of it is past the line.
- Move the spline points by eye; they stay on the ground and the stakes follow when the drag ends. Keep the line
  from crossing itself (the log warns).
- `PlaceOutOfBounds.py --map /<Course>/Course/L_<Course>` places a course's lines in a map built before they
  existed, or puts them back as the layout and `corrections.json` have them.
- With the map open, `SaveCourseCorrections.py` stores moved, added (any `OutOfBounds_<Id>` actor), rescoped and
  deleted lines under `corrections.json` `out_of_bounds`, so the next build keeps them.
- Holes no line is played on fall back to the course definition's boundary (`InBoundsCm`), the built area's edge.

## Checklist for the next course

Hunter Ranch went through these steps. Follow them in order for the next course; each step names what to check
before moving on.

1. **Pick the data.** Find a bare-earth elevation tile (1 m or finer) that covers the whole course, and check its
   footprint. Check that the map data has the course boundary, a hole route for every hole (`golf=hole` with `ref`),
   and greens, fairways, tees and bunkers. Multipolygon fairways are fine.
2. **Write the recipe** from the club's scorecard. Fill the standard tee sets Black, Blue, White and Red from the
   card by rank, longest first, and leave out any other card sets. Check that each set's total matches its card set.
   Tag mapped tee boxes with the same colours, `tee=black` for the back box through `tee=red` for the front one.
3. **Prepare the site** and read its summary line. A hole listed under "review notes" or "Joined split routes" needs a
   look in the next step.
4. **Review every hole image**, not only the ones `checks.json` flags. Compare each tee and cup with the aerial.
   Yardage estimates put tees on banks, paths and wooded slopes; a tee box that is not visible on the aerial usually
   shares the next longer set's box. Mapping the tee boxes fixes this best, because the sets then stand in them: map
   them in iD, with each hole's rough outline, and keep the edits as `mapping/edits/hole_NN.osc`
   ([Map holes in iD](#map-holes-in-id-as-local-edits)).
   Record each other fix in `corrections.json` with a `reviewed` note.
5. **Prepare again after corrections**, so tee pads follow the corrected tees, then review until `checks.json` is clean.
6. **Back up and build.** Back up an existing course folder to `Saved/CourseDesign/Backups/`, empty it apart from
   `Generated/Tiles`, and build. Close other editors first: two editors on one project break each other's shader compiles.
   - **Turf.** Bake the course field, run `ApplyCourseTurf.py --course <Course>`, list its presets in the recipe's
     `turf` block, and prepare and build again ([map building standard](map_building_standard.md#building-a-course-map),
     steps 4 and 5).
   - **Blades.** A course places its blades while playing: give its recipe's `turf` block `"blades": "runtime"`, and
     the build sets them up ([Course turf](../CourseTurf.md#a-course-built-in-squares), step 5). A course with baked
     blades instead runs `ApplyCourseTurf.py --course <Course> --blades` after the last build, because every full
     build makes a new map without them. A headless bake must wait a few editor ticks after `load_level`.
7. **Test.** Run `UOpenGolf.Course.HunterRanch` (or a copy of those tests for the new course). They check that every
   tee is on its tee pad, dry and in bounds, that every cup is on its green, and that a full round and a lake
   penalty work.
8. **Look at it.** Capture still views and a slow pan of a few holes (`UOpenGolf.Visual.HunterRanch` does this for
   holes 1, 9 and 12 and saves the frames in `Saved/Automation/HunterReview/`), then walk the holes in Play. Check
   tee pads, green edges, bunkers, water and the horizon.
9. **Commit and release.** Give the course a card image, `Plugins/<Course>/Images/T_<Course>_Preview_D.png` (5:3,
   1000 × 600; a still from step 8 with no labels), before the last build. Commit the map with its layout snapshot,
   `corrections.json` and `mapping/` in `Assets/Data/CourseDesign/<Course>/`. Run **Publish course** against a
   compatible released game (step 7).
10. **Record it.** Add a dated entry with results and open items to [Phase status](../PhasesStatus.md), and the data
    licences to the notices.

## Hunter Ranch as built

Recorded 2026-12-21 from the committed layout, `Assets/Data/CourseDesign/HunterRanch/source_layout.json`, and
`/HunterRanch/Course`.

| Item | Value |
| --- | --- |
| Holes, tee sets | 18; Black, Blue, White, Red (card Blue, White, Silver, Red; card Combo left out, 2026-12-18) |
| Tee-set totals (yards) | 6,751 / 6,292 / 5,781 / 5,424 |
| Map features | 224, giving 254 surfaces: 82 fairway, 62 bunker, 60 tee, 25 green and 25 fringe |
| Lakes | 1 on the course; 9 other ponds lie outside the boundary and are left out |
| Author corrections | Hole 2 Blue tee; hole 10 White and Red tees |
| Ground squares | 64 m; 460 squares within two squares of the boundary's bounding box |
| Ground meshes | 798, one per surface per square |
| Course content | About 120 MB in the editor: the map is 7.2 MB since its blades are placed while playing (571 MB with them baked), 90 MB ground squares and 23 MB the elevation grid in `DA_HunterRanch_Terrain` |
| Course information | Paso Robles, California; designed by Ken Hunter Jr. and Mike McGinnis; 263 m (863 ft), the median ground inside the boundary |

Mapped route lengths are within about 4 % of the published yardages. Hole 2's White tee measures about 30 yd longer
than published, because no separate White tee box is visible on the aerial.

## Limits

- Tee and cup positions are estimates from map data, elevation and aerial review, not surveys.
- Green contours come from the survey: 1 m lidar at Hunter Ranch, 1.5 m photogrammetry at Campestre. No green is shaped
  by hand yet.
- Hunter Ranch's hole 1 has map edits in `HunterRanch/mapping/edits`, but its recipe has no `osm_edits`, so the built map
  does not use them yet.
- The course's ground uses the Training turf look (see [Hunter Ranch turf](course_turf_hunter_ranch.md)). Its blades are
  placed while playing, by square round play, since 2026-12-21 (baked before: 4.43 million blades in 175 square actors).
  On Hunter Ranch their captures, shimmer and GPU time are not measured yet. Its tree is Island Tree 02, a stand-in for the
  native blue oak, with one sample near hole 1. To add trees and grass by hand, see
  [Course vegetation](course_vegetation.md).
