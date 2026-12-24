# Training range

Training plays on the practice range of Club Campestre San José: the mapped range, its tee and the putting green beside
it, with the nearby holes as scenery. The map is `/TrainingRange/Course/L_TrainingRange`, in the base game's
`Plugins/TrainingRange` plugin. It is not a course, so **Courses** never lists it, and it needs no download.

| | |
| --- | --- |
| Site recipe | `Assets/Data/CourseDesign/TrainingRange.json`; it extends `CampestreSanJose.json` |
| Map edits | `Assets/Data/CourseDesign/CampestreSanJose/mapping/edits/range.osc`, beside Campestre's hole edits. The course is built from the same file, so the range is mapped once for both |
| Target line | 240 m (262 yd) down world +X from the tee |
| Flags | One, on the putting green. The range is open; a game adds its own target flag and takes it away again |
| Props | The golf bag, and a blue tee marker on each side of the tee |

## The recipe's `practice_range` block

| Key | Meaning |
| --- | --- |
| `bounds_m` | `[west, south, east, north]`: surfaces wholly inside are built; everything else is left out |
| `tee_m`, `target_m` | The tee, and the far end of the target line. The map's projection is turned so this line is world +X, which the wind, the aim and the games measure from |
| `cup_near_m` | The putting green's cup goes on the flattest spot near here, at least 4 m from the edge |

The slopes that the putting green (`green_slope`) and the tee (`tee_slope`) are levelled
to come from Campestre's own `practice_ground` block, so the ground is the same on both maps.

`practice_range.py` finds the range by its tags in the map data: `tee=range_tee` on the tee, `fairway=range` on the
range's fairway and `green=range_green` on the putting green. Element ids change as hole edits are added, so they are
not used.

Two rules apply to the range, here and on the course:

- **Levelled ground.** The survey's putting green slopes 12 % (median), where no putt would stop. `ground_levelling.py`
  keeps the green's shape but scales its relief down to 1.75 %, and the tee's to 1 %, then blends both into the ground
  around them. The green moves by at most 0.95 m and the tee by 0.56 m. `levelled.json` in the prepared folder records it.
- **Rough inside the fairway.** The rough round the tee lies inside the range's fairway, so it is drawn over the fairway
  and under the tee.

## The grass on the range

Two things differ from the shared course turf. No fairway on this map has mowing passes: both pass tones are the light
one (`course_turf.UNMOWN`), on the ground and the blades, the nearby holes included. And the hitting area is worn.

### The worn hitting area

The range's tee is olive grass worn to sand, as on a real practice tee: about a third of the ground is bare along the
hitting line, thinning to scattered scrapes at the front and back. It still plays as fairway, and the tees of the holes
round it are not worn. The grass between is a blend: pale, thin turf beside the sand and darker patches away from it.

Noise decides only where each kind of ground lies. What you see close up comes from three ground scans, each covering 1.4 to
2 m, so their blades and clods stay larger than a pixel from standing height; the shared turf's own 50 cm bake averages out
to flat green there. Sand fills the hollows between the blades first, so its edges are ragged. There are no 3D blades.

- **Settings.** [tee_wear.py](../../Plugins/OpenGolfSavanna/Scripts/tee_wear.py) holds the colours, the hitting line, the
  thresholds that set how much is bare, the patch sizes, the pale and dark blend and the scans (`SCANS`). `test_tee_wear.py` checks them.
- **Material.** `M_TrainingRange_WornTee` is this map's own copy of the shared `M_CutTurfSurface` with the wear laid over it,
  so no other course changes.
- **Scans.** Short turf, bleached thin turf and cloddy bare ground, recoloured to the settings' tones. To make them again, run
  `FetchPolyHaven.py withered_grass farm_soil`, `FetchAmbientCG.py Grass004` and `PrepareTeeScans.py` (NumPy and Pillow),
  then apply. Their sources and licence are in the plugin's
  [notice](../../Plugins/TrainingRange/NOTICE.md).
- **Apply a change.** In the editor, with Play stopped:
  `py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course TrainingRange --look`. It backs up the old
  assets to `Saved/TurfAssetBackups` and logs `OPEN_GOLF_COURSE_LOOK_COMPLETE`. A full rebuild applies it too. Run it again
  after a change to the shared turf material.

## Rebuild it

Run from the project folder, with the editor closed. `<gis>` is `Saved/Python/CourseGis/Scripts/python.exe`
([what you need](course_designer.md#what-you-need)).

1. Prepare: `<gis> Plugins/OpenGolfCourse/Scripts/prepare_course_site.py Assets/Data/CourseDesign/TrainingRange.json Saved/CourseDesign/TrainingRange`.
   For a fresh folder, copy `source.osm` from `Saved/CourseDesign/CampestreSanJose` first, so the hole edits fit.
2. Review: `<gis> Plugins/OpenGolfCourse/Scripts/review_course_layout.py Saved/CourseDesign/TrainingRange` writes
   `review/range.png` and `review/range_tee.png`.
3. Bake the turf field: `<gis> Plugins/OpenGolfSavanna/Scripts/course_turf.py bake TrainingRange`.
4. Empty `Plugins/TrainingRange/Content/Course` and build with `build_course.py`, with `OPENGOLF_DESIGN_SOURCE` set to
   the prepared folder and `OPENGOLF_DESIGN_DEST` to `/TrainingRange/Course`, using `-RenderOffscreen`.
5. Finish it: `PlacePracticeProps.py` stands the flag, the golf bag and the tee markers on the built ground, then
   `ApplyCourseTurf.py --course TrainingRange --blades` bakes the blades. The holes round the range get none. Wait
   until the opened map's ground answers traces (`OpenGolfTerrainArea.ground_at`): about 100 frames, or several hundred
   the first time a new build is opened, while its meshes compile.

## Check it

- `ue.ps1 Test -Filter UOpenGolf.Range.Practice` checks the map: one flag, the open range, putts on the levelled green, the
  games, the props, blades on the range only, and that it needs nothing from a course pack.
- `ue.ps1 Test -Filter UOpenGolf.Visual.TrainingRange -Rendered` saves 14 pictures in `Saved/Automation/TrainingRangeReview`.

When more Campestre holes are mapped, the same steps bring them into the view.
