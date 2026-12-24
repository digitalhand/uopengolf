# Course turf recipe

This is how to build the project's turf on any course: a fairway mown in passes, a raised first cut, a tufted
primary rough, and a green collar. Each cut has a crisp edge.

[Turf workflow](TurfWorkflow.md) is the dated log of how this look was reached, with captures and rollbacks. This page
is the recipe. Read it first when you put turf on a new course or fix a turf edge or colour. The course layout under
the turf (fringe rings, the fairway's gap before them, bunker clearances) follows the
[map building standard](CourseDesign/map_building_standard.md).

## Two ways to draw a course

- **From map data.** Every shipped course, and the Training range, is built in ground squares from its mapped outlines
  ([A course built in squares](#a-course-built-in-squares)).
- **From splines.** A level can draw its surfaces with spline boundaries instead: the turf follows each edit within a
  few seconds. No shipped map does today. See [Turf boundaries](TurfBoundaries.md).

## Target look

The owner's screenshots of 2026-12-01, from the hand-designed range that was Training then, show the target. The jagged lines visible in them were fixed the same
day (see [Edges](#edges)).

![Fairway mown in passes, the raised first cut, then the primary rough](Images/Turf/TrainingFairwayFirstCutRough.jpg)

*Fairway mown in light and dark passes (right), the 1.5 m first cut of 34 mm grass (middle), then the primary rough
(left). The first cut reads as a step because the sun casts contact shadows at its foot.*

![Green collar meeting the primary rough](Images/Turf/TrainingGreenRough.jpg)

*Green and collar (left) meeting the primary rough (right). The rough's blades catch the light one by one, and it
keeps visible blades well into the distance.*

What makes the look:
- **One hue.** Every cut shares one hue and differs only in lightness. Green and tee are the lightest,
  then the fairway passes and fringe, then the rough and first cut.
- **Height steps.** Fairway 15 mm, first cut 34 mm, rough 66–100 mm. Contact shadows at the foot of each taller cut
  make the steps read.
- **Tufted rough.** About half the blades grow in tufts. The blades stand upright and bend near the tip. Scattered
  larger tufts break up the far rough.
- **Crisp edges.** Every grass line follows the course's smooth outlines, not the placement tiles.
- **Passes on the fairway only.** Never mow lines on rough, on any course. Training's fairways have none.

## Look specification

`test_course_turf_doc.py` checks every row of this table against the code: the **Code value** column must equal the
**Source**. When you change one of these constants, update its row. When you change a row, change the code.

| Item | Value | Source | Code value |
| --- | --- | --- | --- |
| Fairway blade height | 15 mm | `turf_rules.SURFACES['Fairway'].height` | `.015` |
| Green collar blade height | 20 mm | `turf_rules.SURFACES['Collar'].height` | `.020` |
| First cut blade height | 34 mm | `turf_rules.TRAINING_FIRST_CUT.height` | `.034` |
| First cut tip limits | 32–36 mm | `turf_rules.TRAINING_FIRST_CUT.height_limits` | `(.032, .036)` |
| First cut width | 1.5 m from the fairway | `training_turf.FIRST_CUT_WIDTH_M` | `1.5` |
| Primary rough blade tips | 66–100 mm | `turf_roughs.ROUGHS['Primary'].blade_mm` | `(66, 100)` |
| Primary rough tufts | 74–103 mm, placed at ×1.0–1.1 | `turf_roughs.ROUGHS['Primary'].tuft_mm` | `(74, 103)` |
| Rough blade clumps | 40–72 blades every 12 cm | `turf_rules.ROUGHS['RoughPrimary'].clump_blades` | `(40, 72)` |
| Rough rise | from 35% to full height over 0.9 m | `training_turf.GATE_ON` | `(1.0, 1.5, .9, .35)` |
| Rough band | 12 m from play | `training_turf.ROUGH_BAND_M` | `12.0` |
| Rough blade draw distance | 60 m | `turf_roughs.BLADE_CULL_M` | `60` |
| Tuft draw distance | 150 m | `turf_roughs.TUFT_CULL_M` | `150` |
| Tuft spacing | at least 0.8 m apart | `turf_roughs.TUFT_SEPARATION_M` | `.8` |
| Tufts start | 0.6 m past the first cut | `turf_roughs.TUFT_START_M` | `.6` |
| Hue, linear R/G | 0.55 | `training_turf.HUE['RG']` | `.55` |
| Hue, linear B/G | 0.24 | `training_turf.HUE['BG']` | `.24` |
| Linear green per cut | fairway passes .124 / .096, first cut .060, rough .068, collar .100, green .141, tee .140 | `training_turf.GREEN` | `{'FairwayLight': .124, 'FairwayDark': .096, 'FirstCut': .060, 'Rough': .068, 'Collar': .100, 'Green': .14126329114027164, 'Tee': .140}` |
| Primary rough lightness | ×0.93 on the rough tone | `turf_roughs.ROUGHS['Primary'].lightness` | `.93` |
| Rough blade normal | 72% straight up, the rest the blade's own | `turf_roughs.LOOK['BladeNormalUp']` | `.72` |
| Rough blade sheen | specular 0.12 | `turf_roughs.LOOK['Specular']` | `.12` |
| Rough blade roughness | 0.78 | `turf_roughs.LOOK['Roughness']` | `.78` |
| Dry rough blades | 3% | `turf_roughs.LOOK['BladeDryShare']` | `.03` |
| First cut blade normal | 85% straight up | `training_turf.BLADES['FirstCutTraining']['BladeNormalUp']` | `.85` |
| Far rough shade | to 78% between 40 and 120 m | `training_turf.FAR_ROUGH` | `{'RoughFarShadeStartCm': 4000.0, 'RoughFarShadeEndCm': 12000.0, 'RoughFarShade': .78}` |
| Per-blade edge jitter | ±2.5 cm | `training_turf.EDGE_JITTER_M` | `.025` |
| Ground edge wobble | 3 cm over 70 cm noise | `turf_field.py 'EdgeWobbleM'` | `.03` |
| Edge tile overlap | 5 cm across each outline | `turf_roughs.EDGE_OVERLAP_M` | `.05` |
| Fairway pass width | 3.2 m | `turf_field.py 'FairwayMowingPassWidthM'` | `3.2` |
| Fairway pass contrast | up to 20% darker | `turf_field.py 'FairwayMowingContrast'` | `.20` |
| Contact shadows | 0.04 of the screen, full intensity from the grass | `training_turf.CONTACT_SHADOWS['contact_shadow_length']` | `.04` |
| Judging light | Daylight 0.8 (Sunset); rounds play at 0.5 | `training_turf.REFERENCE_DAYLIGHT` | `.8` |

Source paths are under `Plugins/OpenGolfSavanna/Scripts/`; `turf_rules` is in its `blender/` folder.

Albedos are not rendered colours. The tall rough and the side-lit first cut render lighter than their albedo. The
first cut is therefore authored a little below the rough, and the fairway at about 1.6 times the rough, so that they
render in the order the target shows. Calibrate on captures, not on the numbers (see [Calibrate](#calibrate)).

## Edges

Grass edges follow one rule. **Blades with the mowing fold overlap every outline, and their material draws the
line.**

- **The fold.** Rooted blade meshes store each blade's root in UV1 and UV2. `M_CutTurfBlades` samples the course
  field at the root and folds a blade that grows outside its cut flat onto its root (`turf_shading.BLADE_MOWING_HLSL`,
  behind the `UseBladeMowing` switch). The line therefore follows the field's smooth outlines.
- **The fold only hides blades.** It cannot add blades where no tile was placed. Placement must put tiles on both
  sides of the line.
- **Placement.** Each tiled preset judges its smallest tile at its centre. Judged that way alone, the rough stopped
  on a 12.5 cm staircase and the first cut on a 6.25 cm one (owner screenshots, 2026-12-01). Folded tiled presets
  therefore set `EdgeOverlapM` (`turf_roughs.TILED_EDGE`). A smallest tile is kept when its footprint, grown by the
  overlap, reaches its surface, and the fold trims it.
- **Overlap size.** The overlap must exceed how far the fold moves a line: per-blade jitter plus half the edge
  wobble. `test_training_turf.py` checks this.
- **Clearance.** An overlapping preset needs `BoundaryClearanceM` 0; Unreal rejects the pair otherwise.
- **Unfolded blades.** The fairway (15 mm) and collar (20 mm) blades keep the centre test. They stop up to 4.4 cm
  inside their outline, on ground of the same colour.
- **Ground.** The ground draws every edge per pixel from the same field, so it needs no placement fix.

## The shared turf

Every course's turf comes from the shared assets in `/OpenGolfSavanna/CutTurf`. Rebuild them only to change a blade
mesh, a tone or a blade setting. The scripts are under `Plugins/OpenGolfSavanna/Scripts/`; run the `py` commands in the
editor's Output Log Cmd box with Play stopped, and confirm each step's completion marker in `LogPython`.

1. **Meshes.** `blender --background --python blender/ExportCutTurf.py -- --rooted` exports every rooted family: the
   primary rough, its tufts and the first cut. It backs up `CutTurf.blend` first. Then run
   `py ".../ApplyTrainingTurf.py" --meshes`, which checks each blade root after import.
2. **Materials.** `ApplyTrainingTurf.py --materials` builds the blade fold, per-blade normals and the one-hue tones.
3. **Tones.** `ApplyTrainingTurf.py --palette` re-applies them after any change to a tone or blade setting.
4. **Shore.** `ApplyTrainingShore.py` builds the natural bank's soil and the pond water that courses' lakes use.

### A course built in squares

Hunter Ranch was the first, on 2026-12-01; Club Campestre San José and the Training range followed. Each course is
listed in `course_turf.COURSES` (map and source folder). The course gets child instances of the shared
`/OpenGolfSavanna/CutTurf` instances, bound to its own field.

1. **Field.** Bake it in a shell:
   `python Plugins/OpenGolfSavanna/Scripts/course_turf.py bake <Course>`.
   - It reads the layout as `build_course.py` builds it, with the author's corrections.
   - It writes a 4096² field and its outlines to `Saved/CourseDesign/<Course>/Turf/`.
   - Fairway, fringe, green and bunker take their channels. Tees take none.
2. **Assets.** In the editor, run `py ".../ApplyCourseTurf.py" --course <Course>`.
   - It first checks that the built terrain's outlines match the baked field.
   - It imports the field as `/<Course>/Turf/Textures/T_<Course>_CourseSurfaceField`.
   - It makes the ground instances `MI_<Course>_Turf<Rough|Fairway|Tee|Fringe|Green>`, as children of the shared
     instances and bound to the course field.
   - It makes the blade instances `MI_<Course>_Turf<Family>Blades`.
   - It makes a surface preset for each ground instance, `DA_<Course>_Turf<Surface>`.
   - The tee instance's tee box covers the whole pad, so the ground draws the Tee cut. The tee preset plays as fairway
     and sets `bKeepVegetationOff`, so every blade keeps off tee pads.
   - A practice range in `course_turf.TEE_WEAR` (Training) has a worn, sandy tee on its own copy of the shared material
     ([The worn hitting area](CourseDesign/training_range.md#the-worn-hitting-area)). Its
     fairways have no mowing passes (`course_turf.UNMOWN`). `--look` applies only these two.
3. **Recipe.** List the presets and `MPC_TurfMowing` in the site recipe's `turf` block
   (`course_turf.recipe_turf(<Course>)` gives it):

   ```json
   "turf": {"surface_presets": {"rough": "/<Course>/Turf/Presets/DA_<Course>_TurfRough.DA_<Course>_TurfRough", ...},
            "mowing_collection": "/OpenGolfSavanna/CutTurf/Materials/MPC_TurfMowing",
            "blades": "runtime"}
   ```

   Then prepare and build the course again. `build_course.py` reads the block through `course_recipe_turf.py`, so
   every rebuild keeps the look. A surface without an entry keeps the course kit's preset: the bunkers keep the kit's
   sand. The base game always cooks the kit, so a course pack can use it. Any preset from elsewhere must also be in the
   base game or in the course plugin (see [Course packs](Releases.md#course-packs)).
4. **Mowing.** The range writes each hole's tee-to-cup direction when the hole starts (`SetCourseHole`).
5. **Blades.** The recipe's `"blades"` says how they are made (`course_recipe_turf.blades`):
   `py ".../ApplyCourseTurf.py" --course <Course> --blades` follows it, and saves the map.
   - **Presets.** Either way the blades are `course_turf.BLADE_PRESETS` with the course's blade materials
     (`course_turf.blade_remap`). These are the shared presets as judged on Hunter Ranch on 2026-12-01.
     - The tee box preset is left out, because tee pads keep every blade off.
     - The edge-folded collar is replaced by the unbound collar, because the course has no spline boundaries to fold
       along.
   - **`"runtime"` (Campestre and Hunter Ranch, since 2026-12-21).** The terrain area keeps the presets and materials
     (`TurfPresets`, `TurfMaterials`), and the game places the blades by 64 m square round the camera, the ball and the
     hole while it runs (`FOpenGolfTurfStreamer`, see the
     [OpenGolfCourse reference](../Plugins/OpenGolfCourse/Docs/Reference.md#course-turf-placed-while-playing)). The
     map holds none: Campestre's went from 951 MB to 14.5 MB, Hunter Ranch's from 599 MB to 7.2 MB.
     - `--blades` sets the presets and takes out any baked blades. `build_course.py` sets them itself, and a Course
       Designer edit needs nothing more, because the blades follow the ground as it is.
     - The loading screen waits for the blades round the first tee and along the hole ("Placing the grass", about
       6 s on Campestre).
     - A practice range can't: only the bake keeps its blades to its own surfaces.
   - **`"baked"` (the default; Training).** Everything below is about baked blades. `--bake-blades` bakes them whatever
     the recipe says, to compare.
   - **Actors.** Each 64 m square with blades becomes one actor, `CourseTurf_Tile_<x>_<y>`, in the Outliner folder
     `Terrain/CourseTurf`. The range's 3D grass switch hides them. The run saves the map.
   - **Ground.** Blades are grounded by traces, which answer only once the map has ticked after opening.
     - In an open editor, this is never a problem.
     - A headless script must wait a few editor ticks after `load_level`.
     - A bake whose blades find no ground fails and keeps the previous blades.
   - **Hunter Ranch (2026-12-03).** 4.43 million blades in 175 actors, placed in 202 s. The map is 574 MB.
   - **When to run it again.**
     - After every full course rebuild, which makes a new map.
     - After a Course Designer edit, which rebuilds a square's ground but not its blades.
   - **Removing.** `--remove-blades` takes the blades out.
   - **Preview.** `--preview-hole N` places the same blades within 70 m of hole N's line only. It grows the map by
     about 100 MB, so take it out with `--remove-preview`.

Shared by every course:
- the `TrainingTurf` gate, which is one global collection value;
- `ROUGH_BAND_M` and the first cut width.

Contact shadows on the course's sun are not set.

[Hunter Ranch turf](CourseDesign/course_turf_hunter_ranch.md) records the design, the measurements and what was built.

## Calibrate

Judge the look on editor captures at fixed views, in the judging light (`ApplyTrainingTurf.py --light reference`),
and in the day light (`--light day`).
- **Views.** Keep the same heights and distances from course to course: across a fairway, close on an edge, along the
  fairway's edge, the green's approach, low in the rough, the rough at eye height, and the tee.
- **Measure.** Take sRGB means of fixed boxes on each cut.
- **Targets:**
  - hue about 83°;
  - linear R/G about 0.55;
  - fairway ÷ rough lightness 1.2–1.3;
  - the first cut between the fairway and the rough, nearer the rough.
- **Tune.** Change a rough's `lightness` first; the primary rough's 0.93 took three passes ([Rough kit](TurfWorkflow.md#rough-kit--2026-11-30)). Change `training_turf.GREEN` only to move a whole cut. Re-apply with `--palette`; it needs no rebuild.

## Validate

Follow [Rendered and hardware checks](Testing.md#rendered-and-hardware-checks) and [Evidence](Testing.md#evidence). For turf:
- **Script tests:** `python -m unittest discover -s Plugins/OpenGolfSavanna/Scripts -p "test_*.py"`, plus the
  `blender` folder.
- **Unreal tests:** `UOpenGolf.Course.Terrain.TiledGrass` and `TiledGrassEdgeOverlap`, then the range terrain tests.
  Run them in one editor only.
- **Before and after captures** at the calibration views and at every edge you changed.
- **Shimmer.** Stationary sequences at the edge and close up, compared with `Assets/Scripts/grass_stability.py`, a
  slow pan along each edge, and `UOpenGolf.Visual.RangeTerrain` in Play. Report any case not run as unverified.
- **If the rough shimmers:** lower `BladeNormalUp` and `Specular` first, then the contact-shadow length.
- **Also check:** the ball's visibility in each rough, and GPU time.

The rooted families' partial normals, sheen, fold and contact shadows are an owner-approved exception to the
straight-up-normal rule (2026-11-30). They count as unvalidated until their Play shimmer run is recorded in
[Phase status](PhasesStatus.md).

## Rules

- Never mow lines on rough, on any course. Only the fairway is mown in passes. Green stripe contrast stays zero.
- Name every asset by [Content naming](ContentNaming.md). Generic kit names (`RoughPrimary`) carry no course name.
- Do not copy OpenTeeGolf code, meshes or textures. Only techniques and numbers were studied.
- Keep Blender sources outside the repository under the art root.

## Glossary

| Word | Meaning |
| --- | --- |
| First cut | The 1.5 m band of 34 mm grass beside the fairway (`FirstCutTraining`). It plays as rough. The owner and Phase status also call it the **collar**. |
| Collar (in code) | The green fringe: `Collar` blades, `training_turf.GREEN['Collar']`, physics `Fringe`. |
| Fold | The blade material's fixed vertex offset that lays a blade flat when its root is outside its cut. |
| Field | `T_<Course>_CourseSurfaceField`: signed distances to fairway, green, fringe and sand, baked from the outlines. |
| Rooted family | A blade family whose meshes store blade roots, so it can use the fold. |
| Gate | `MPC_TurfMowing.TrainingTurf`: on, first-cut width, rough rise, rise start. |
