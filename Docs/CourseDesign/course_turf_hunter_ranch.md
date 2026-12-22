# Hunter Ranch turf: design

> A dated design record. "Training" on this page is the Training map of that time, the model hole in
> `Plugins/OpenGolfSavanna/Scripts/savanna_hole.py`. The [Training range](training_range.md) replaced it, and its map and
> the savanna desert mask were deleted on 2026-12-21. The current recipe is [Course turf](../CourseTurf.md).

Status, 2026-12-03:
- **Ground.** The whole course has the Training ground look: fairway passes, the first cut, the collar, fine tee pads
  and the one-hue rough. The owner accepted its colours ("Color, collar, rough color looks good").
- **Blades.** The owner asked on 2026-12-03 why the course shows texture only, close up. The answer: the map had no
  blades, because the hole 1 preview had been removed on 2026-12-01.
  - The owner chose to bake blades over all 18 holes, as Training's are, instead of runtime placement.
  - `ApplyCourseTurf.py --blades` does it; see [section 6](#6-blades).
  - Baked on 2026-12-03: 4,430,681 blades in 175 square actors. The map grew from 1.5 MB to 574 MB.
  - **Since 2026-12-21 the blades are placed while playing** (the project audit's phase 4): the same presets and
    scatter, by square round play. The map is 7.2 MB again. See [section 6](#6-blades).
- **Tests and docs.** The docs are updated, and `UOpenGolf.Course.Terrain.CourseTurf` tests the bake. Captures,
  shimmer and GPU time on the course are next.
- **Details.** See [As built](#as-built--2026-12-01) and
  [Phase status](../PhasesStatus.md#hunter-ranch-turf-ground-look-and-hole-1-blade-preview--2026-12-01).

The goal is to give Hunter Ranch the Training turf described in the [course turf recipe](../CourseTurf.md): a fairway
mown in passes, a raised 1.5 m first cut, the tufted primary rough, and a green collar, all with crisp edges. This page
records what stood in the way, the measurements, the owner's decisions, what was built and the order of work.

## Owner decisions · 2026-12-01

1. **Fringe.** Add 2 m fringe rings around every green.
2. **Tees.** Tees are finely cut, with no first cut round them and no blades on them. The tee channel first chosen
   was not needed; see [section 3](#3-tees).
3. **Blades.** Bake them into the map over the whole course, one actor per 64 m ground square, as Training's are
   baked (2026-12-03). This replaces the decision of 2026-12-01 to place them at runtime near the current hole.
4. **Rough.** Primary.
5. **Order.** The owner approves the look before tests and docs are written ("Add the assets to the turf so I can
   visually approve before updating anything else").
6. **Grass on tee pads.** Keep it off them with a flag on the tee's surface preset. Training's own tee box is a single
   5 m square, which can't mark 60 mapped pads. The owner asked why it isn't done as on Training, then kept the flag.

## Where the course started

Recorded on the morning of 2026-12-01, before the turf work. Each gap below is closed in [As built](#as-built--2026-12-01),
except blade placement.

Hunter Ranch is built in 64 m ground squares (`OpenGolfTerrainTiles`): 460 squares, 722 meshes, an 84 MB Linux pack.
`build_course.py` gives every square the course kit's surface presets
(`/OpenGolfCourse/Terrain/Presets/DA_TerrainSurface_*`). A constrained triangulation splits each square along the
region outlines, so ground surfaces already follow the outlines exactly.

The layout below was computed on 2026-12-01 from `Saved/CourseDesign/HunterRanch/source_layout.json`. That file holds
the cleaned outlines the course is built from. The author's corrections (`Assets/Data/CourseDesign/HunterRanch/`)
move two holes' tees and change no region.

| Surface | Regions | Edge | Area | Outline vertices |
| --- | --- | --- | --- | --- |
| Fairway | 81 | 12,752 m | 139,650 m² | 9,161 |
| Tee | 60 | 1,831 m | 3,329 m² | 1,309 |
| Green | 25 | 1,832 m | 9,689 m² | 1,637 |
| Bunker | 62 | 2,687 m | 7,578 m² | 2,975 |

In all, 228 regions, 15,082 vertices and 19.1 km of play edge, inside a 1,099 × 865 m box. Training, for comparison,
has 917 m of edge bordering its rough.

What the Training turf needs that Hunter Ranch lacks:
- **A course field.** `T_CourseSurfaceField` covers only Training. Every `MI_Turf*` instance is bound to it.
- **Collar regions.** Hunter Ranch has no fringe. `course_layout.DRAW_ORDER` is fairway, tee, green, bunker. Where
  a fairway crosses a green or tee, the fairway grows a 0.5 m band around it. That band is fairway, not a separate
  region.
- **A tee treatment.** Tees are fairway polygons, so they would be mown in passes and grow a first cut. The field
  holds one analytic tee box (`TeeBoxM`), and Hunter Ranch has 60 tee pads.
- **A per-map switch.** `MPC_TurfMowing.TrainingTurf` is the saved default of one global collection. No C++ writes it.
- **Rough ground without desert.** `MI_TurfRough` blends into savanna desert through `T_SavannaRoughMask`.
- **Blade placement.** Scripted placement refuses courses built in squares (see
  [Course vegetation, Limits](course_vegetation.md#limits)), and each preset is capped at 100,000 tiles.

## As built · 2026-12-01

### Scripts

- **`course_turf.py`.** Pure Python, in `Plugins/OpenGolfSavanna/Scripts/`.
  - It names the course's assets and bakes the field:
    `python3 Plugins/OpenGolfSavanna/Scripts/course_turf.py bake HunterRanch`.
  - The bake reads the layout as `build_course.py` builds it, with the author's corrections. It writes the field and
    its outlines (`course-field.json`) to `Saved/CourseDesign/HunterRanch/Turf/`, outside Git.
- **`ApplyCourseTurf.py`.** In the editor, `py ".../ApplyCourseTurf.py" --course HunterRanch`:
  - checks that the open terrain's outlines match the baked field;
  - imports the field with Training's settings;
  - makes the course's material instances and surface presets under `/HunterRanch/Turf`.

  It changes nothing under `/OpenGolfSavanna`.
- **`course_recipe_turf.py`.** In `Plugins/OpenGolfCourse/Scripts/`, it reads the site recipe's `turf` block
  (`Assets/Data/CourseDesign/HunterRanch.json`).
  - `build_course.py` takes each surface's preset from that block, falling back to the course kit's.
  - It sets `RangeSettings.turf_mowing` to the block's mowing collection, so a rebuild keeps the look.
- **`turf_shading.configure_field`** takes a field texture; Training's stays the default.

### Content

Everything is in `Plugins/HunterRanch/Content/Turf/`, 1.0 MB, named by [Content naming](../ContentNaming.md).

| Surface | Preset | Material (child of) | Plays as | Own settings |
| --- | --- | --- | --- | --- |
| Rough | `DA_HunterRanch_TurfRough` | `MI_HunterRanch_TurfRough` (`MI_TurfRough`) | Rough | `CourseMask` `T_WhiteMask`, `NativeOnly` 0: no savanna desert |
| Fairway | `DA_HunterRanch_TurfFairway` | `MI_HunterRanch_TurfFairway` (`MI_TurfFairway`) | Fairway | — |
| Tee | `DA_HunterRanch_TurfTee` | `MI_HunterRanch_TurfTee` (`MI_TurfFairway`) | Fairway | A tee box covering the whole pad; `bKeepVegetationOff` |
| Fringe | `DA_HunterRanch_TurfFringe` | `MI_HunterRanch_TurfFringe` (`MI_TurfCollar`) | Fringe | — |
| Green | `DA_HunterRanch_TurfGreen` | `MI_HunterRanch_TurfGreen` (`MI_TurfGreen`) | Green | — |
| Bunker | The course kit's sand preset | — | Sand | — |

- **Binding.** Every instance is bound to the course field, its bounds, and the terrain area's origin and forward.
  Every instance except the tee's has an empty tee box.
- **Blade instances.** The five blade instances, `MI_HunterRanch_Turf<Family>Blades`, are children of Training's
  `MI_Turf<Family>Blades` for Fairway, Collar, FirstCutTraining, RoughPrimary and RoughPrimaryTuft. They are bound the
  same way.
- **Field.** `T_HunterRanch_CourseSurfaceField` is 4096² with 8-bit channels and is uncompressed.
  - It covers x −380.5 to 736.8 m and y −436.5 to 444.2 m in terrain metres (+X east, +Y south). That is
    1,117 × 881 m, with texels of 27 × 22 cm.
  - Its channels are fairway, green, fringe and sand. Tees have none.
- **Gate.** Hunter Ranch's instances read the same global `MPC_TurfMowing.TrainingTurf` gate as Training, which is
  saved on. No per-map switch is needed while every map uses the look.

### Course rebuild

- **Before the rebuild.** The course's layout was prepared again offline, so `recipe.json` carries the `turf` block.
  The old content is backed up in `Saved/CourseDesign/Backups/20261201-145019-before-turf-rebuild/`.
- **The rebuild.** It made 460 ground squares, 254 regions and the lake, with the Hunter Ranch presets. The 6
  hand-placed trees were restored afterwards.
- **Load time.** Ground squares now get a distance field at `DistanceFieldResolutionScale` 0.05
  (`TileDistanceFieldResolutionScale` in `OpenGolfTerrainBuilder.cpp`). See [section 8](#8-editor-load-time).

### Blade preview on hole 1

Built on 2026-12-01 to judge the blades before any course-wide placement existed. The whole-course bake of 2026-12-03
([section 6](#6-blades)) has replaced it; it stays as an optional tool for reviewing one hole. It saves the blades in
the map:
- **Command.** `py ".../ApplyCourseTurf.py" --course HunterRanch --preview-hole 1` places Training's five sample
  presets within 70 m of the line from the hole's tees through its aim points to the cup.
  - The presets are `DA_TurfFairwayTrainingGrass`, `DA_TurfCollarGrass`, `DA_TurfFirstCutTrainingGrass`,
    `DA_TurfRoughPrimaryGrass` and `DA_TurfRoughPrimaryTuftGrass`.
  - Their blade materials are swapped for Hunter Ranch's.
- **Code.**
  - `UOpenGolfTerrainBuilder::PlaceTurfPreview` scatters each preset per 64 m square, on a terrain window
    (`UOpenGolfTerrainDefinition::MakeWindow`). The window holds only the regions near the square, so each cell
    tests a few regions instead of 254.
  - Blades rest on the ground meshes, which are traced.
  - They are instanced-mesh actors with the editor bake's settings, labelled `TurfPreview_<Preset>_NN` in the
    Outliner folder `TurfPreview/Hole_01`.
- **Hole 1.** 30 squares; 857,049 blades in 17 actors, placed in 26 s.
- **Map size.** The map grows from 1.5 MB to 111 MB. Take the preview out before the map is committed:
  `--remove-preview` (`RemoveTurfPreview`), or rebuild the course.
- **Removed.** At the owner's request the same day, the preview was removed headless: 17 actors, and the map is back
  to 1.5 MB with no preview actors.
- **Training's presets.** The preview first writes Training's grass presets in full (`ApplyTrainingTurf.presets()`),
  which includes the edge overlap. Training's placed grass is unchanged until its next `--placement` run.

## Measurements · 2026-12-01

These were local runs on the outlines above, with fairway and tee baked as FAIRWAY and bunker as SAND. They wrote no
content. The scripts and raw results are kept outside Git in `Saved/CourseDesign/HunterRanch/TurfMeasurements/`.

### Field bake

`turf_mask.py` now measures only the outline segments within each channel's range of each 64-texel block. Farther
segments only ever produce the clamped value, so the output is unchanged.
- Training's field bakes in 0.3 s instead of 39.3 s.
- The result is byte-identical to the saved `T_CourseSurfaceField.tga`.
- `--size WIDTH HEIGHT` sets the field size.

| Hunter Ranch field | Bake | Peak memory | Before culling (estimated) |
| --- | --- | --- | --- |
| 4096 × 4096 | 1.7 s | 116 MB | 28 min |
| 8192 × 8192 | 3.7 s | 1.3 GB | 113 min |

### Field accuracy

**Method.** Points were sampled every 5 cm along every outline and along the fairway's 1.5 m line (the first cut's
outer edge) and 2.4 m line (the top of the rough's rise). At each point, the field was decoded the way the GPU reads
it: bilinear, mip 0, 8-bit. The result was compared with the exact polygon distance.

**BC7 encoder.** BC7 used the engine's Intel ISPC encoder, limited to modes 4–6. That is an upper bound on BC7's
error. Unreal's own Oodle encoder was not measured.

Errors in cm:

| Option | Texels | GPU memory with mips | Compressed size | Outline p95 / max | 1.5 m line p95 / max | 2.4 m line p95 |
| --- | --- | --- | --- | --- | --- | --- |
| 4096², 8-bit RGBA | 27 × 22 cm | 85 MB | 2.5 MB | 0.76 / 9.0 | 0.73 / 11.9 | 2.24 |
| 8192², 8-bit RGBA | 14 × 11 cm | 341 MB | 9.6 MB | 0.71 / 4.1 | 0.71 / 6.0 | 0.72 |
| 4096², BC7 | 27 × 22 cm | 21 MB | 0.8 MB | 2.75 / 17.1 | 2.54 / 17.8 | 2.65 |
| 8192², BC7 | 14 × 11 cm | 85 MB | 3.1 MB | 2.00 / 9.6 | 1.97 / 9.2 | 1.58 |

The outline column is the fairway and tee outline. Compressed size is zlib's, a stand-in for the pack's compression.

At 4096² with 8-bit RGBA:
- Green outlines measure 0.51 / 3.6 cm (p95 / max) and bunker outlines 0.72 / 4.5 cm.
- Errors over 4 cm cover 3.7 m of the 14.6 km of fairway and tee outline. All of them lie within 0.5 m of a vertex
  where the outline turns sharply (median 71°), so those corners are rounded by up to 9 cm.
- On the 1.5 m line, errors over 4 cm cover 7.7 m. They lie where two first cuts meet, and no line is drawn there.
- The 2.4 m line's 2.2 cm p95 comes from the clamp at the fairway channel's 2.5 m range. That line has no visible
  edge.

**Recommendation.** Use one 4096² 8-bit RGBA field, uncompressed like Training's.
- BC7 misses the 1.5 cm p95 target at both sizes.
- 8192² costs four times the memory for corners and meeting lines that show no edge.
- The page atlas is not needed.

### Fairway gaps between holes

Fairways were matched to holes by the hole route that runs inside them.
- 59 of 81 fairways have a route inside.
- The other 22 went to the nearest route, 5–82 m away. Their holes need the author's check before a direction
  texture is baked.

The smallest gaps between fairways of different holes:
- 5.35 m between holes 10 and 15 (two fairways with no route inside);
- 11.6 m between holes 6 and 8;
- 17 m or more for every other pair.

A tee pad of hole 11 sits 4.3 m from a hole 16 fairway, but tees will not be mown in passes.

A point-sampled direction texel must be narrower than the gap ÷ √2. At 2 m, a texel separates every pair: 558 × 441
texels, about 0.5 MB at 8 bits per channel for X and Y. A 4 m texel does not separate the closest pair.

### Bytes per instance

The installed build of 2026-11-30 cooks `L_SavannaRange.umap` to 10.75 MB after Oodle compression. That covers the
map's 170,352 grass instances and everything else in the map, so each instance ships in at most 63 bytes. Baking
2.7–3.5 million instances would add at most 170–220 MB.

### Not measured

- **Placement time.** No log of the 2026-11-30 `--placement` run was kept. The hole 1 preview took 26 s for 30
  squares in the editor, all on the game thread and with ground traces. That is not a runtime figure.
- **Vertex-shader sampling.** This needs an editor. No editor was running, and none was started.

## 1. Course field

One 4096² 8-bit RGBA texture over the course box. With fringe rings it uses all four channels: fairway, green, fringe
and sand.

Built (2026-12-01):
- **Bake.** `course_turf.py bake HunterRanch` bakes it through `turf_mask.py` at 4096².
- **Import.** `ApplyCourseTurf.py` imports it as `/HunterRanch/Turf/Textures/T_HunterRanch_CourseSurfaceField`, as
  `TC_VectorDisplacementmap` with simple-average mips and clamped addressing, like Training's.
- **Re-bake.** Bake again after any outline change. `ApplyCourseTurf.py` refuses a field whose outlines differ from
  the built terrain's.

## 2. Collar (green fringe)

Decided: 2 m fringe rings, built like Training. The owner made this the
[map building standard](map_building_standard.md) for every course on 2026-12-01.

Built in `course_layout.clean_regions` (2026-12-01):
- **Ring.** Each green grows a 2 m fringe ring. Beside a mapped bunker or tee it narrows to stay 1.5 m clear, but never
  below 0.5 m. Bunkers and tees are not moved.
- **Fairway.** The fairway stops 1 m short of the ring, as on Training (`savanna_hole.FAIRWAY_GAP_M`). It no longer
  grows a 0.5 m band around the green. The strip shows as first cut and plays as rough.
- **Order.** Draw order is fairway, tee, fringe, green, bunker, matching `turf_mask.LAYER_ORDER`.
- **Wiring.** `build_course.PRESETS`, `course_corrections.SURFACES` and `review_course_layout.py` know the fringe.

Hunter Ranch's layout was prepared again on 2026-12-01, offline from the cached map data. The earlier files are backed
up in `Saved/CourseDesign/Backups/`. The result:
- 25 rings, with 3,916 m² of fringe.
- 21 approach fairways now end 0.98–0.99 m from the ring. The other 4 greens lie 9–26 m from any fairway.
- Two rings narrow to 0.5 m beside bunkers 1.1 m and 1.8 m from their greens. Four narrow to 0.8–1.4 m. The other 19
  are 1.9–2.0 m wide.
- Greens, bunkers, tees and cups are unchanged. Fairway regions went from 81 to 82, because one fairway split.

The layout review reports the same tee notes on holes 2 and 10 as before. The author's corrections move those holes'
tees.

The Unreal course was rebuilt from this layout the same day. Every `UOpenGolf.Course` test passes on it; see
[Phase status](../PhasesStatus.md#map-building-standard-and-hunter-ranch-fringe-rings--2026-12-01).

## 3. Tees

Decided: finely cut tees with no first cut round them and no blades on them, as on Training.

**What Training does.**
- Training's tee is the ground mesh drawn in the Tee tone, the lightest cut, with the collar's textures. No blades are
  placed on it.
- Its terrain's tee box (`LevelTeeCenterM`, `LevelTeeHalfSizeM`) does two jobs: it levels the ground, and it clears
  grass from a single 5 m square lined up with the terrain's axes.
- The blade material also lays flat any blade inside that square.

**Built for Hunter Ranch (2026-12-01).** No tee channel was needed.
- **Own preset.** Tees have their own preset, `DA_HunterRanch_TurfTee`, which plays as fairway.
  `BuildCourseTile` gives it its own mesh in each square (`SM_Fairway_Tile_<x>_<y>_02`).
- **Look.** The tee's material is a child of the fairway turf whose analytic tee box covers everything, so the
  ground shader draws the Tee cut over the whole pad.
- **Field.** Tees are not in the field.
- **No grass.** The tee preset sets `bKeepVegetationOff`.
  - Scatter keeps every preset off such regions, through `UOpenGolfTerrainDefinition::KeepOutDistance`, exactly as it
    keeps off Training's tee box. That covers tiles, random points and boundary strips, and the rough's height taper
    uses it too.
  - Training's tee box can't do this here: it is one square, and Hunter Ranch has 60 pads of about 10 × 9 m, each
    turned to face its hole.
  - Without the flag, fairway blades filled the pads, because placement goes by play surface and tees play as
    fairway.
- **Tee complexes.** 53 of the 60 pads have every outline point inside a mapped fairway. So the fairway's passes and
  its first cut run round that fairway, not round the pad. The other 7 pads reach past their fairway into the rough.

**Difference from Training.** Training's blade material folds blades that cross into its tee box. Hunter Ranch's
field has no tees, so blades end at a pad's edge in steps of the smallest tile, as fairway blades already do at every
fairway edge.

## 4. Turf switch and mowing direction

**Direction (done, 2026-12-01).**
- `SetCourseHole` now calls `ApplyTurfMowing`, so each hole's fairway is mown along its tee-to-cup line.
- `UOpenGolf.Range.CourseHoleMowing` covers it and passes.
- `build_course.py` sets the course's `RangeSettings.turf_mowing` to `MPC_TurfMowing` from the recipe.
- A direction texture (2 m texels; see [Fairway gaps](#fairway-gaps-between-holes)) is needed only if neighbouring
  fairways show the wrong passes.

**Switch (not needed yet).**
- Hunter Ranch's instances read the same global `TrainingTurf` gate as Training, and it is saved on, so both maps
  show the look.
- A per-map setting on `AUOpenGolfRange` would be needed only if one map has to turn the look off. `ApplyTurfMowing`
  would write it into `TrainingTurf` for each world, and the collection's saved default would change to off.

## 5. Rough ground

Built (2026-12-01) without a graph change:
- **Desert removed.** `MI_HunterRanch_TurfRough` replaces Training's savanna desert mask with `T_WhiteMask` and sets
  `NativeOnly` to 0, so it is rough everywhere.
- **Kept by rebuilds.** The rough preset comes from the recipe's `turf` block, so a rebuild keeps it.
- **Blades.** The rough blades are the Primary rough (`turf_roughs.ROUGHS['Primary']`).

The static switch planned earlier, `UseSavannaGround` on `M_CutTurfRough`, is not needed.

## 6. Blades

**Since 2026-12-21: placed while playing.** The project audit chose runtime placement for every course, with the
owner's approval, once a prototype on Campestre's hole 1 matched the bake. It matched to 0.04 cm, looked the same and
showed no pop-in or hitches. The recipe's turf block has `"blades": "runtime"`.
- `FOpenGolfTurfStreamer` places the same presets with the same scatter, by 64 m square round the camera, the ball, the
  hole and the next tee ([OpenGolfCourse reference](../../Plugins/OpenGolfCourse/Docs/Reference.md#course-turf-placed-while-playing)).
- The ground comes from the squares' collision triangles instead of traces, so the "ground traces" limit below is
  gone, and a Course Designer edit or rebuild needs no new bake.
- `ApplyCourseTurf.py --course HunterRanch --blades` took out the 177 baked actors and set the presets on the terrain
  area. The map went from 599 MB to 7.2 MB.

What follows is the bake of 2026-12-03, kept for its measurements. The decision of 2026-12-01, runtime placement per
64 m square near the current hole, is kept below it.

**Built (2026-12-03).**
- **Code.** `UOpenGolfTerrainBuilder::PlaceCourseTurf` scatters every 64 m square that has play within reach, on
  terrain windows, and grounds the blades on the built squares.
  - Each square with blades becomes one actor, `CourseTurf_Tile_<x>_<y>` in `Terrain/CourseTurf`, with a component
    per preset mesh.
  - The actors are ground cover in the area's generated actors, so `uopengolf.Grass3D` hides them.
  - `RemoveCourseTurf` takes them out.
  - `UOpenGolf.Course.Terrain.CourseTurf` tests it.
- **Command.** `ApplyCourseTurf.py --course HunterRanch --blades` runs it and saves the map. `--remove-blades` takes
  the blades out.
- **Presets.** `course_turf.BLADE_PRESETS` is the set the owner judged on hole 1 on 2026-12-01:
  - `DA_TurfFairwayTrainingGrass`, `DA_TurfCollarGrass`, `DA_TurfFirstCutTrainingGrass`,
    `DA_TurfRoughPrimaryGrass` and `DA_TurfRoughPrimaryTuftGrass`.
  - `course_turf.blade_remap` swaps every shared blade material, including Training's edge-folded fairway and collar
    instances, for the course's own.
  - Training's sample moved to its spline boundaries on 2026-12-02. Its tee box preset would place a second fairway
    layer here, and its edge-folded collar folds along boundary lines the course lacks. Both are left out.
- **Known limits.**
  - Training's fairway preset overlaps its edges by 5 cm onto fringe and sand. Hunter Ranch's fairway blades have no
    fold, so near a bunker inside a fairway they can stand a few centimetres onto the sand.
  - A Course Designer edit rebuilds a square's ground but not its blades, and a full rebuild makes a new map: run
    `--blades` again after either.
- **Baked (2026-12-03).**
  - **Run.** Windows, UE 5.8.4 Development editor, headless with `-nullrhi`.
    - 182 squares had play within reach; the rest were skipped.
    - Blades: 4,430,681 in 175 actors, placed in 202 s.
  - **Map.** `L_HunterRanch.umap` grew from 1,548,516 to 573,895,788 bytes.
  - **More blades than estimated.** The total is above the 2.7–3.5 million estimate below. Since the estimate,
    Training's first cut band reaches 3.5 m instead of 1.7 m (its fold hides the blades past 1.5 m), and the rough and
    first cut overlap every edge by 5 cm.
  - **Pack size.** Not measured yet. At the 63 bytes per instance in [Bytes per instance](#bytes-per-instance), the
    blades add at most about 280 MB.
  - **Ground traces.** They answer only once the map has ticked after opening. A run straight after `load_level`
    grounds nothing, and `PlaceCourseTurf` then fails rather than replacing the turf with nothing.

### The runtime plan of 2026-12-01

Course-wide counts, extrapolated from Training's densities (not measured):

| Family | Instances |
| --- | --- |
| Fairway | about 858,000 |
| First cut | about 855,000–977,000 |
| Primary rough (12 m band) | about 810,000 |
| Tufts | about 162,000 |
| Edge overlap | about 514,000 more |
| **Total** | **about 2.7–3.5 million** |

Runtime placement ships none of these in the pack.

**Measured on hole 1** (the editor preview, 2026-12-01): 857,049 blades within 70 m of the hole's line, in 30
squares. Before tee pads kept blades off, it was 874,457. That is between a quarter and a third of the course-wide
estimate above, for one hole's corridor. The corridor takes in parts of neighbouring holes: it reaches tee pads of
holes 2, 9, 10 and 18.

The parts it needs:
- **Region culling (built).** `UOpenGolfTerrainDefinition::MakeWindow` copies only the regions near a square and the
  elevation grid around it. Scatter on that window tests a few regions instead of all 254.
- **Placement.** For each preset and square, deterministic tiles from the preset seed and the square's coordinates,
  reusing `ScatterTiles`. The work runs off the game thread; components are created on it.
- **Streaming.** Squares within a radius of the current hole's tee-to-green corridor. Squares are placed ahead of
  play and released behind it.
- **Budgets.**
  - Instances per hole.
  - Placement time per square.
  - The hitch when a hole changes. Hole changes already stall: see Hunter Ranch's
    [stall at each hole change](../PhasesStatus.md#follow-up-stall-at-each-hole-change--2026-11-24).
- **Training.** It keeps its baked placement.

## 7. Edges

The edge rule in the [recipe](../CourseTurf.md#edges) holds here: the rooted presets set `EdgeOverlapM` onto fairway,
fringe and sand. With fringe rings around every green, no rough blade borders a green directly.

Tee pads keep every blade off, overlap included (see [section 3](#3-tees)). Blades end at a pad's edge in steps of
the smallest tile.

## 8. Editor load time

The first editor load after a rebuild shows "Preparing Mesh Cards" for minutes.
- **What it builds.** Each of the course's ground meshes (about 760: 460 rough squares plus fairway, fringe, green,
  sand and the lake) gets a mesh distance field and Lumen cards. A 64 m square asks for 1,280 voxels a side at the
  default density (`r.DistanceFields.DefaultVoxelDensity` 0.2 per cm), so every square hits the 126³ cap: about 2 MB
  and 2.7–4 s of one core each.
- **When it repeats.** The result is derived data, cached per machine. A rebuild makes new meshes and builds them
  again, as does another machine.
- **Players.** Cooked builds ship the data, so players never wait for it.
- **Who uses it.** Only Lumen, and Lumen is off unless a player turns it on in Video settings
  (`r.DynamicGlobalIlluminationMethod=0` in `DefaultEngine.ini`; distance field AO is off).

Options:

| Option | Load and memory | Cost |
| --- | --- | --- |
| Keep as is | Minutes on each machine after each rebuild; up to about 1.5 GB of field data | None |
| Lower the squares' `DistanceFieldResolutionScale` in `OpenGolfTerrainBuilder` (0.05 gives 63³, about 1 m voxels) | About 8 times less | Coarser ground in Lumen's software traces; no change with Lumen off |
| No distance field or cards for the squares | None | The ground leaves Lumen's scene: no bounce or occlusion from it when Lumen is on |
| One mesh per square with a section per surface | About 40% fewer meshes | A larger builder change, with physical materials per section |

**Recommendation.** Lower the resolution scale, then compare a Lumen-on capture before and after.

**Built (2026-12-01).**
- **Setting.** Ground squares are built at `DistanceFieldResolutionScale` 0.05 (`TileDistanceFieldResolutionScale`
  in `OpenGolfTerrainBuilder.cpp`). Range builds are unchanged.
- **Rebuild.** The course was rebuilt with it the same day.
- **Not yet measured:**
  - the first editor load;
  - the Lumen-on comparison.

  The headless rebuild logged no distance-field builds.

## Rollout

0. **Measurements.** Done on 2026-12-01, except vertex-shader sampling and runtime placement time.
1. **Code that works for any course.** Done on 2026-12-01:
   - the tile-culled field bake with `--size`;
   - the mowing direction for each hole;
   - `course_turf.py`, `ApplyCourseTurf.py` and the recipe's `turf` block;
   - terrain windows (`MakeWindow`);
   - the vegetation keep-out for tee pads (`bKeepVegetationOff`).

   No tee channel was needed.
2. **Layout and ground.** Done on 2026-12-01:
   - fringe rings, as in [section 2](#2-collar-green-fringe), and the layout prepared again;
   - the field baked and imported, the turf applied, and the course rebuilt with it;
   - the course tests pass;
   - the owner accepted the ground colours.
3. **Blades.**
   - Done: the editor preview on hole 1, placed for the owner's look and removed again the same day at their
     request. `--preview-hole 1` places it again.
   - Done (2026-12-03): the whole-course bake (`--blades`) and its test, instead of runtime placement, and the bake on
     the map (4.43 million blades).
   - Done (2026-12-21): placed while playing (the project audit's phase 4), replacing the bake; see
     [section 6](#6-blades).
   - Next:
     - captures from tee to green, checking a known landmark on each side against the aerial;
     - shimmer and GPU time;
     - instances and timings on holes 1, 9 and 12.
4. **Whole course**, then pack size and Windows. The Windows pack, with blades placed while playing, is 144 MB
   (2026-12-21).

Each phase ends with the checks in the [recipe](../CourseTurf.md#validate).
