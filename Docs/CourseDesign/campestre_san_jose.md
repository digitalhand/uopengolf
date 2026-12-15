# Club Campestre San José

The installed course picker lists **Club Campestre San José**: 18 holes, par 71 (35 out, 36 in), with five tee sets.
Its Unreal assets live in the `CampestreSanJose` course plugin. The site recipe is
`Assets/Data/CourseDesign/CampestreSanJose.json`. Data credits are in `Plugins/CampestreSanJose/NOTICE.md`. The course
was first built as a one-hole trial of hole 17; the sections on elevation, turf and surroundings record what that trial
established, and they hold for the whole course.

| Tee set | Black | Gold | Blue | White | Red |
| --- | --- | --- | --- | --- | --- |
| Yards | 6,966 | 6,552 | 6,090 | 5,416 | 4,720 |

## Holes

- **Routes.** OpenStreetMap has no hole routes here, so the recipe's `author_routes_lonlat` gives each one: the
  published back tee, the tee target and the green centre on par 4s and 5s, the back tee and the green centre on
  par 3s. Each is within 3 yd of the scorecard's back-tee yardage. Hole 17 keeps the route shaped by hand for the trial.
- **Tees.** The forward tees are placed along the route by their yardage, then moved onto the nearest level, dry ground
  that keeps it: on holes 8 and 9 the line from the back tee crosses a lake.
- **Surfaces.** Greens, fairways, bunkers and lakes come from OpenStreetMap, as cleaned by the
  [map building standard](map_building_standard.md); the tee pads are made at the tees.
- **Estimated surfaces.** The greens of holes 1 and 2 are not mapped yet. Hole 5's fairway is mapped, but tagged
  `golf=tee` (way 1057791189, 15,000 m²), so it builds as tee turf and no tee set stands in it. Until these are fixed
  in OpenStreetMap,
  `CampestreSanJose/corrections.json` holds estimates under `features`: each green an ellipse from the published green
  front and back with the course's median mapped green area (533 m²), the fairway a band along the route from 125 m
  off the back tee to the green front, 61 m wide, the median of the course's mapped par 4 and 5 fairways. When they are
  mapped, delete the estimate from `features`, prepare the site again and rebuild.
- **Bunkers.** Holes 1–4, 6–8 and 11 have no mapped bunkers yet; the other holes have the 31 mapped ones.
- **Out of bounds.** The build places the club's property line (`OutOfBounds_Property`). Lines per hole are drawn by
  the author in the editor and kept by `SaveCourseCorrections.py`.
- **Review notes left** (`review_course_layout.py`): back tees on a slope on holes 6 (Black, Gold), 7 (Gold, Blue) and
  18 (Black) with no level ground within 25 m, and cups on a 2.7 % and 3.7 % grade on holes 9 and 10.

## Ground and elevation

These checks are from the hole 17 trial; the full course uses the same survey.

The ground uses two INEGI 1.5 m bare-earth elevation tiles, F12B44F3 and F12B44F4,
published in the 2026 catalog. The source is photogrammetric terrain with
GGM2010 orthometric heights. The local projected grid is EPSG:32612 and the
elevation reference is 50 m. [Elevation profile](reference/campestre_hole17_elevation.png)

The two tiles are trimmed by two samples at their edges, joined into one mosaic and
resampled once. Resampling each tile on its own left a ridge 1.5 m wide and 0.3–0.6 m
tall along their join at x ≈ −712 m, between the White and Red tees. It showed as a
dark line across the overhead view.

The site preparation checks the elevation and writes `elevation_check.json` next to
the prepared grids. The checks of 2026-12-11:

| Check | Result |
| --- | --- |
| Join between the tiles | Largest column step 0.305 m against a typical 0.125 m; no column steps three times the typical step |
| Sea level | The open sea in the survey reads 0.0 m (142,521 cells) |
| Tees above the sea | Black 79.87 m, Gold 78.02 m, Blue 77.11 m, White 76.03 m, Red 73.40 m |
| Cup above the sea | 60.66 m: the hole drops 19.2 m from the Black tee |
| Survey against the 30 m surrounding elevation, all land | Median +0.20 m, NMAD 0.81 m, RMSE 1.24 m over 5,794 cells |
| The same on open ground (fairway, green, tees, bare desert) | Median −0.38 m, RMSE 0.59 m over 31 cells |

The built ground squares stand at the survey's heights at the tee and the cup, and
the course test checks this (`UOpenGolf.Course.CampestreSanJose.Surroundings`).

**The green is on a slope in the survey.** The mapped green rises 2.0 m across its
outline: mean grade 9.0%, 90th percentile 12.5%, steepest 17.6%. The fringe spans
2.5 m. The tees are flat (0.25–0.43 m across, 3.5–4.8% mean grade). No flatter pad
lies within 45 m of the mapped outline: the best shift (42 m west, 21 m south) still
averages 4.9%. So this is not an outline registration error. The photogrammetric
survey shows the green on the hillside. Either it does not resolve the built green's
shaping, or the green is genuinely tilted. The pipeline has no green-shaping step,
so the green plays on the surveyed slope. The pin is a provisional point on a
5.3% grade.

The fairway, eastern green and green-side bunker outlines come from OpenStreetMap.
The center fairway bunker was estimated from imagery. The tee and route positions
were fitted to the mapped green and published yardages. The map extract has no
numbered hole routes. Bunker depth, green tiers and the exact dry arroyo edges remain
estimates because the elevation grid and plan imagery do not establish their
finished shape.

## Turf

Fairway, tee, fringe, green and bunker use the Hunter Ranch course turf pipeline and
existing surface behavior. Outside the maintained surfaces the ground is dry native
ground with rough ball physics. It uses Training's rough underlay
(`T_CampestreSanJose_RoughMask`): solid rough ground within 12 m of play, fading to
desert by 16 m. That band is where the rough blades grow, so the blades no longer
stand on bare sand around the tees and fairway.

The desert beyond is ambientCG's Ground079L, a pale sandy gravel, in place of Training's red sand (2026-12-14).
The recipe's `"turf": {"native_sand": "Ground079L"}` picks it, so every full build keeps it. It is in its own
colour at 4K and tiles every 3 m; the far backdrop uses the same ground
([Savanna reference](../../Plugins/OpenGolfSavanna/Docs/Reference.md#desert-ground)). To change the sand in
place, without a rebuild, run `ApplyCourseTurf.native_ground` on the open map; it rewrites
`MI_CampestreSanJose_NativeGround` and its preset only.

## Surroundings: land to the horizon and the sea

The recipe's `backdrop` and `ocean` blocks add the course's surroundings. Every full
build makes them, and `BuildCourseBackdrop.py` rebuilds them alone on a built map.

- **Near ground.** Beyond the course squares, out to the survey's edge (about
  1.2 km), the ground is the 1.5 m survey drawn at 4 m within 128 m of the squares,
  8 m to 512 m and 16 m beyond. It meets the squares vertex for vertex and has
  ball collision.
- **Far ground.** From the survey to 20 km, the ground is the Copernicus GLO-30 30 m
  elevation. It matches the survey's datum, with a 300 m feather into it. It has no
  collision and casts no shadow.
- **Seabed.** Below sea level, sea cells connected to the open sea are carved to a
  bed sloping 1 in 15 from the shore, at most 40 m deep. This is an estimate: no
  bathymetry was used.
- **Ocean.** The Water plugin's ocean follows the real coastline 1.2 km south-east of
  the hole, at sea level, inside a 4 km water zone. The zone draws far sea out to the
  horizon. The shore is hidden from the tee, the fairway and the green. Players see
  open sea behind the green, and the beach only from high cameras.
- **Swell.** 16 Gerstner wave trains, 8–150 m long and 20–180 cm high, steepness
  0.7, running ashore with a 40° spread. The plugin's ocean draws its foam from the
  waves. The first gentler swell (5–60 cm, steepness 0.3) showed no foam at the
  beach. This one breaks white along the shore. Tune it by eye in the Ocean
  actor's Details (Water folder). A full rebuild makes a new ocean with these
  defaults.

Cost: the far sea is eight large quads at sea level reaching 50 km past the zone. It
runs under all the land outside the zone, including the course's northern margin
squares behind the tees, about 110–130 m below the ground. The terrain hides it and
the depth test rejects it. Switching it off saved 0.01–0.07 ms of GPU time per
review view, which is within run-to-run noise. Removing the ocean and zone entirely
saved 0.3–0.5 ms (tee view 11.09 → 10.63 ms). The review test records GPU time per
view (2026-12-11, this machine, about 300 frames each).

Known limits:

- On the flattest stretch of beach, swash runs a few metres inland and stops at a
  straight edge, where the plugin's water mesh ends.
- Each load logs `Failed to triangulate dilated ocean mesh` three times. The plugin's
  own outline offset returns three zero-length edges, which it then reports as
  unrecoverable. Its triangulation is still complete, so the warning is cosmetic.
- The first test run after a rebuild builds the new meshes' derived data at load. The
  round test can then time out behind a 20 s loading screen. It passes on the next
  run.

## Review images

Rendered review images show the [tee](reference/campestre_hole17_tee.png),
[overhead layout](reference/campestre_hole17_overhead.png),
[approach](reference/campestre_hole17_approach.png), and
[green](reference/campestre_hole17_green.png) after the turf blade bake. They predate
the surroundings. `ue.ps1 Test -Filter UOpenGolf.Visual.CampestreSanJose -Rendered`
also captures the coast from above the green, the surf at the beach nearest the green,
and the land horizon west of the green into `Saved/Automation/CampestreReview`.

## Rebuilding

On Windows the site tools run in the uv environment `Saved/Python/CourseGis` (GDAL, NumPy, Pillow, shapely; see
[Course designer](course_designer.md#what-you-need)). Call it `<gis>`: `Saved/Python/CourseGis/Scripts/python.exe`.

1. Prepare the site: `<gis> Plugins/OpenGolfCourse/Scripts/prepare_course_site.py Assets/Data/CourseDesign/CampestreSanJose.json Saved/CourseDesign/CampestreSanJose`.
   It downloads and caches the elevation tiles and the map extract in that folder, outside Git. Move `source.osm`
   aside first to fetch the map data again. About 4 minutes.
2. Review it: `<gis> Plugins/OpenGolfCourse/Scripts/review_course_layout.py Saved/CourseDesign/CampestreSanJose`.
   There is no aerial image, so each hole is drawn over shaded relief of the survey.
3. Bake the course field: `<gis> Plugins/OpenGolfSavanna/Scripts/course_turf.py bake CampestreSanJose`.
4. Back up `/CampestreSanJose/Course` to `Saved/CourseDesign/Backups`, empty it, and build with `build_course.py`. Set
   `OPENGOLF_DESIGN_SOURCE` to the prepared folder and `OPENGOLF_DESIGN_DEST` to `/CampestreSanJose/Course`. Run the
   editor with `-RenderOffscreen`, not `-nullrhi`: UE 5.9 can assert building the turf meshes cold without a renderer.
   The build also makes the backdrop and the ocean. It logs a "holds no water" warning for each lake as it is placed,
   before its bed is carved; the lakes fill once the beds are carved.
5. Bake the blades: `ApplyCourseTurf.py --course CampestreSanJose --blades`. Run it through `-ExecCmds="py …"` from a
   script that lets the map tick about 100 frames first: a map just opened answers no ground traces, and the bake then
   refuses to replace the blades. `-ExecutePythonScript` quits the editor before that.
6. To rebuild only the backdrop and the ocean on the built map:
   `BuildCourseBackdrop.py --source Saved/CourseDesign/CampestreSanJose --root /CampestreSanJose/Course`.

Checks: `ue.ps1 Test -Filter UOpenGolf.Course` covers the round, the surroundings and
the ocean. Run `UOpenGolf.Course.Water.Ocean` with `-Rendered`, because the plugin
builds no ocean mesh without a renderer.
