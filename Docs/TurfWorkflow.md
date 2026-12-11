# Blender grass: sources, workflow and handoff

Read this before changing the maintained turf. The current editable source is
`<art root>/CutTurf/CutTurf.blend`. Do not start a new grass project or regenerate the source
just to inspect it. All grass in this workflow is original project artwork.

To put the Training look on a course, or to fix a turf edge or colour, start with the
[course turf recipe](CourseTurf.md). This page is the dated log behind it.

## Current turf palette

Training uses the following sRGB material colors with `MPC_TurfMowing.TrainingTurf` enabled. The fairway has
two mowing-pass colors. The other cuts use one base color with texture and local color variation.
Lighting and exposure change how these colors appear in a screenshot.

| Training surface | Authored sRGB | Reference screenshot swatch |
| --- | --- | --- |
| Fairway, light pass | `#4A6330` | `#657817` |
| Fairway, dark pass | `#41572A` | `#4F6317` |
| Fairway collar (first cut) | `#334520` | `#34441C` |
| Primary rough | `#344721` | `#202A0A` |
| Deep rough | `#364A22` | |
| Green fringe | `#42592B` | |
| Green | `#4A6330` | |
| Tee | `#4E6933` | |

The rough and fairway collar share the same hue. The collar uses the rough's dry and lush patch pattern with its
own blade and ground grain. The primary rough ground uses a 0.93 linear lightness multiplier against the deep
rough's base. These values come from [training_turf.py](../Plugins/OpenGolfSavanna/Scripts/training_turf.py).
Keep mowing passes on the fairway only. The tee, green, green fringe, fairway collar and rough have no passes.

The maintained palette (sample off) is below. Its fairway base color is dark olive **`#50612E`**. Use these sRGB hex
values when authoring maintained turf. Unreal blends the patch colors into the base and applies scene lighting and
exposure to the viewport image.

| Surface | Base | Dry patches | Lush patches |
| --- | --- | --- | --- |
| Fairway | `#50612E` | `#646E35` | `#425429` |
| Rough | `#435126` | `#535C2C` | `#374622` |
| Tee | `#667843` | `#707C42` | `#576E3A` |
| Green | `#607140` | `#69753F` | `#556A39` |
| Green fringe | `#5F6F37` | `#717837` | `#4D612E` |

The fairway and rough blade gradient uses `#1F2609` at the roots and `#5A6630` at the tips. The generator defines
these values in [turf_palette.py](../Plugins/OpenGolfSavanna/Scripts/turf_palette.py). Feathered round patches can
be painted by hand along edges. See [Round clumps and rough-style fairway](#round-clumps-and-rough-style-fairway--2026-11-26).

## Shared ground and blade shading

The first pass was rejected as sparse and regular. The second, denser pass then showed a colour
disc around the camera, jagged mowing edges and a square tee inside a round grass clearance
(the shared-field and outline fixes are described below).
The current revision fixes those and is applied to the public range:

- **One turf field for everything.** Ground, rough and blades evaluate the same world-space shader
  (`turf_field.py`), driven by `T_CourseSurfaceField`, a signed-distance texture of the play
  outlines. A seam between ground materials shows no colour change, and a blade matches the
  ground under it. Layers: rough, fairway, bunker lip, collar, green, tee. The maintained turf's first cut
  was removed on 2026-11-23 (see [Fringe only around the green](#fringe-only-around-the-green--2026-11-23)).
  The Training sample brought a first cut back on 2026-11-30 as its own layer, drawn only while
  `MPC_TurfMowing.TrainingTurf` is on.
- **Smooth outlines.** Play outlines are curves through their authored corners
  (`outline_smoothing.py`); physics, ground meshes and turf follow the same curve.
- **Square tee.** `LevelTeeHalfSizeM` (2.5 × 2.5 m) levels the ground and clears grass. The field
  draws a lighter, finely mown tee; the range has no painted tee box.
- **Light, near-only blades.**
  - Fairway and collar blades are one tapered quad, 4–4.4 mm wide. First cut keeps two segments.
  - A 50 cm fairway tile has 21,430 triangles, down from 85,512.
  - Blades draw to 10 m, with tone variation fading out between 4 and 7 m. (The removed first cut drew to 14 m.)
  - There is no vertex motion.

The maintained fairway is 15 mm and the green fringe is 20 mm. The green uses a 4 mm blade family for texture
baking. Training adds a separate 34 mm fairway collar beside the fairway. The shared 50 mm rough is described below.

## Mixed-tone greens — 2026-12-10

The owner found the putting green one flat colour. The owner's two reference screenshots show real greens with tones
mixed through them at two scales:
- soft patches a few metres across, lighter and yellower or darker and bluer;
- small yellow-green and dark green flecks.

The close-up reference averages `#788A47` with luma p10–p90 at −10%/+10% of its mean. That mean is the green's
calibrated target from the [colour retune](#colour-retune--2026-11-20) (`77883F`), so the green keeps its colour and
only gains variation. Owner decisions:
- greens only, with tee boxes untouched;
- Training first. Other courses wait until the owner approves Training's green by eye.

**Shader.** The Green family's colour in the turf field (`turf_field.family_color`) multiplies its base and grain by a
mottle (`turf_palette.GREEN_MOTTLE_HLSL`, with a NumPy reference in `turf_palette.green_mottle`):
- **Patches:** value noise at 420 and 160 cm (`GREEN_PATCH_CELLS_CM`), tinted towards `Yellow` and lighter, or
  `Blue` and darker.
- **Flecks:** value noise at 6 and 2.5 cm (`GREEN_SPECKLE_CELLS_CM`), shaped into sparse flecks over about a fifth of
  the surface, yellow and lighter or blue and darker.
- **Mean kept.** Both tints are normalised to unit luma, and both layers are symmetric around 1, so the mean colour
  stays. `test_turf_palette.GreenMottleTest` holds it to 1.5% per channel and 0.5% in luma.
- **No shimmer.** Each octave fades to neutral as its cell shrinks under a pixel (`turf_field.faded_noise`, the same
  fade the shared patches use), so the flecks are gone from about 6–24 m.
- **Tees untouched.** The tee's own family colour does not draw the mottle.

**Parameters.** `GreenMottlePatchHue`, `GreenMottlePatchBright`, `GreenMottleSpeckle`,
`GreenMottleSpeckleContrast`, `GreenMottleYellow` and `GreenMottleBlue`, in the `Green` group.
- The material's amounts are 0, which draws the old green exactly.
- `turf_shading.configure_green_mottle` writes `GREEN_MOTTLE` onto every shared turf instance.
- To tune without a rebuild: edit `GREEN_MOTTLE`, then run `ApplyTrainingTurf.py --palette`.

| Setting | Starting value |
| --- | --- |
| `PatchHue` | 0.5 |
| `PatchBright` | 0.10 |
| `Speckle` | 0.35 |
| `SpeckleContrast` | 0.18 |
| `Yellow` (linear) | 1.10, 1.03, 0.82 |
| `Blue` (linear) | 0.91, 1.00, 1.18 |

**Holding other courses.** Hunter Ranch's instances are children of the shared ones, so they would inherit the mottle.
While a course is in `course_turf.GREEN_MOTTLE_HELD`:
- `ApplyCourseTurf.py --course <Course> --hold-green` overrides the four amounts with 0 on the course's own ground and
  blade instances.
- A normal `ApplyCourseTurf.py` run re-applies the hold.
- Once approved, `--release-green` removes exactly those overrides, and the course is removed from the set.

**Run** (one editor, Training open, Play stopped). The rebuild adds the parameters to the materials, and the hold then
overrides them. Hunter Ranch is not drawn in between.

```text
py "<project>/Plugins/OpenGolfSavanna/Scripts/FixTurfTransitions.py"
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --hold-green
```

`FixTurfTransitions.py` needs `Saved/AssetImport/OpenGolfSavanna/CutTurf/texture-means.json`, which the Blender bake
writes. On a machine without the bake, write it from the configured instances: the `<Family>TextureMean` values of
`MI_TurfFairway` for Fairway, Collar, Green and Rough.

**Applied to Training on 2026-12-11** (Windows, UE 5.8, headless Development editor):
- **Rebuild.** All three materials compiled. The backup is `Saved/TurfAssetBackups/20261211-072024-852289-before-turf-field`.
- **Hunter Ranch held.** All 10 of its instances hold the four amounts at 0.
- **Cost.** Pixel instructions:
  - surface 1154 → 1334;
  - blades 1011 → 1190;
  - rough 1551 → 1731.

  Samplers are unchanged (11, 9, 20). The blade material carries the mottle too, because it evaluates every family,
  though no blades grow on the green. A later pass can leave the mottle out of it.
- **Captures.** In Play, with the putting grid hidden, 1600 × 900, in `Saved/Automation/CutTurf/GreenMottle/`:
  `training-play-before-nogrid`, `training-play-after` and `compare-training.png`. Box statistics on the lower centre:

  | View | Before | After |
  | --- | --- | --- |
  | Close (3 m) | `4F6A27`, ±5.5% | `557027`, −6.1%/+5.6% |
  | Mid (12 m) | `4F6928`, ±5% | `546F28`, −6.6%/+5.7% |
  | Putting (1.2 m, eye at 35 cm) | `506B28`, −6.9%/+7.6% | `536E28`, −6.9%/+7.5% |
  | Tee | `476022` | `476022` (unchanged) |

  The box sits in one patch, so its mean moves with that patch. The patches and flecks read clearly in the mid and
  close views.
- **Shimmer.** Four stills of the close and putting views, lower 40%: 0.022–0.044% of pixels change by more than
  3/255, and the mean difference is 0.9/255. That is inside the existing noise band (`training-play-after-shimmer`).
- **Pending:** the owner's visual approval on Training, then `--release-green` for Hunter Ranch.

## Turf that follows its boundaries — 2026-12-02

Training's spline boundaries could only be applied with a full rebuild. That rebuild took about 25 s, backed up and
saved the map, and allowed one boundary of each kind. Two things also looked wrong:

- jagged bare wedges along the fairway and collar edges;
- no tee box ground.

Now:

- **Edits regenerate the turf.** `UOpenGolfBoundaryEditorSubsystem` regenerates the turf after each finished edit,
  undo or redo, when the boundaries' fingerprint no longer matches the one the turf was drawn from.
  - The ground is rebuilt whole.
  - The blades are placed again only in the 64 m squares the edit reached (`PatchCourseGrass`). Each top tile cell has
    its own random stream, so a patch places exactly the tiles a full placement would.
- **Any number of boundaries per kind.** Each green gets its own collar, and each stretch of fairway its own first cut.
- **Coverage up to the line.** A larger tile that leaves its kind and crosses the line is now split into smaller
  tiles rather than dropped. The smallest tiles overlap the line by 5 cm.
- **Fairway and collar blades fold at the line.** They fold like the rooted families, through Training-only
  instances: `MI_TurfFairwayTrainingBlades` and `MI_TurfCollarTrainingBlades` (`BladeRooted` 0 folds each vertex). The
  shared presets other courses use are unchanged.
- **Tee boxes.** Tee boxes are their own kind, `teebox`, with ground cut 6, the tee colour and fairway blades.

[Turf boundaries](TurfBoundaries.md) explains how to use them.

## Training turf sample — 2026-11-30

The owner found the first Training attempt wrong against a reference screenshot (an OpenTeeGolf tee view):
- the collar (the fairway's first cut) did not read as raised, and its colour was not close to the rough;
- the rough was short, flat and olive rather than tall, rich green and mown in lines;
- the edges between fairway, first cut and rough were soft and jagged.

The sample changes Training only. The techniques and starting numbers were studied from OpenTeeGolf's Unreal turf
(GPL-3.0). No OpenTeeGolf code, meshes or textures are used, and no new third-party asset was added.

### What the sample does

- **One hue.** Every cut has the same linear R/G (0.55) and B/G (0.24) and differs only in lightness
  (`training_turf.GREEN`). The tee is the lightest cut, then the green, the fairway's light and dark passes, the
  fringe, the first cut and the rough.
  - These are albedos. The tall rough and the side-lit first-cut blades render lighter than their albedo.
  - The first cut is therefore authored a little below the rough, so that it renders between the rough and the
    fairway, closer to the rough.
- **First cut.** A 1.5 m band of 34 mm blades (`FirstCutTraining`) follows the fairway. Individual tips range
  from 32 to 36 mm. It stops 1 m from the green fringe, like the ground's first-cut layer. The collar plays as rough.
- **Rough.** Training places the [rough kit](#rough-kit--2026-11-30)'s PGA-height primary rough. The kit's deep
  rough is the sample's first rough, which the owner saved on 2026-11-30. Both are tufted rather than an even carpet:
  - about 7,000 blades per m², 3.5–7.5 mm wide;
  - about half the blades in tufts about 10 cm across;
  - the blades stand upright and bend near the tip.

  They replace 20,000 thinner, drooping blades per m², which read as a mat. The rough rises from 35% of its height at
  the first cut to full height 0.9 m further out. It draws to 60 m (36 m before). Scattered tufts (about 1.5 per m²)
  draw to 150 m.
- **Crisp mowing lines.** Each sample mesh stores its blades' roots:
  - UV1 holds the offset from each vertex to its blade's root, in centimetres and Unreal's axes.
  - UV2.x holds the vertex's height above that root.
  - `M_CutTurfBlades` samples the course field at the root, with the ground's edge wobble and ±2.5 cm of per-blade
    jitter.
  - A blade that grows outside its cut is folded onto its root. This is a fixed vertex offset that never changes over
    time.
  - The lines therefore follow the field's smooth outlines, not the 6.25–12.5 cm placement squares, where tiles
    overlap the line and the fold cuts it. Until 2026-12-01 only the first cut's outer line (a distance band)
    overlapped. Along region outlines (fairway to first cut, fringe to rough) the smallest tiles were judged at their
    centres, so the rough stopped on a 12.5 cm staircase and the first cut on a 6.25 cm one (owner screenshots,
    2026-12-01). The rooted tiled presets now set `EdgeOverlapM` 0.05 m onto fairway, fringe and sand, so their edge
    tiles cross every outline and the fold draws the line. See [Edges](CourseTurf.md#edges).
  - The fold is behind the `UseBladeMowing` static switch, so the maintained blade instances compile with no vertex
    offset. The rough's rise is per blade and replaces the per-tile `RoughEdgeTaperM`.
- **Raised step.** The Training sun casts screen-space contact shadows: length 0.04 of the screen, with full intensity
  from the grass, which casts no shadow maps. These shadows draw the shade at the foot of the first cut and the rough.
  Without them, the 34 mm step did not read in a low sun.
- **Blades catch light.** For the rough families only:
  - `BladeNormalUp` 0.72 blends each blade's own normal, turned to the viewer, with the straight-up normal;
  - specular is 0.12 and roughness 0.78;
  - the root shade lightens to 55% instead of the near-black thatch;
  - blades vary yellower or bluer one by one, and 3% are dry straw;
  - blade tone keeps its variation to 42–58 m.

  The first cut uses `BladeNormalUp` 0.85. The fairway and fringe keep straight-up normals.
- **No mow lines in the rough.** Never add mow lines to rough, on any course. The owner judged them unusual and
  unrealistic (2026-11-30), and they were removed: no stripe passes, contrast or mowing pattern on rough blades or
  rough ground. Only the fairway is mown in passes. `test_turf_roughs.py` fails if a rough mowing parameter returns.
- **Far rough.** Beyond 40 m the rough darkens towards 78% at 120 m, so rough beyond its blades reads as shaded grass.

### Run it

With the Training map open and Play stopped:

```text
blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportCutTurf.py -- --rooted
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --materials
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --meshes
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --placement
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --gate on
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --contact-shadows on
```

- **Export.** `--rooted` exports every rooted family: both kit roughs, their tufts and the first cut. It backs up
  `CutTurf.blend` (`CutTurf-<time>-before-rooted.blend`) and writes
  `Saved/AssetImport/OpenGolfSavanna/CutTurf/Rooted`.
- **`--meshes`.** Checks that every vertex plus its stored offset lands on its blade's root after import. A wrong axis
  or V flip fails the step.
- **`--palette`.** Re-applies tones and blade settings after an edit to `training_turf.py` or `turf_roughs.py`. It
  needs no rebuild.
- **`--placement`.** Places the rough that `training_turf.ROUGH` names (`Primary` or `Deep`). To switch, set
  `ROUGH`, then run `--placement` and `--palette`.
- **Markers.** Each step logs `OPEN_GOLF_TRAINING_TURF_<STEP>_COMPLETE`.

To inspect the turf in the reference screenshot's late sun, run `--light reference`. This sets Daylight to 0.8 in
the editor. `--light day` restores daylight at 0.5. In Play, **Settings → Environment → Sunset** uses the same
0.8 setting. The optional `--grade on|off` control adds or removes a post-process volume with saturation 1.1,
contrast 1.1 and white balance 6900 K.

`--gate off` brings back the maintained palette, straight-up normals and unmowed blades over the sample's placement.
A full rollback restores `Saved/TurfAssetBackups/20261201-042410-before-training-sample` and
`CutTurf-20261201-042410-before-training-sample.blend`.

### Results — 2026-11-30

The captures are 1660 × 795 editor-viewport captures (FOV 90) under the range's day light. The table gives sRGB
means of fixed boxes (`Saved/Automation/TrainingTurf/SampleBefore` and `SampleAfterDay`). The reference values come
from the owner's screenshot, which was taken in a warmer, lower sun.

| | Before | Sample | Reference |
| --- | --- | --- | --- |
| Rough and fairway hue | 70–75° | 81–87° | 83° |
| Linear R/G | 0.74–0.81 | 0.53–0.63 | 0.55 |
| Fairway ÷ rough lightness | 0.98–1.07 | 1.30 | about 1.2 |
| First cut lightness (Across view) | — | 0.186, between rough 0.171 and fairway 0.222 | between, nearer the rough |

These results are for the deep rough, still mown in lines. The [rough kit](#rough-kit--2026-11-30) section has the
results without lines and for the primary rough.

`SampleAfterDay/Comparison.jpg` shows the reference beside the before and after views.
`SampleAfterReferenceLight` repeats the views in the matched light.

See [Phase status](PhasesStatus.md#training-turf-approval-and-brighter-sunset--2026-11-30) for owner approval,
stationary Play captures and the remaining checks.

Shimmer and GPU time have the most risk. The sample adds:
- per-blade normals and sheen;
- the vertex offset, which runs Nanite's programmable raster for the sample's blades;
- contact shadows;
- 60 m rough;
- 150 m tufts.

Shader pixel instructions rose: surface 1284 → 1386, rough ground 1534 → 1653, blades 956 → 1103.

## Rough kit — 2026-11-30

Two reusable roughs for any course (`Plugins/OpenGolfSavanna/Scripts/turf_roughs.py`). Both have the same quality:
- tufted blades;
- the rooted mowing fold;
- the same blade look: partial normals, sheen, hue variation and 3% dry blades;
- scattered tufts.

Blades draw to 60 m and tufts to 150 m. The heights are measured blade-tip heights; drooping blades stand a little
lower than their length.

| Rough | Blades | Tufts | Real-world band |
| --- | --- | --- | --- |
| **Primary** (`RoughPrimary`, `RoughPrimaryTuft`) | 66–100 mm (2.6–3.9 in), median about 82 mm | 74–103 mm, placed at ×1.0–1.1 | Tour primary rough, 3–4 in |
| **Deep** (`RoughDeep`, `RoughDeepTuft`) | 80–150 mm (3.2–5.9 in), median about 115 mm | 117–215 mm, placed at ×1.1–1.45 | deep or championship rough, 4–6 in |

**Deep rough.** The deep rough is the Training sample's first rough, which the owner saved on 2026-11-30. It was
called `RoughTraining` and `RoughTuftTraining`.
- Its meshes are identical: `blender/test_turf_rules.py` pins every tile and tuft by fingerprint.
- Its look and placement settings are unchanged.
- Only its mow lines are gone.

**Primary rough.** The primary rough has the deep rough's structure, at mown height:
- blades 4.8 mm wide;
- droop 0.3;
- tufts no taller than its mowing height.

Mown rough never shows tall tufts.

**Assets.** All are under `/OpenGolfSavanna/CutTurf`:
- meshes in `Meshes/<family>`;
- blade instances `MI_Turf<family>Blades`;
- presets `DA_TurfRough{Primary,Deep}Grass` and `DA_TurfRough{Primary,Deep}TuftGrass`.

Hunter Ranch depends on OpenGolfSavanna, so a downloadable course can use them.

**Never mow lines on rough.** Neither rough, nor any rough added later, is mown in lines.

**Choosing a rough on Training.** `training_turf.ROUGH` names the rough Training places; it is `Primary` now. Both
roughs' meshes, instances and presets are built and kept configured. To switch:
1. Set `ROUGH`.
2. Run `--placement`.
3. Run `--palette`.

**Lightness.** Each rough has a `lightness` factor on the shared rough tone. The deep rough is the calibrated
reference, at 1.0. The primary rough uses 0.93.

At 1.0 the primary rough rendered at the first cut's lightness (0.184 against 0.186, Across view), losing the
fairway → first cut → rough order. The calibration passes in `Saved/Automation/TrainingTurf`:

| Primary `lightness` | Across: fairway / first cut / rough | Fairway ÷ rough (Across, EdgeClose) | Near rough at eye height | Captures |
| --- | --- | --- | --- | --- |
| 1.00 | 0.222 / 0.186 / 0.184 | 1.21, 1.22 | 0.137 | `RoughPrimaryPass1` |
| 0.87 | 0.219 / 0.186 / 0.173 | 1.26, 1.30 | 0.122 | `RoughPrimaryPass2` |
| **0.93** (applied) | 0.219 / 0.186 / 0.179 | 1.22, 1.26 | 0.129 | `RoughPrimaryPass3`, `RoughPrimary` |
| Deep rough, 1.00 | 0.223 / 0.186 / 0.171 | 1.31, 1.32 | 0.140 | `RoughDeep` |

Hue stays at 84–86°, against the reference's 83°.

`RoughDeep` shows the deep rough without mow lines, and `DeepVsPrimary.jpg` compares both roughs view by view.

**Using a rough on another course.**
- `turf_roughs.presets(rough, first_cut_width_m, band_m)` gives that course's preset settings.
- The blade instances read one course's field (`CourseField`, `FieldBoundsM`, origin, forward, `TeeBoxM`). Another
  course therefore needs its own child instances bound to its own field.
- The fold and the one-hue tones act only while `MPC_TurfMowing.TrainingTurf` is on. That gate, and what it means
  course-wide, must be settled before the kit goes to Hunter Ranch.

**Leftovers to remove.** The Training-named copies (`Meshes/RoughTraining`, `Meshes/RoughTuftTraining`,
`MI_TurfRough{,Tuft}TrainingBlades` and `DA_TurfRough{,Tuft}TrainingGrass`) are still on disk.
- `ApplyTrainingTurf.py --retire-training-rough` deletes them once nothing refers to them, and backs them up first.
- On 2026-11-30 it refused, correctly. The 20:43 generated placement folder still refers to them, and that folder
  stays loaded until the editor restarts.
- After a restart:
  1. Remove the unreferenced generated folders (`generated_folders.py`).
  2. Run the retire step.

**Backup and rollback.** Restore `Saved/TurfAssetBackups/20261201-052034-before-rough-kit` and
`CutTurf-20261201-052034-before-rough-kit.blend`. The backup holds:
- the map and the live generated folder;
- the CutTurf materials and presets;
- the Training-named rough and first-cut meshes.

**Remaining checks.** Measure deep-rough shimmer in Play, GPU time for both roughs and how much of a resting
ball each rough hides. Windows and packaged rendering still need validation.

## 50 mm rough — 2026-11-20

The Poly Haven tall rough (33–36 cm tufts in `DA_TurfTallRough`) and its 25 cm edge strip
(`DA_TurfRoughEdge`) read as weeds. A fourth CutTurf family, `Rough`, replaces both. It follows the
owner's reference, the tutorial "Blender: Fast & Easy Grass" (a hair-particle lawn): thin blades of
even height that stand nearly upright and lean over in their top third.

- **Blades.** `SURFACES['Rough']` in `turf_rules.py`:
  - 50 mm nominal height (±10%), 3.4 mm wide.
  - Three segments, bending towards the tip (`droop` 1.0). Tips reach about 0.4 of the height.
  - About 22,500 blades and 135k triangles per m², fewer than the 165–210k of the Poly Haven tiles.
  - The maintained families' meshes are unchanged; `test_turf_rules.py` pins their fingerprints.
- **Tiles.** 1 m, 50, 25 and 12.5 cm squares, variants A–D (`FOOTPRINTS`), and no edge strip. The
  band is about 8,800 m², so 1 m tiles keep placement well under the 100,000-point limit.
- **Colour.** Retuned on 2026-11-20 to the owner's reference screenshots: a dark olive rough, with first cut,
  fairway and green about equally light (see the [colour retune](#colour-retune--2026-11-20)). Rough Mid
  `435126` (`turf_palette.py`).
  - Rough blades darken towards a near-black thatch at the root and turn a lighter olive at the tip
    (`ROUGH_BLADE`), read from `BladeHeight` red.
  - The tip changes hue, not brightness, so blades seen from above match the ground under them.
  - `RoughDetailStrength` 2.0 stretches the baked blade-to-gap contrast for the reference's dark gaps.
- **Field.** Rough is now the turf field's lowest layer, with its own baked colour map (now `T_TurfRough_D`).
  - Every cut-turf material draws rough beyond the first cut; previously that was first-cut colour.
  - `M_CutTurfRough` blends the rough into the savanna ground by its `RoughWeight`, so the rough
    fades into the desert at 12–16 m.
  - `MI_TurfRough`'s `RoughLow`/`RoughHigh` follow the rough palette (`ROUGH_UNDERLAY`).
  - The rough texture uses the shared wrap sampler, because `M_CutTurfRough` already uses 16.
- **Placement.** `DA_TurfRoughGrass` (`BuildCutTurf.ROUGH_BAND`):
  - Runs 12 m from play and starts 8 cm from the fairway, fringe, sand and tee. Until 2026-11-23 it started at the
    first-cut width.
  - Tilt limit 2°, sink 3 mm, no wind.
  - Blades cull at 24 m; their tone and gradient fade out between 8 and 14 m.
  - The rough meets the fairway with no first cut or edge strip. The old presets stay on disk as a rollback.

Install it on a range that has the tall rough, with one editor, the public map open and Play stopped:

1. In Blender, back up `CutTurf.blend`. Then run `ExportCutTurf.build_source(source, families=('Rough',))`,
   which rebuilds only Rough and keeps the other 60 objects and their adjustments.
2. Export with `--current` (76 meshes), then run `BakeCutTurf.bake('Rough')` only.
3. Back up the CutTurf Unreal assets, then run `BuildCutTurf.py --refresh`.
4. Rebuild the field (`ApplyCutTurf.py --export-mask`, `turf_mask.py`, `FixTurfTransitions.py`). This
   rebuilds `M_CutTurfRough` with the rough layer.
5. `ApplyCutTurfRough.py` swaps `DA_TurfTallRough` for `DA_TurfRoughGrass`, removes the boundary
   preset and re-places the course grass. It saves the map when placement finishes and logs
   `OPEN_GOLF_CUT_TURF_ROUGH_COMPLETE`. Its backups are in `Saved/TurfAssetBackups/<time>-before-rough/`.
   - In DebugGame, placement blocks the editor for about 2.5 minutes.
   - If placement succeeds but the bake stops before saving, run the script again with `--finish`. It
     bakes and saves the grass already placed, without placing it again.
   - The bake's time limit counts editor frames (`OpenGolfCourse/Scripts/bake_clock.py`), so time
     stopped in a debugger does not use it up.

Done on 2026-11-20:
- The Blender source was backed up to `CutTurf-before-rough-20261120-220820.blend`.
- The previous exports were copied to `<art root>/CutTurf/ExportsBeforeRough/`.
- Rough was rebuilt and exported, and its textures baked. The 60 existing objects' vertex hashes and
  the 12 existing texture PNGs are unchanged.

Applied to the public map on 2026-11-20, with one DebugGame editor (under gdb):
- **Import and field.** `BuildCutTurf.py --refresh` imported 16 Rough meshes and 3 textures.
  - The field was rebaked from the map's current outlines (the par-four layout, five regions); the
    field files on this machine were from 2026-10-27.
  - `FixTurfTransitions.py` rebuilt the materials. `M_CutTurfRough`, `M_CutTurfBlades` and
    `M_CutTurfSurface` recompile without errors.
  - Pixel instructions: surface 961→1030, blades 926→1014, rough 1175→1281.
- **Placement.** 159,998 course-grass instances: Rough 38,192 (1 m 8,719; 50 cm 2,893;
  25 cm 5,457; 12.5 cm 21,123), Fairway 67,517, FirstCut 48,651, Collar 5,638. No Grass Medium and no
  boundary strip. The map was saved.
- **Captures.** `UOpenGolf.Visual.CoastalTerrain` passed before and after
  (`Saved/Automation/CoastalReview/BeforeRough-20261121-062341`, `AfterRough-20261121-065541`).
  - Stationary shimmer (`Saved/Automation/CutTurf/rough-{before,after}-stability.txt`): the close
    grass view's changed pixels fell from 0.219% to 0.046%. The tee view's rose from 0.010% to
    0.021%; the edge view and tree canopies are unchanged.
  - View 9 pan, lower 40%: mean second difference fell from 9.6 to 5.4/255, and pixels above
    16/255 from 13.4% to 2.7%.
- **Look.** The rough first rendered lighter and more saturated than the fairway, with the darker first cut
  between them. The colour retune below replaced that look.

### Colour retune — 2026-11-20

The owner asked for darker greens like two reference screenshots, and chose to move every surface toward them.
Rendered sRGB means of the screenshots, which are the targets:
- rough `323C12` (0.155 lightness), with near-black gaps between the blades;
- first cut `708036` and fairway `6D7E3C` (0.36);
- green about `77883F` (0.39).

Each family's tones moved by the hue, saturation and lightness difference between target and capture, over three
passes. One cause found and fixed: `FixTurfTransitions.py` now reloads `turf_palette` first; without that, an editor
that had already loaded the palette applied the old colours.

Mid tones from the November 20 calibration, before the current fairway and fringe palette:

| Family | Mid |
| --- | --- |
| Rough | `435126` |
| FirstCut | `5F6F37` |
| Fairway | `627240` |
| Collar | `63763F` |
| Green | `607140` |
| Tee | `667843` |

Rendered result (`ColorMatch3-20261121-073211`; the green from a viewport capture beside the flag):

| Surface | Rendered | Target |
| --- | --- | --- |
| Rough | `364214`, 0.168 | 0.155 |
| First cut | 0.343 | 0.357 |
| Fairway | 0.357 | 0.365 |
| Green | 0.364 | about 0.39 |
| Collar | 0.354 | — |
| Tee | 0.375 | — |

Shimmer and flicker:
- Stationary shimmer improved again: tee view 0.002% changed, close view 0.027%.
- View 9 pan flicker is 3.6% of pixels above 16/255. That is up from 2.7% with the flatter rough, and
  still far below the 13.4% of the Poly Haven rough.

Owner acceptance is pending.

Known issue, not caused by the colours, fixed on 2026-11-23: beside the par-four green's collar, the rough tiles stop
short and the savanna ground showed desert-brown steps in close views. The savanna rough mask was stale and did not
reach the green complex; see [Rough mask follows the par-four hole](#rough-mask-follows-the-par-four-hole--2026-11-23).

Pending:
- Owner acceptance of the colour.
- An after fingerprint (the retained trees and understory; course-grass placement does not rebuild them).
- Frame timing.
- Removing the old generated course-grass folder. It was still loaded, so it is kept until a later
  apply after an editor restart.

## Fringe only around the green — 2026-11-23

The owner asked for the fairway to meet the rough directly, with a fringe only around the green, and
for that fringe to take the colour of the fairway's first cut: the collar rendered too light beside the green
(about `7B8D43` against the first cut's `727F35` in the owner's screenshot). The owner chose to leave the 1 m strip
between the fairway's end and the front fringe (`savanna_hole.FAIRWAY_GAP_M`) as rough, and to match colour only.
The first cut was never a physics region (its preset used rough physics outside the fairway outline), so terrain,
outlines, physics and the course field texture are unchanged.

- **Colour.** Collar takes the first cut's tones (Mid `5F6F37`, Dry `717837`, Lush `4D612E`), hue amount .25 and
  brightness variation .20 (`turf_palette.py`). The collar keeps its 20 mm blades and collar texture grain; blades
  take the field colour, so they follow.
- **Field.** `turf_field.py` no longer draws a first-cut layer. The fairway meets the rough at the 6 cm mowing edge;
  `FirstCutWidthM` and `FirstCutOuterEdgeM` are gone. The rough ground's turf relief coverage is now the fairway's
  edge and the tee. `field_color` deletes the retired first-cut nodes from older graphs.
- **Placement.** `DA_TurfFirstCutGrass` is no longer placed. `DA_TurfRoughGrass` has no fairway clearance, so the
  rough reaches 8 cm from the fairway, as it does at the fringe, sand and tee.
- **Kept.** The FirstCut Blender family, meshes, textures, `DA_TurfFirstCut*` and `MI_TurfFirstCut*` stay as a
  rollback. `M_CutTurfRough` still samples the FirstCut normal and roughness maps for its relief.

Apply with one editor, the public map open and Play stopped:

1. `FixTurfTransitions.py`; wait for `OPEN_GOLF_TURF_FIELD_COMPLETE`. It rebuilds the three turf materials and
   configures every instance.
2. `RemoveFirstCut.py`; wait for `OPEN_GOLF_FIRST_CUT_REMOVED`. It backs up the presets it changes to
   `Saved/TurfAssetBackups/<time>-before-no-first-cut/`, re-creates the rough preset, drops the first cut from the
   course grass and re-places it, then saves the map. Use `--finish` if the bake stopped before saving.

Applied to the public map on 2026-11-23 with one DebugGame editor (Linux, UE 5.8.4, Vulkan SM6):
- **Materials.** `FixTurfTransitions.py` rebuilt them without errors. Pixel instructions fell: surface 1030→972,
  blades 1014→956, rough 1281→1222.
- **Placement.** `RemoveFirstCut.py` saved the map. Course grass is 111,740 instances: Rough 38,585, Fairway 67,517,
  Collar 5,638 and no FirstCut (previously 48,651). The rough tiles cover about 10,810 m², up from 10,113 m²: the
  old band around the fairway. The backup is `Saved/TurfAssetBackups/20261123-214525-before-no-first-cut/`.
- **Look** (editor viewport captures in `Saved/Automation/CutTurf/NoFirstCut/`). The fairway now meets the rough at
  its mowing line with no band (`FairwayEdge-compare.png`). From about the owner's original view, the green fringe
  renders about `758339`, lightness 0.34. In the owner's screenshot the fringe was `7B8D43` and the first-cut band
  `727F35`–`798439`. The fringe stays a little lighter and yellower than the green (about `6F7D3F`), so the ring
  still shows.
- **Rendered Play run.** `UOpenGolf.Visual.CoastalTerrain` passed (`CoastalReview/NoFirstCut-20261123-215012`,
  1792 × 1087). The before run is `Cloud-FullAfter-20261121-175057`, which has the same turf except the first cut and
  collar colour. It came from a separate offscreen Development editor (1787 × 1081), so small differences can come
  from the editor process.
  - **Stationary views:** within noise. The lower 40% changed tee 0.002→0.001%, edge 0.003→0.001% and close grass
    0.024→0.037%. With grass off, the close view also rose (0.002→0.008%).
  - **View 9 pan, lower 40%:** pixels above 16/255 rose from 3.6% to 9.7%, and the mean second difference from 5.9 to
    7.7/255. The rise is in the rough. That view's lower frame is now 32% rough, up from 15%, because the rough fills
    the old first-cut band in the foreground. In motion, the 50 mm rough flickers more than the 30 mm first cut did.
    The fairway-only third did not get worse (0.9→0.7%). If this shows in play, lower the rough's
    `RoughDetailStrength` (2.0) or `BladeTipAmount` first.
  - **Not measured in Play:** no CoastalTerrain view shows the putting green, so stationary shimmer on the fringe
    close up is unverified in Play.
- **Terrain and vegetation.** `UOpenGolf.Range.CoastalTerrain` passed on the saved map.
- **Not caused by this change:** the desert-brown steps beside the par-four green's collar remained. They were fixed
  later that day (see the next section).
- **Pending:** owner acceptance.

## Rough mask follows the par-four hole — 2026-11-23

The owner reported brown zig-zag steps along the back of the green's fringe. The savanna ground's rough mask
(`T_SavannaRoughMask`, read as `RoughWeight` by `M_CutTurfRough`) was baked on 2026-10-21 from the range layout
before the par-4 hole, and `BuildParFourHole.py` never re-baked it. The mask was solid to about x = 355 m and zero past
367 m, so beside the back half of the green and around the greenside bunker the ground under the rough drew desert.
The square rough tiles stop at least 8 cm short of a curved edge. The removed edge strip used to hide those gaps, and
elsewhere the ground in them is rough-coloured. 385 of the 1,399 play-outline points fell short of solid rough: 142 on
the fringe, 111 on the green, all 112 on the greenside bunker and 20 on the fairway bunker's far side.

- **Fix.** `RefreshRoughMask.py` re-bakes the mask in place from the current outlines. It keeps the same 1024 × 512
  texels over the detail bounds (−252 to 504 m by −126 to 126 m), so `MaskBounds` is unchanged.
  - Before changing anything, it checks every referencing instance's bounds and the asset's generator tag, then backs
    up the texture and its source.
  - It fails unless every play outline comes out solid rough (`savanna_layout.mask_shortfall`, covered by
    `test_savanna_layout.py`).
  - `BuildParFourHole.py` now re-bakes the mask after laying out the hole.
- **Side effect.** The ground 12–16 m around the green complex and past the fairway bunker is now rough-coloured and
  fades to desert, like the rest of the hole. A strip inside the fairway lost coverage, but the fairway material does
  not sample the mask. Only `MI_TurfRough`, `MI_SavannaRough` and `MI_SavannaNative` reference it, and
  `MI_SavannaNative` ignores it (`NativeOnly`).

Applied to the public map on 2026-11-23 in the owner's DebugGame editor (Linux, UE 5.8.4, Vulkan SM6, one editor):
`OPEN_GOLF_ROUGH_MASK_REFRESHED`, with all 1,399 points solid rough. The backup is
`Saved/TurfAssetBackups/20261124-015938-before-rough-mask/`. Only the texture changed; the map was not modified.

- **Look** (editor viewport captures at 1792 × 1087, in `Saved/Automation/CutTurf/RoughMask/`):
  - The steps along the back of the fringe are gone (`compare-green-back.png`, `compare-green-side.png`).
  - So are the brown flecks between rough blades behind the green and the brown rim of the greenside bunker.
  - The fairway-bunker view (`compare-fairway-bunker.png`) is otherwise unchanged.
- **Slow pan** (back of the green, 13 frames, 0.25° yaw steps, lower 40%):
  - Pixels whose second difference exceeds 16/255 fell from 35.5% to 25.9%, and the mean second difference from 18.8
    to 13.0/255.
  - The heat map (`pan-heat.png`) loses the bright line along the stepped edge.
- **Stationary** (four frames per view, lower 40%, pixels changing by more than 16/255): inconclusive.
  - Back of the green 8.8% → 5.2%; fairway bunker 10.1% → 8.0%.
  - Beside the green 0.002% → 3.7%, but the before frames there were identical, which suggests the viewport did not
    redraw them.
  - Editor captures taken one at a time are not a controlled shimmer measurement. Clouds and tree shadows also
    differ between the sets; the mask changes only ground colour.
- **Not verified:** a rendered Play run (no CoastalTerrain view shows the green) and frame timing.
- **Pending:** owner acceptance.

## Round clumps and rough-style fairway — 2026-11-26

The owner paints 3D grass with Foliage Mode, whose brush is round, but the only turf meshes were square tiles, so a
stroke left square edges and corners. The owner also found the fairway too bright a green beside the 50 mm rough.
Owner decisions:

- Round patches for the fairway (40, 20 and 10 cm nominal) and the rough (60, 30 and 15 cm), four variants each, at
  the existing blade heights (15 mm fairway, 50 mm rough). After the first sample they became irregular, feathered
  patches, following the owner's reference: lobed outlines whose edges break up, so overlapping patches show no edge.
- Hand placement with Foliage Mode, using saved foliage types that every course shares.
- The fairway takes the rough's colours and style at its own height. The owner approved a 1.2 multiplier in the
  authored palette.
- No backup copies of the replaced fairway assets; the generator's Git history is the way back.
- On the training range the fairway interior keeps the seamless square tiles, stopping 15 cm inside every play edge,
  and the owner paints the edges with the patches. The rough keeps its square tiles until the owner approves.
- Hunter Ranch is painted by hand later.

### Feathered patches

- **Rules.** `CIRCLES` in `turf_rules.py` lists them, apart from the tiled `FOOTPRINTS`, whose squares must halve.
  `circle_layout` places loose clumps and filler as on a tile, with no wrap at the edge:
  - **Outline.** Each variant's outline is lobed. At any angle its edge lies between 0.78 and 1 of the radius
    (`PATCH_LOBE` .22), from four random harmonics, so the variants differ.
  - **Middle.** Tile density and even heights out to 70% of the local edge (`PATCH_FEATHER` .3). Measured density is
    0.95–1.0 of a tile out to 0.7 of the radius, so there is no raised tuft.
  - **Feathered edge.** Over the outer band, a blade survives where a clump-scale value noise (3 cm cells) beats its
    depth into the band, so the edge breaks up into clusters. Where the noise is highest, a few clusters stray
    past it, never past the radius.
  - **Sink.** Roots sit below the pivot by `CIRCLE_SINK` (0.5 mm fairway, 3 mm rough, as the tiles sink), so
    neither Foliage Mode nor a scatter needs a Z offset.
  - **Squares unchanged.** The maintained fingerprints pass, and the 76 square Blender objects kept their vertex
    hashes.
- **Assets.** `/OpenGolfSavanna/CutTurf/Meshes/<Family>/SM_Turf<Family>_Circle<NN>cm_<01-04>`, Nanite, with the
  family's `MI_Turf<Family>Blades`. NN is the nominal diameter; the names did not change when the patches became
  feathered, so foliage types and anything already painted with them stay valid.
- **First version (replaced).** A smooth radial falloff thinned the outer quarter of each clump. The owner saw the
  dense middle of `SM_TurfFairway_Circle40cm_01` as a taller tuft (heights were even, 14.9–15.0 mm in every ring;
  only density changed). Where clumps overlapped, their outlines showed.

Variant 01 of each size:

| Patch | Blades | Triangles |
| --- | --- | --- |
| Fairway 40 cm | 3,111 | 6,222 |
| Fairway 20 cm | 858 | 1,716 |
| Fairway 10 cm | 196 | 392 |
| Rough 60 cm | 3,765 | 22,590 |
| Rough 30 cm | 886 | 5,316 |
| Rough 15 cm | 208 | 1,248 |

A patch fills about 60% of its nominal disc at tile density (`turf_foliage.PATCH_AREA_SHARE`, checked against the
generator).

### Fairway in the rough's style

- **Palette.** `PALETTE['Fairway']` is the rough's tones scaled by `FAIRWAY_LIGHTNESS`, which keeps their hue and
  saturation: Mid `50612E`, Dry `646E35`, Lush `425429` (rough Mid `435126`).
  - **Approved factor.** The owner approved authored ×1.2 as seen on the training map. It renders 1.34–1.35× the
    rough's lightness beside it (RangeTerrain View 6 and View 9). A ×1.07 calibration toward 1.2× rendered was tried
    and rendered the fairway 13% darker than the approved look, so ×1.2 stays.
  - **Patches.** Patch amount (`HUE_AMOUNT` .30) and macro strength follow the rough.
- **Blades.** The fairway shares the rough's thatch-to-tip gradient (`turf_palette.ROUGH_STYLE`, `blade_tints`, ratios
  of the rough's mid tone). It keeps the short cuts' fade, 4–7 m.
- **Field.** `FAMILY_DEFAULTS['Fairway']` adds the rough's `DetailStrength` 2.0 (the stretched blade-to-gap contrast)
  and keeps the fairway's mowing stripes (`StripeContrast` .06).
- **Bake.** The fairway bakes from the rough's base colour `4F6525`, with the rough's gradient and dark ground between
  the blades; the field rescales it to the palette. Only `T_TurfFairway_Color.png` changed. Its linear mean went from
  (0.062, 0.136, 0.029) to (0.053, 0.088, 0.012). The normal and roughness bakes are byte-identical.
- **Unchanged.** The green, the fringe (first-cut tones) and the tee.

### Fairway tiles and edge band on the training range

- **Interior.** `DA_TurfFairwayGrass` is the tiled fairway again (seamless squares, 50 cm down to 6.25 cm). Its
  `BoundaryClearanceM` is `BuildCutTurf.FAIRWAY_EDGE_BAND_M` (0.15 m), so the tiles stop 15 cm inside every play
  edge: the fairway line, bunkers, the green complex and the tee.
- **Edges.** The band is painted by hand with the feathered patches, which follow a curved edge where squares step.
- **Why not a round carpet.** A round carpet over the whole fairway was tried first. The scatter's 100,000-point cap
  forced 0.341 m spacing on the 10,989 m² fairway (92,875 clumps), which left about a third of the fairway between
  clumps. The flat, high-contrast ground texture showed there, so every clump outline showed: the owner's "circular
  patterns".

### Paint round turf clumps

The foliage types are `/OpenGolfSavanna/CutTurf/FoliageTypes/<Family>/FT_Turf<Family>_Circle<NN>cm_<01-04>`, one
per mesh variant (`turf_foliage.py`, made by `ApplyTurfCircles.py`). They draw like the scripted course grass:

- no collision, shadows or vertex motion
- random yaw, aligned fully to the ground (Align Max Angle 0), up to 35° slopes, 0.9–1.1 scale, no Z offset
- the same cull as course grass: fairway 750–1000 cm, rough 1800–2400 cm; density scaling off

Foliage Mode places up to each type's density, so the densities set how full an area gets. Each size's four types
together place twice the painted area in full-density patch area (`COVERAGE` 2.0), which closes the gaps between
feathered edges. Instances per m² at full density:

| Size | Fairway | Size | Rough |
| --- | --- | --- | --- |
| 40 cm | 26.5 | 60 cm | 11.8 |
| 20 cm | 106.1 | 30 cm | 47.2 |
| 10 cm | 424.4 | 15 cm | 188.6 |

That is about 165–180k triangles per m² for fairway and 235–265k for rough, about twice the tiles, because patches
overlap. Nanite handles it, but paint bands and patches rather than whole areas, and prefer the larger sizes. A
15 cm band 1 km long is about 16,000 instances of the 20 cm fairway size, against 64,000 of the 10 cm size.

To paint:

1. Make the level that should own the grass current (on a course, its vegetation level), and open **Foliage Mode**.
2. Drag the four foliage types of one size from `/OpenGolfSavanna/CutTurf/FoliageTypes/<Family>/` into the palette.
   Select the four together; they paint as one mix.
3. In the brush options:
   - **Paint Density:** 1, because the foliage types already set the coverage.
   - **Filters:** Static Meshes, plus Landscape where the ground is a Landscape.
4. **Fairway edges.** On the training range, the tiles stop 15 cm inside the mowing line.
   - Paint the band with the 20 cm fairway patches, with the brush centre about 10 cm inside the line.
   - Use the 10 cm size only where the line curves tightly.
   - The feathered edge may lean a few centimetres past the line, where the ground draws the mowing edge.
5. **Rough patches.** Keep their centres at least their radius plus 8 cm from fairway, fringe, sand and tee.
6. **Erase.** Shift-paint erases the selected types. Keep putting surfaces clear, so the ball stays visible.

Limits:

- `uopengolf.Grass3D` hides the scripted course grass, but not painted foliage.
- The blades take the training range's turf field colour. A course whose ground has no field (the kit surfaces, such
  as Hunter Ranch) needs its own blade colour before large areas are painted.
- Painted instances live in the level's `InstancedFoliageActor`. Paint near where the camera comes close, such as
  landing areas, green approaches, tees and edges, and let the ground cover the rest.

### Install

Use one editor, with the training map open and Play stopped.

1. **Blender.** Back up `CutTurf.blend`; this is source safety, not a fairway asset copy. Then run:
   1. `ExportCutTurf.build_source(source, shapes=('circle',))`, which rebuilds the 24 patches and keeps every other
      object.
   2. `ExportCutTurf.py --current`, which exports 100 meshes.
   3. Only when the fairway bake changes: `BakeCutTurf.bake('Fairway')`, then in Unreal
      `BuildCutTurf.py --textures-only --family Fairway`.
2. **Unreal.** Run each script in turn and wait for its completion marker:

   | Script | Completion marker |
   | --- | --- |
   | `FixTurfTransitions.py --no-backup` | `OPEN_GOLF_TURF_FIELD_COMPLETE` |
   | `ApplyTurfCircles.py` | `OPEN_GOLF_TURF_CIRCLES_COMPLETE` |

   `FixTurfTransitions.py --no-backup` applies the palette.

   `ApplyTurfCircles.py`:
   - imports the patches and refreshes the foliage types
   - rebuilds the tiled fairway preset with its edge band
   - re-places the course grass, then saves the map
   - keeps only the standard map and terrain backup from `ApplyCourseGrass.py`
   - with `--finish`, completes a bake that stopped before saving

### Results — 2026-11-26

Run on Linux with UE 5.8.4 (Development editor), Vulkan SM6, one offscreen editor at a time. Captures are in
`Saved/Automation/RangeTerrainReview/`, and previews in `Saved/Automation/CutTurf/Circles/`.

**First sample: round clumps, round fairway carpet, fairway as dark as the rough.**

- **Placement.** Course grass was 137,098 instances, with 92,875 fairway clumps at 0.341 m.
- **Captures.** `BeforeCircles-20261126-183337` and `AfterCircles-20261126-183808`, at 1959 × 1958.
  - **Stationary shimmer** was within noise.
  - **View 9 pan** (pixels above 16/255): 8.5% → 19.9%. The fairway third rose from 0.4% to 18.3%.
  - **`DetailStrength` test:** at 1.35, in memory only (`DiagFairwayDetail135-20261126-184215`), the fairway third
    was 13.0%.
- **Owner review.**
  - The dense middle of a clump looked like a taller tuft.
  - Circular patterns showed from the tee and close up.
  - The fairway was to become 20% lighter than the rough.

**Revision: feathered patches, tiled interior with 15 cm band, lighter fairway.**

- **Blender.**
  - **Backup:** `<art root>/CutTurf/CutTurf-before-feathered-20261126-194033.blend`.
  - **Previews:** `Patch40cm-OldNew-Low.png` (old and new 40 cm patch from a low angle),
    `Patch-Variants-TopDown.png` (four lobed outlines per family) and `Strokes-Feathered-*.png` (one 1.2 m stroke:
    the earlier round clumps on the left, the feathered patches at the new density on the right).
- **Placement.** Course grass is 110,520 instances: fairway tiles 66,297 (67,517 with no band), rough 38,585 and
  collar 5,638.
- **Materials.** All three compile. Pixel instructions are unchanged: surface 972, blades 956, rough 1222.
- **Tests.** `UOpenGolf.Range.Terrain` and `UOpenGolf.Visual.RangeTerrain` passed.
- **Capture.** `AfterFeathered-20261126-194300`, at 1959 × 1535: the editor layout changed between runs (an owner
  session in between), so comparisons with the first sample are approximate.
  - **Stationary views** (lower 40%, changed above 3/255): tee 0.003%, edge 0.016%, close grass on 0.080% (off
    0.016%). Canopy sparkle is 0.05–0.08%.
  - **View 9 pan:** 19.1% above 16/255. Thirds (rough, middle, fairway): 14.4%, 24.4%, 18.6%.
  - **Flicker cause.** With full tile coverage the fairway third stays at the level of the round carpet (18.3%), so
    the motion flicker comes from the rough-style contrast, not from the patches. The lever is the fairway
    `DetailStrength`.
- **Rendered lightness, fairway against the rough beside it.**
  - The ratio was 1.03–1.05 when both had the same tones.
  - Authored ×1.2 rendered 1.34 (View 9) and 1.35 (View 6). The owner approved this look; see
    [Fairway in the rough's style](#fairway-in-the-roughs-style).
- **Pending:**
  - owner review
  - hand-painted edges, then a shimmer run on them
  - frame timing, the course-pack cook check, Windows, and the DebugGame rebuild for the naming test change

### Tile repeat lines and hex tiling — 2026-11-26

The owner saw straight lines on the fairway from the tee: lines running toward the horizon and diagonals.

- **Cause.**
  - The ground colour sampled its 50 cm bake at `P.xy / TextureSizeCm`: one square repeated on a world-aligned grid.
  - Looking down a fairway, each screen ray crosses the same column of that square again and again, and the eye adds
    the columns up into lines along the grid and along its 45° diagonal.
  - **Measured on the owner's screenshot**, mapped to ground metres from the 5 m tee box: the lines fall at 50, 25,
    16.7 and 12.5 cm spacing, 3–10× stronger than control spacings.
  - **Why now.** In the bake, averaging along a column leaves a 1.2% pattern (0.9–1.0% along the diagonals), and the
    rough-style `DetailStrength` 2.0 doubles it.
  - The 50 cm relief normal map adds lighting lines within 18 m.
- **Fix.** `turf_tiling.py` hex tiles the fairway and rough ground textures (`HEX_TILED_FAMILIES`) and the relief
  normal map, in `turf_field.family_color` and `surface_normal`. This is offset-only stochastic texturing (Heitz and
  Neyret 2018, Mikkelsen 2022).
  - **Grid.** A triangle grid one texture repeat wide, turned 22.5° off the course axes. That is the most any of its
    three directions can clear the axes and diagonals: 7.5°.
  - **Offsets.** Each vertex samples the texture at its own PCG2D-hashed offset.
  - **Blend.** The three samples are blended around `TextureMean` with a variance-preserving weight, so the grain
    keeps its contrast and no lattice of softer blend zones appears.
  - **Derivatives.** Every sample uses `SampleGrad` with the unshifted coordinates' derivatives times
    `View.MaterialTextureDerivativeMultiply`, so mips and the upscaler's mip bias match the single sample it
    replaces.
  - **Parameter names stay the same.** Each texture becomes a texture object parameter with its old name, so the
    instances keep their overrides. The Rough keeps the shared wrap sampler.
  - **Collar, tee and green** keep a single sample. Add a family to `HEX_TILED_FAMILIES` to cover it.
- **Blades keep a single sample** (`turf_shading.BLADE_HEX_FAMILIES = ()`).
  - With the blades hex tiled too, View 9 slow-pan flicker (lower 40%, above 16/255) rose from 19.2% to 22.6%, all
    of it in the near rows where the blades are.
  - With the ground alone hex tiled it measured 19.6%.
- **Tests.** `test_turf_tiling.py` checks, against a numpy reference of the shader:
  - the line patterns along both axes and both diagonals drop at least 4×, on the fairway bake and on synthetic grain
  - grain contrast within 3% and the mean within 0.5%
  - no step where cells meet
  - the shader uses the same constants as the reference
- **Results** (`BeforeHexTiling-20261126-201955` → `AfterHexGroundOnly-20261126-211041`, 1455 × 586, approved
  colour):
  - **Repeat peaks, tee view, 10–30 m.** Strength at each spacing against its neighbouring spacings:
    - 50 cm: 3.6× → 1.5×
    - 25 cm: 27× → 3.3×
    - 16.7 cm: 25× → 1.7×
  - **Summed 50 cm harmonics** fell about 3× at 10–30 m. Beyond 30 m they are at the noise floor.
  - **The diagonals** were weak in the test views before and stayed there.
  - **Colour.** Turf brightness is within 0.5% in every view. The desert and sky are unchanged.
  - **In-engine mean check.** In a float render target, the hex sample's linear mean matched the single sample
    within 1.4% at mip 0, mip 4 and mip 8.
  - **Stationary shimmer** is unchanged within noise. The close view without grass moved 0.42 → 0.49/255 mean, and
    the share of pixels changing by more than 3/255 stays below 0.02%.
  - **View 9 pan:** 19.2% → 19.6%. Thirds (rough, middle, fairway): 14.2, 23.8, 19.5% → 14.5, 24.6, 19.6%.
  - **Cost.** Pixel instructions: surface 972 → 1284, rough 1222 → 1534; the blades are unchanged at 956. That is six
    more texture samples per ground pixel: three instead of one for each hex family and for the relief. Frame timing
    is still open.

## Agent entry points

This tracked workflow is the turf handoff. Machine-local agent instruction files and the
external Blender source may be absent in a fresh checkout. Restore Git LFS assets before
opening Unreal, and use the shared [testing guide](Testing.md) for validation.

## Find the existing work

The art root is resolved by `Plugins/OpenGolfCourse/Scripts/art_root.py`: an explicit
`--art-root`, then `UOPENGOLF_BLENDER_ROOT`, then `~/Code/3D/blender/uopengolf`. Set
`UOPENGOLF_BLENDER_ROOT` when the art lives elsewhere on your machine.

| Location | Contents |
| --- | --- |
| `<art root>/CutTurf/CutTurf.blend` | Current editable source: the denser second pass |
| `<art root>/CutTurf/CutTurf-before-fullness.blend` | Explicit backup of the sparse first pass |
| `<art root>/CutTurf/CutTurf.before-subdivision.blend` | Earlier source backup, before tile-size and height-control changes |
| `<art root>/CutTurf/ExportsBeforeFullness/` | First-pass FBX files, texture exports and manifest |
| `<art root>/CutTurf/Bakes/` | Current floating-point height-bake intermediates |
| `<art root>/CutTurf/BakesBeforeFullness/` | First-pass height intermediates |
| `Saved/AssetImport/OpenGolfSavanna/CutTurf/` | Current Unreal-ready FBX/PNG files, `export.json`, mask and mask-source JSON |
| `Saved/Automation/CutTurf/Fullness/` | Matching `Fairway-before.png` and `Fairway-after.png` Blender previews |
| `Saved/TurfAssetBackups/20261028-024936-before-fullness/` | Complete Unreal asset backup from before the fuller-grass import |
| `Saved/TerrainBackups/` | Map and terrain-definition backups from the first application and repeat bake |
| `Saved/Automation/CutTurf/` | Inspection JSON, repeat fingerprints, measurements and test results |

The later `Saved/TurfAssetBackups/20261028-025148-before-fullness/` folder was made for an
import retry after textures had already changed. Do not use that mixed-state folder as the
complete first-pass rollback. The `024936` folder predates the first import attempt.

The `.blend1` file is Blender's rolling backup, not the canonical source or a substitute for
an explicit revision backup. `Saved/` and the external art root are local work; they are not
committed. A fresh checkout needs the external source copied from the owner's art storage or
a newly generated source. Keep Blender files and full-resolution intermediates outside Git.
Only Unreal-required assets and texture sources at 2K belong in the repository.

The live Unreal assets are in the public plugin:

- `/OpenGolfSavanna/CutTurf/Meshes/<Family>/SM_Turf<Family>_<Footprint>_<Variant>`
- `/OpenGolfSavanna/CutTurf/Textures/<Family>/T_Turf<Family>_<D|N|R>` (the bake's files keep their role names,
  `T_Turf<Family>_Color.png`, `_NormalDX.png` and `_Roughness.png`; the import names the assets by
  [Docs/ContentNaming.md](ContentNaming.md))
- `/OpenGolfSavanna/CutTurf/Materials/`, including `M_CutTurfSurface`
- `/OpenGolfSavanna/CutTurf/Presets/`

The public range, `/Game/UOpenGolf/Maps/L_SavannaRange`, is the bundled startup and training map. Each downloadable
course has its own map; this workflow changes the range only. Confirm the current map and Play state before doing
anything. This work does not modify the terrain layout,
physical surface types or ball tuning. Scripts that rebuild course grass or ground meshes delete the
generated folders they replace once the map is saved.

## Scripts and controls

All paths below are under `Plugins/OpenGolfSavanna/Scripts/`.

| Script | Purpose |
| --- | --- |
| `blender/turf_rules.py` | Pure Python blade shapes, loose clumps, filler, density, colours and repeatable seeds |
| `blender/ExportCutTurf.py` | Create or open the source and export its meshes and manifest |
| `blender/BakeCutTurf.py` | Bake unlit colour, filtered height-derived normals and roughness at 2K |
| `blender/PreviewCutTurf.py` | Render matching before/after patches, using the explicit first-pass backup |
| `BuildCutTurf.py` | Import meshes/textures and build the turf materials and presets |
| `ApplyCutTurf.py` | First installation of the turf on the public range; `--export-mask` writes `course-field.json` |
| `ApplyCutTurfRough.py` | Replace the tall rough and edge strip on an applied range with the 50 mm rough |
| `SmoothCourseOutlines.py` | Smooth the play outlines, rebuild only the ground meshes, re-place course grass |
| `RefreshRoughMask.py` | Re-bake the savanna ground's rough mask from the current outlines (after a layout change) |
| `FixTurfTransitions.py` | Import the course field, build the field materials, configure every instance |
| `turf_field.py` / `turf_shading.py` | Shared field shader and per-family profiles / wiring and instance configuration |
| `turf_mask.py` | Bake `T_CourseSurfaceField` (signed distances to fairway, green, fringe, sand); requires NumPy |
| `turf_tiling.py` | Hex tiling of the fairway and rough ground textures and the relief: shader code and its numpy reference |
| `../../OpenGolfCourse/Scripts/outline_smoothing.py` | Curves through authored corners; crossing check |
| `blender/test_turf_rules.py` | Footprints, repeatability, coverage, triangle budget and blade width |
| `test_turf_mask.py` | Signed distances, clamping, zero crossings, layer order and file format |
| `test_turf_tiling.py` | Repeat lines removed on both axes and diagonals, grain contrast and mean kept, no seams |

The source contains four mesh families: `Fairway`, `FirstCut`, `Collar` and `Rough`. The first
three each have four variants (`A`–`D`) of five footprints: 50, 25, 12.5 and 6.25 cm squares, plus
50 by 5 cm edge strips. `Rough` has four variants of 1 m, 50, 25 and 12.5 cm squares and no edge
strip (`turf_rules.FOOTPRINTS`). This gives 76 meshes. Objects share the same origin for export; isolate one object
when inspecting it. Looking at all 60 overlaid objects is not a valid density preview.

Change `SURFACES` in `turf_rules.py` for nominal height, blade width, clump spacing, blades per
clump, filler fraction and base colour. The `Cut Turf` Geometry Nodes modifier adjusts height
on existing source objects. Most shape and distribution controls are in the Python generator,
not exposed as Geometry Nodes sockets. Direct mesh edits are preserved by a normal export.
Changing generator settings requires rebuilding the source after backing up artist edits.

Vertex colour is named `BladeHeight` for compatibility. Its channels now carry:

- Red: normalized blade height. Only the rough blades' thatch-to-tip gradient reads it; there is
  no vertex motion.
- Green: per-blade tone variation.
- Blue: clump variation.
- Alpha: one.

Preserve those channels in FBX import. The blade material uses upward world shading normals,
high roughness and no grass shadows or wind animation. Tips can overhang neighbouring tiles;
do not clamp them into straight walls. Keep green `StripeContrast` at zero.

## Blender MCP and source editing

Blender 5.0.1 and MCP for Blender 2.2.4 were used. MCP is installed at **user scope for both
agents**, using the same pinned server and matching enabled Blender add-on:

- Codex registration: `~/.codex/config.toml`, server `blender`.
- Claude Code registration: `~/.claude.json`, server `blender`.
- The project `.mcp.json` does not own this Blender registration.

Read local notes for executable paths and connection settings. Reuse the existing Blender
session and discover its tools. `get_scene_info`, `execute_blender_code` and `look` were verified.
A newly registered server may require reconnecting the agent session. Do not assume acceptance
of a tool call means the export or render completed: inspect its output and files.

Do not use `bpy.ops.wm.read_factory_settings()` through MCP: it disabled the add-on and stopped
the connection during this work. Loading another `.blend` can also break the connection.
The exporter already supplies an explicit context for FBX export from an MCP callback.
Temporary `/tmp/turf_*.py` clients used during development are not part of the durable workflow;
use the configured MCP tools and these project scripts instead.

For source inspection, open `CutTurf.blend`, inspect one mesh and its height modifier, then
render `PreviewCutTurf.preview('Fairway')`. The preview compares the current source against
`CutTurf-before-fullness.blend` with the same camera and light.

For a generator revision, first save an untouched, uniquely named copy of the current scene.
Then, through `execute_blender_code`, adapt this example with the actual project location:

```python
import bpy
import importlib
import sys
from datetime import datetime
from pathlib import Path

project = Path('/absolute/path/to/uopengolf')
sys.path.insert(0, str(project / 'Plugins/OpenGolfSavanna/Scripts/blender'))
sys.path.insert(0, str(project / 'Plugins/OpenGolfCourse/Scripts'))
from art_root import art_root

source = art_root() / 'CutTurf/CutTurf.blend'
if Path(bpy.data.filepath) != source:
    raise RuntimeError('Open the existing CutTurf.blend before rebuilding it')
backup = source.with_name('CutTurf-' + datetime.now().strftime('%Y%m%d-%H%M%S') + '.blend')
bpy.ops.wm.save_as_mainfile(filepath=str(backup), copy=True)

import turf_rules
import ExportCutTurf
importlib.reload(turf_rules)
importlib.reload(ExportCutTurf)
ExportCutTurf.build_source(source)
```

`build_source()` rebuilds the generated turf objects and saves the source. It does not export
FBX. To export the **open current source without reloading it**, use:

```python
previous_args = sys.argv
try:
    sys.argv = ['blender', '--', '--current']
    ExportCutTurf.main()
finally:
    sys.argv = previous_args
```

For an ordinary shell export that preserves the saved source:

```sh
blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportCutTurf.py
```

`--regenerate` rebuilds and replaces the source; it is not an inspection or routine-export
option. Preserve a backup first. Never execute the exporter's final `os._exit()` block in the
interactive Blender process; import the module and call `main()` instead.

## Bake and refresh Unreal assets

Open the current saved source before baking. Reload `turf_rules` and `BakeCutTurf` after code
changes, then call `BakeCutTurf.bake()` separately for `Fairway`, `FirstCut`, `Collar` and `Green`.
The first three use the current source meshes. Green is generated only for its fine texture
bake. The colour bake uses emission to exclude directional lighting; normals come from a
filtered height bake. Height EXRs stay in the external art root. Re-bake after geometry changes.

In Unreal, with Play stopped, run scripts using `py "<project>/..."`:

| Command | Use |
| --- | --- |
| `BuildCutTurf.py --refresh` | Reimport revised meshes and maps; rebuild the blade material; set blade draw distances; retain surface presets and placement |
| `BuildCutTurf.py --textures-only` | Reimport maps only; retain meshes and tuned instances |
| `BuildCutTurf.py` | Full initial build; restores starting material and grass preset settings |
| `ApplyCutTurf.py` | Apply/rebuild the course layer when first installing it or changing placement/band width |
| `BuildCutTurf.py --textures-only --family F` | Reimport one family's maps only, so unchanged textures are not resaved |
| `FixTurfTransitions.py --no-backup` | Rebuild the turf materials in place, writing only shader statistics |
| `ApplyTurfCircles.py` | Import the feathered patches, refresh their foliage types, and lay the tiled fairway with its 15 cm edge band ([Round clumps](#round-clumps-and-rough-style-fairway--2026-11-26)) |

Use `--refresh` for the current fullness revision. Back up existing, possibly untracked Unreal
assets before reimporting them. Do not run the whole savanna or course-kit generator for this
scoped update. No terrain rebuild or new PCG bake is needed when only existing mesh assets and
textures change. `OPEN_GOLF_CUT_TURF_REFRESH_COMPLETE` confirms the refresh script reached its end.

Whenever course outlines or the tee change, and after a refresh, rebuild the field. With the public
map open and Play stopped:

1. `SmoothCourseOutlines.py`, if outlines were edited. Wait for `OPEN_GOLF_OUTLINES_SMOOTHED`. It also
   writes `course-field.json`; otherwise run `ApplyCutTurf.py --export-mask`.
2. Bake the field from the project shell (about a minute):

   ```sh
   python3 Plugins/OpenGolfSavanna/Scripts/turf_mask.py \
     Saved/AssetImport/OpenGolfSavanna/CutTurf/course-field.json \
     Saved/AssetImport/OpenGolfSavanna/CutTurf/T_CourseSurfaceField.tga
   ```

3. `FixTurfTransitions.py`; wait for `OPEN_GOLF_TURF_FIELD_COMPLETE`.

`BakeCutTurf.bake()` records `texture-means.json`; the field needs it. The fairway channel still reaches
2.5 m, from when it covered the first-cut band. Do not use `UOpenGolfTerrainBuilder.BuildTerrain` to
rebuild after outline edits: it destroys every generated actor, including trees and vegetation.
`RebuildSurfaceMeshes` replaces only the ground meshes.

## Validation and remaining work

Python source checks:

```sh
python3 -m unittest discover -s Plugins/OpenGolfSavanna/Scripts/blender -p "test_*.py"
python3 -m unittest discover -s Plugins/OpenGolfSavanna/Scripts -p "test_*.py"
python3 -m unittest discover -s Plugins/OpenGolfCourse/Scripts -p "test_*.py"
```

The material builders must use the default output (`''`) from `MaterialExpressionVertexColor`;
`RGB` is not a named output on that node. The course field is an uncompressed vector texture,
so its sample uses the Linear Color sampler. Do not confuse intermediate compile warnings while
rebuilding a graph with its final compilation result.

After any turf edit, run `UOpenGolf.Visual.RangeTerrain` in Play with one editor and a fixed
layout. Compare grass-on and grass-off views (0/1, 4/5, 6/7); the cut turf should match its
ground within a couple of sRGB levels. Analyze with `Assets/Scripts/grass_stability.py --profile terrain`,
and compare second differences in the View 9 pan for motion flicker. Blender previews are not
Unreal shimmer or performance evidence.

Historical turf captures (2026-10-28) are `AfterTurfField-20261028-042858`, compared against `BeforeEdgeRepair-20261028-032124`,
under `Saved/Automation/CoastalReview` (the test was then `UOpenGolf.Visual.CoastalTerrain`; it now writes to
`Saved/Automation/RangeTerrainReview`). That run did not establish rendering cost because
its frame probe was capped. Its `UOpenGolf.Range.RolloutSurfaces` failure came from flat-range
assumptions that sent the fixed shot into the saved coastal bunker; it was not evidence
for changing the physics to match that layout.

Record final results and limits in [Phase status](PhasesStatus.md) and in the dated section of this document, and
update the asset roadmap when the status changes. Owner review is required before claiming visual
acceptance. See the [testing guide](Testing.md) for the shared validation workflow.

## Maintained turf relief and quieter palette — 2026-10-27

The palette described here was replaced on 2026-11-20 (see the [colour retune](#colour-retune--2026-11-20)); the
relief settings still apply.

The maintained-only palette path is `FixGrassPalette.py --maintained-only`. It leaves the
saved tall-rough parent and instance untouched. Ground relief now follows the terrain normal;
the first cut uses its baked normal instead of blending to a flat upward vector. Fairway,
collar and green ground use their existing `TurfNormal` texture with the shared relief builder.
`FairwayReliefStrength` is the shared ground parameter (0.55, or 0.18 for green); first cut
uses `FirstCutReliefStrength` (0.55). Relief fades from 4 to 18 m. Blades retain upward normals.

The normal bake slope scale is 0.07 and roughness varies from 0.92 to 0.96 with filtered blade
height. Ground roughness has a 0.90 floor. Colour variation uses smaller, screen-filtered
patches and restrained dry/lush weights, with baked colour detail at 1.35. Meshes, heights,
placement, draw distances and lighting are unchanged. Use the texture-only import, then the
maintained-only palette path to reproduce the result. Restore the existing source and bake
backups before undoing this revision; do not use a full generator to reset tuned assets.
