# Club Campestre San Jose

The installed course picker lists **Club Campestre San Jose**: 18 holes, par 71 (35 out, 36 in), with four tee sets.
The name is plain ASCII (`display_name` in the recipe, `FriendlyName` in the plugin); the location keeps "San José del
Cabo". The course card shows hole 17's approach, the green on its rise with the sea behind
(`Plugins/CampestreSanJose/Images/T_CampestreSanJose_Preview_D.png`, 1000 × 600, captured 2026-12-15 by
`UOpenGolf.Visual.CampestreSanJose` with `-HunterCaptureHideHud`).
Its Unreal assets live in the `CampestreSanJose` course plugin. The site recipe is
`Assets/Data/CourseDesign/CampestreSanJose.json`. Data credits are in `Plugins/CampestreSanJose/NOTICE.md`. The course
was first built as a one-hole trial of hole 17; the sections on elevation, turf and surroundings record what that trial
established, and they hold for the whole course.

| Tee set | Black | Blue | White | Red |
| --- | --- | --- | --- | --- |
| Yards | 6,966 | 6,090 | 5,416 | 4,720 |

The card also has a Gold set, which the game leaves out ([map building standard](map_building_standard.md), rule 11). Its 13
generated tee pads stay on the ground until the course is next prepared and rebuilt.

## Holes

- **Routes.** OpenStreetMap has no hole routes here, so the recipe's `author_routes_lonlat` gives each one: the
  published back tee, the tee target and the green centre on par 4s and 5s, the back tee and the green centre on
  par 3s. Each is within 3 yd of the scorecard's back-tee yardage. Hole 17 keeps the route shaped by hand for the trial.
- **Tees.** The forward tees are placed along the route by their yardage, then moved onto the nearest level, dry ground
  that keeps it: on holes 8 and 9 the line from the back tee crosses a lake.
- **Surfaces.** Greens, fairways, bunkers and lakes come from OpenStreetMap, as cleaned by the
  [map building standard](map_building_standard.md); the tee pads are made at the tees.
- **Mapped by hand.** Holes 1–3 are mapped in iD and kept as local edits, not uploaded:
  `Assets/Data/CourseDesign/CampestreSanJose/mapping/edits/hole_01.osc` to `hole_03.osc`, applied by the recipe's
  `osm_edits` to the 2026-12-03 extract. Each has its green, bunkers, fairway and tee boxes tagged by colour and kind; holes 2
  and 3 have their rough outline. The mapping checklist and the iD helper layer are beside them
  ([Map holes in iD](course_designer.md#map-holes-in-id-as-local-edits)). A rough outline is part of every hole's
  edits from now on. **Hole 1 still lacks one:** its one `golf=rough` is the grass island inside its big greenside
  bunker, which builds as sand, so the hole keeps the soft automatic band. The review flags it, with holes 4–18.
- **Practice range.** The range beside hole 1 is mapped in `mapping/edits/range.osc` (2026-12-16): its tee, the rough
  round it, three bunkers and a putting green; its fairway was already in OpenStreetMap. It has the course's turf and 3D
  grass, but no flag, golf bag or tee markers: those belong to the [Training range](training_range.md), which is built from the
  same file. The recipe's `practice_ground` block levels the putting green to 1.75 % and the tee to 1 %, from 11.7 % and
  2.5 % in the survey. No hole takes the range's tee or green, or lays its grass by the range's rough.
- **Estimated surfaces.** Hole 5's fairway is mapped, but tagged `golf=tee` (way 1057791189, 15,000 m²), so it builds
  as tee turf and no tee set stands in it. Until it is fixed in OpenStreetMap, `CampestreSanJose/corrections.json`
  holds an estimate under `features`: a band along the route from 125 m off the back tee to the green front, 61 m
  wide, the median of the course's mapped par 4 and 5 fairways. When it is mapped, delete the estimate from
  `features`, prepare the site again and rebuild. The estimated greens of holes 1 and 2 were deleted on 2026-12-15,
  once the edits mapped them.
- **Bunkers.** Holes 4, 6–8 and 11 have no mapped bunkers yet; holes 1–3 have theirs in the edits, and the other
  holes have the 31 mapped ones.
- **Out of bounds.** The build places the club's property line (`OutOfBounds_Property`). Lines per hole are drawn by
  the author in the editor and kept by `SaveCourseCorrections.py`.
- **Review notes left** (`review_course_layout.py`): tees on a slope on holes 6 (Black), 7 (Blue) and 18 (Black) with no
  level ground within 25 m, and cups on a 2.7 % and 3.7 % grade on holes 9 and 10.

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
| Tees above the sea | Black 79.87 m, Blue 77.11 m, White 76.03 m, Red 73.40 m |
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
ground with rough ball physics. It uses the course's rough underlay
(`T_CampestreSanJose_RoughMask`): solid rough ground within 12 m of play, fading to
desert by 16 m. That band is where the rough blades grow, so the blades no longer
stand on bare sand around the tees and fairway. The mask is 2048 × 2048 over the
course, 1.1 m a texel (2026-12-15); a coarser mask made the band's edge step at every texel.

A hole with mapped rough (`golf=rough`, holes 2 and 3 from 2026-12-14) has its grass where the map puts it, in place
of the band ([Course Designer](course_designer.md)):
- the rough is solid rough ground with blades all through it, right up to its outline
  (`DA_CampestreSanJose_NativeRough`, whose `MI_CampestreSanJose_NativeRough` reads a white mask). The outline is
  rounded off where it was traced with hooks narrower than 3 m, as on hole 3's south edge;
- the desert comes right to its edge (`bare` regions, `DA_CampestreSanJose_NativeBare`: no underlay, no blades);
- the hole's bunkers within 3 m of the edge, outside it or across it, join the rough: the grass comes up to the sand on
  the hole's side and the desert meets the sand behind it, as at hole 2's long green-side bunker (way/-100009, 0.25 m
  outside the traced edge). Its 2 m bay facing the green is grass. Bunkers traced inside the edge keep the grass
  traced behind them, 0.7–1.5 m on holes 2 and 3. Before 2026-12-15 a bunker within 1 m of the edge opened onto the
  desert, with a strip of desert between it and the grass. A first fix that day held the sand in the rough, which
  left a 25 cm rim of grass behind it; the next kept the desert 0.5 m off the sand, and the native ground between
  grew rough blades. The desert now holds the sand, its edge in the seam between sand and rough, and the strip of
  native ground beyond the rough narrows into the seam past the bunker's ends;
- tees outside the rough, such as hole 2's Black, are grass islands in the desert.

Both presets play as rough. Five small rough patches already in OpenStreetMap, by the tees of holes 11 and 12, are
built the same way.

The desert beyond is ambientCG's Ground079L, a pale sandy gravel, in place of the default red sand (2026-12-14).
The recipe's `"turf": {"native_sand": "Ground079L"}` picks it, so every full build keeps it. It is in its own
colour at 4K and tiles every 3 m; the far backdrop uses the same ground
([Savanna reference](../../Plugins/OpenGolfSavanna/Docs/Reference.md#desert-ground)). To change the sand in
place, without a rebuild, run `ApplyCourseTurf.native_ground` on the open map; it rewrites the rough mask, the
native ground instances (`MI_CampestreSanJose_NativeGround`, `_NativeRough`, `_NativeBare`) and their presets.

## Memory

Since 2026-12-21 the blades are not in the map: the game places them while playing, 64 m square by 64 m square, round
the camera, the ball and the hole (see "Course turf placed while playing" in `Plugins/OpenGolfCourse/Docs/Reference.md`).
`L_CampestreSanJose` went from 951 MB to 14.5 MB. About 1.9 million blades are placed at a time, out of the 7.2
million the bake kept.

Measured on 2026-12-21 in rendered Play in Editor, three seconds after play started on hole 1's tee
(`UOpenGolf.Visual.CampestreRuntimeTurf`; the baked map, from Git, measured the same way):

| | Baked blades | Placed while playing |
| --- | --- | --- |
| Instanced mesh components | 2,896 | 752 |
| Blades | 7,259,648 | 1,863,849 |
| Blade instance data | 889 MB | 228 MB |
| GPU memory, non-transient | 3,353 MB | 3,020 MB |
| GPU-Scene instance buffers | 464 MB | 128 MB |
| Editor process RAM | 8.4 GB | 7.4–7.6 GB |

The cost is in loading and in work while playing:

- The loading screen waits about 6 s for the blades round the first tee ("Placing the grass"), so a warm load takes
  about 9 s instead of 4 s.
- While playing, the placing takes under 3 ms of a frame. Flying down hole 1 the frame is 9.8 ms at the median
  and 12.3 ms at the 99th percentile, and the GPU takes about 7.7 ms. In the prototype run that flew both, the 99th
  percentile was 11.5 ms placed against 11.3 ms baked.

Before 2026-12-15 every blade was also a distance-field object and a ray-tracing instance (5,105 MB of GPU memory,
2,344 MB of it distance fields). `ConfigureGrassComponent` turns both off, for baked and placed blades alike.

The editor holds the map too, and Play in Editor duplicates it. Don't start **Standalone Game** while the editor has
the course open: that loads another full copy in a second process, and on a 32 GB computer already running other
programs the editor then warns that the system is low on memory (its Memory Pressure notice). Use Play in Editor, or
open an empty map in the editor first.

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
- **Swell.** The site recipe sets 23 Gerstner wave trains with wavelengths of
  18.5–141 m, amplitudes of 3–85 cm, steepness 0.49 and a 54° spread about the
  direction to shore. The ocean, static mesh and far sea use the blue water
  instances in `/CampestreSanJose/Water`, outside the regenerated course folder.
- **Surf.** The detailed water material `/OpenGolfCourse/Water/M_OceanSurf` extends the engine's
  Water_Material. It is shared: `MI_CampestreOcean` and the Training range's `MI_TrainingRangeOcean` are both instances
  of it, each with its own colours and swell. Its Shoreward breakers and Aerated surf nodes share the water
  clock and estimate distance to shore from depth using the recipe's 1:15 slope.
  Each incoming wave gets a stable pseudorandom arrival offset, height and
  crest profile around a seven-second period. A shallow-water travel time
  approximation slows and compresses the waves as depth decreases. The swells
  steepen from about 130 m out. Individual sections break roughly 44–90 m
  offshore. The crest collapses between 43 and 27 m from shore. Inside 27 m
  only shallow whitewater remains, with no crest displacement. In the last
  9 m, wave strength and position along the beach vary the timing and reach
  of the wash on the sand. Whitewater coverage hides the stepped seabed in
  the shallows. Keep the phase
  and slope in both nodes in sync when tuning. Offshore wind chop combines
  three rotated normal samples to break up distant reflections. The displacement
  is visual and has no collision.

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
[Course Designer](course_designer.md#what-you-need)). Call it `<gis>`: `Saved/Python/CourseGis/Scripts/python.exe`.

1. Prepare the site: `<gis> Plugins/OpenGolfCourse/Scripts/prepare_course_site.py Assets/Data/CourseDesign/CampestreSanJose.json Saved/CourseDesign/CampestreSanJose`.
   It downloads and caches the elevation tiles and the map extract in that folder, outside Git, then applies the
   hole edits in `mapping/edits` (`osm_edits`) to the extract and lays out from `source-edited.osm`. Its summary lists
   the edits applied. Move `source.osm` aside first to fetch the map data again; keep the edits, which are not on
   OpenStreetMap. About 4 minutes.
2. Review it: `<gis> Plugins/OpenGolfCourse/Scripts/review_course_layout.py Saved/CourseDesign/CampestreSanJose`.
   There is no aerial image, so each hole is drawn over shaded relief of the survey.
3. Bake the course field: `<gis> Plugins/OpenGolfSavanna/Scripts/course_turf.py bake CampestreSanJose`.
4. Back up `/CampestreSanJose/Course` to `Saved/CourseDesign/Backups`, empty it apart from `Generated/Tiles`, and build
   with `build_course.py`. Set
   `OPENGOLF_DESIGN_SOURCE` to the prepared folder and `OPENGOLF_DESIGN_DEST` to `/CampestreSanJose/Course`. Run the
   editor with `-RenderOffscreen`, not `-nullrhi`: UE 5.9 can assert building the turf meshes cold without a renderer.
   The build also makes the backdrop and the ocean. It logs a "holds no water" warning for each lake as it is placed,
   before its bed is carved; the lakes fill once the beds are carved.
5. The blades need no step: the recipe's `"blades": "runtime"` makes the build give the terrain area its blade presets,
   and the game places the blades round play. To set them on a built map without a rebuild, run
   `ApplyCourseTurf.py --course CampestreSanJose --blades` through `-ExecCmds="py …"` (about 25 s headless).
6. To rebuild only the backdrop and the ocean on the built map:
   `BuildCourseBackdrop.py --source Saved/CourseDesign/CampestreSanJose --root /CampestreSanJose/Course`.

The build sets the view the editor opens the map at, behind hole 1's back tee looking down the hole. Before
2026-12-15 the map opened at the editor's default view near the world origin, under the ground.

Checks: `ue.ps1 Test -Filter UOpenGolf.Course` covers the round, the surroundings, the practice range
(`UOpenGolf.Course.CampestreSanJose.PracticeRange`: each part mapped and built, a level putting green, no second flag) and
the ocean. Run `UOpenGolf.Course.Water.Ocean` with `-Rendered`, because the plugin
builds no ocean mesh without a renderer.

The rendered review `UOpenGolf.Visual.CampestreSanJose` writes stills to `Saved/Automation/CampestreReview/`. It shoots
hole 17 unless `-CampestreReviewHoles=1,2,3` names others, from above, the tee, the approach and the green.
`-CampestreReviewSpots=515.4:-573.9` adds close looks, from 15 m above and from beside, at points given in the
layout's metres (east:north, as in `source_layout.json`). Check an edge bunker there: the overheads are too far away
to show a strip of grass behind the sand.
