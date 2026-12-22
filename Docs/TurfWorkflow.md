# Turf workflow: Blender sources, materials and results

Read this before changing the maintained turf: its blades, textures, colours or materials. To put the turf on a course, or
to fix a turf edge, start with the [course turf recipe](CourseTurf.md). The editable source is
`<art root>/CutTurf/CutTurf.blend`. Don't start a new grass project, and don't regenerate the source just to look at it.
All grass here is original project artwork.

This page keeps the current workflow and the measurements that still explain it. The steps that led here are in
[Phase status](PhasesStatus.md) and in Git history before 2026-12-21.

- [Current turf palette](#current-turf-palette)
- [Shared ground and blade shading](#shared-ground-and-blade-shading)
- [Turf that follows its boundaries](#turf-that-follows-its-boundaries--2026-12-02)
- [Training turf sample](#training-turf-sample--2026-11-30)
- [Rough kit](#rough-kit--2026-11-30)
- [Round clumps and rough-style fairway](#round-clumps-and-rough-style-fairway--2026-11-26)
- [Tile repeat lines and hex tiling](#tile-repeat-lines-and-hex-tiling--2026-11-26)
- [Files](#files)
- [Scripts and controls](#scripts-and-controls)
- [Edit the Blender source](#edit-the-blender-source)
- [Bake and refresh Unreal assets](#bake-and-refresh-unreal-assets)
- [Validation](#validation)

## Current turf palette

Every course uses these sRGB material colours while `MPC_TurfMowing.TrainingTurf` is on, as it is saved. The fairway has two
mowing-pass colours. The other cuts use one base colour with texture and local variation. Lighting and exposure change how
they look in a screenshot.

| Surface | Authored sRGB | Reference screenshot swatch |
| --- | --- | --- |
| Fairway, light pass | `#4A6330` | `#657817` |
| Fairway, dark pass | `#41572A` | `#4F6317` |
| First cut | `#334520` | `#34441C` |
| Primary rough | `#344721` | `#202A0A` |
| Green fringe | `#42592B` | |
| Green | `#576944` | `#657542` |
| Tee | `#4E6933` | |

The rough and the first cut share one hue. The first cut uses the rough's dry and lush patches with its own grain. These
values come from [training_turf.py](../Plugins/OpenGolfSavanna/Scripts/training_turf.py). Only the fairway is mown in passes.

With the switch off, the maintained palette shows instead. It is defined in
[turf_palette.py](../Plugins/OpenGolfSavanna/Scripts/turf_palette.py):

| Surface | Base | Dry patches | Lush patches |
| --- | --- | --- | --- |
| Fairway | `#50612E` | `#646E35` | `#425429` |
| Rough | `#435126` | `#535C2C` | `#374622` |
| Tee | `#667843` | `#707C42` | `#576E3A` |
| Green | `#576944` | `#5C6C45` | `#475A34` |
| Green fringe | `#5F6F37` | `#717837` | `#4D612E` |

The fairway and rough blades run from `#1F2609` at the root to `#5A6630` at the tip.

## Shared ground and blade shading

- **One turf field.** Ground, rough and blades evaluate the same world-space shader (`turf_field.py`), driven by a texture of
  signed distances to the play outlines. So a seam between ground materials shows no colour change, and a blade matches the
  ground under it. Each course has its own field, such as `T_HunterRanch_CourseSurfaceField`; the shared
  `T_CourseSurfaceField` is the default the course fields are made from.
- **Smooth outlines.** Play outlines are curves through their authored corners (`outline_smoothing.py`). Physics, ground
  meshes and turf follow the same curve.
- **Light, near-only blades.** Fairway and collar blades are one tapered quad, 4–4.4 mm wide. A 50 cm fairway tile has
  21,430 triangles. Fairway blades draw to 10 m, with their tone variation fading out between 4 and 7 m. Nothing moves in
  the wind.
- **Heights.** The fairway is 15 mm, the green fringe 20 mm, the first cut 34 mm and the primary rough 66–100 mm. The green's
  4 mm blades are only baked into its texture.

## Turf that follows its boundaries — 2026-12-02

A map drawn with spline boundaries regenerates its turf after each finished edit.
[Turf boundaries](TurfBoundaries.md) explains how to use them. What matters here:

- The ground is rebuilt whole. Blades are placed again only in the 64 m squares the edit reached. Each top tile cell has its
  own random stream, so a patch places exactly the tiles a full placement would.
- A larger tile that crosses the line is split into smaller tiles rather than dropped. The smallest overlap it by 5 cm.
- The green fringe's meshes have no root offsets. `MI_TurfCollarBlades` masks their pixels at the mowing line, and
  `DA_TurfCollarGrass` overlaps only onto the green, by 5 cm. Bake the blades again after changing this overlap; a
  course that places its blades while playing takes the new overlap as it is.
- Tee boxes are their own kind, `teebox`: ground cut 6, the tee colour and fairway blades.

## Training turf sample — 2026-11-30

The look every course now uses. It was made against a reference screenshot of an OpenTeeGolf tee view. The techniques and
starting numbers were studied from OpenTeeGolf's Unreal turf (GPL-3.0); none of its code, meshes or textures are used.

### What it does

- **One hue.** Every cut has the same linear R/G (0.55) and B/G (0.24) and differs only in lightness
  (`training_turf.GREEN`). The tee is the lightest, then the green, the fairway's light and dark passes, the fringe, the
  first cut and the rough. These are albedos: tall rough and side-lit first-cut blades render lighter than theirs, so the
  first cut is authored a little below the rough.
- **First cut.** A 1.5 m band of 34 mm blades (`FirstCutTraining`, tips 32–36 mm) follows the fairway. It stops 1 m from the
  green fringe and plays as rough.
- **Rough.** The [rough kit](#rough-kit--2026-11-30)'s primary rough: about 7,000 blades per m², half of them in tufts about
  10 cm across, upright and bending near the tip. It rises from 35 % of its height at the first cut to full height 0.9 m
  further out.
- **Crisp mowing lines.** Each mesh stores its blades' roots: UV1 holds the offset from a vertex to its blade's root, and
  UV2.x the vertex's height above it. `M_CutTurfBlades` samples the course field at the root and folds a blade that grows
  outside its cut onto its root. The offset never changes over time. The tiles' edges overlap every line by 5 cm
  (`EdgeOverlapM`), so the fold, not the tile grid, draws the line. See [Edges](CourseTurf.md#edges).
- **Raised step.** The sun casts screen-space contact shadows, 0.04 of the screen long, at full intensity from the grass.
  They draw the shade at the foot of the first cut and the rough. Grass casts no shadow maps.
- **Blades catch light.** Rough blades keep part of their own normal (`BladeNormalUp` 0.72), with specular 0.12, roughness
  0.78, a small hue change from blade to blade, and 3 % dry straw. The first cut uses 0.85. Fairway and fringe keep
  straight-up normals.
- **No mow lines in the rough, on any course.** The owner judged them unrealistic on 2026-11-30. `test_turf_roughs.py` fails
  if a rough mowing parameter returns.
- **Far rough.** Beyond 40 m the rough darkens towards 78 % at 120 m, so rough beyond its blades reads as shaded grass.

### Run it

These steps rebuild the shared assets and the open level's placement. Open the level with Play stopped. Courses built in
squares place their blades while playing, or bake them with `ApplyCourseTurf.py --blades` (a practice range), instead
([Course turf](CourseTurf.md#a-course-built-in-squares)).

```text
blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportCutTurf.py -- --rooted
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --materials
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --meshes
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --placement
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --gate on
py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --contact-shadows on
```

- `--rooted` exports the rooted families: the primary rough, its tufts and the first cut. It backs up `CutTurf.blend` first.
- `--meshes` checks that every vertex plus its stored offset lands on its blade's root. A wrong axis or V flip fails here.
- `--palette` applies tones and blade settings again after an edit to `training_turf.py` or `turf_roughs.py`.
- `--gate off` shows the maintained palette over the same placement.
- `--light reference|day` and `--grade on|off` help judge the turf in the reference screenshot's late sun. They are not saved.
- Each step logs `OPEN_GOLF_TRAINING_TURF_<STEP>_COMPLETE`.

### Results — 2026-11-30

Measured on the Training map of that time, in day light. The reference came from a warmer, lower sun.

| | Before | Sample | Reference |
| --- | --- | --- | --- |
| Rough and fairway hue | 70–75° | 81–87° | 83° |
| Linear R/G | 0.74–0.81 | 0.53–0.63 | 0.55 |
| Fairway ÷ rough lightness | 0.98–1.07 | 1.30 | about 1.2 |

Pixel instructions rose: surface 1284 → 1386, rough ground 1534 → 1653, blades 956 → 1103. Shimmer and GPU time carry the
most risk, from the per-blade normals, the fold, the contact shadows, rough drawn to 60 m and tufts to 150 m. They have not
been measured on a course. Owner approval is recorded in
[Phase status](PhasesStatus.md#training-turf-approval-and-brighter-sunset--2026-11-30).

## Rough kit — 2026-11-30

`Plugins/OpenGolfSavanna/Scripts/turf_roughs.py` holds the roughs a course can use. There is one, the **primary rough**:

| Rough | Blades | Tufts | Real-world band |
| --- | --- | --- | --- |
| Primary (`RoughPrimary`, `RoughPrimaryTuft`) | 66–100 mm (2.6–3.9 in), median about 82 mm, 4.8 mm wide, droop 0.3 | 74–103 mm, placed at ×1.0–1.1 | Tour primary rough, 3–4 in |

Blades draw to 60 m and tufts to 150 m. The heights are measured tip heights; a drooping blade stands a little lower than its
length. A second, deep rough (80–150 mm) was never used on a course and was deleted on 2026-12-21. Git history before that
date has its generator settings and meshes.

- **Assets,** under `/OpenGolfSavanna/CutTurf`: meshes in `Meshes/<family>`, blade materials `MI_Turf<family>Blades`, and the
  presets `DA_TurfRoughPrimaryGrass` and `DA_TurfRoughPrimaryTuftGrass`.
- **On a course.** `turf_roughs.presets(rough, first_cut_width_m, band_m)` gives the preset settings. The blade materials read
  one course's field, so each course has its own child instances.
- **Lightness.** `lightness` scales the shared rough tone. At 1.0 the primary rough rendered as light as the first cut, and
  the order fairway → first cut → rough was lost. At 0.93, the value in use, fairway, first cut and rough rendered at 0.219,
  0.186 and 0.179 across the view.

## Round clumps and rough-style fairway — 2026-11-26

Foliage Mode's brush is round, and square turf tiles left square edges in a stroke. So there are feathered round patches to
paint with: 40, 20 and 10 cm for the fairway, and 60, 30 and 15 cm for a 50 mm rough, four variants of each. The game's own
courses don't use painted patches yet.

### Feathered patches

`CIRCLES` in `turf_rules.py` lists them, apart from the tiled `FOOTPRINTS`, whose squares must halve.

- **Outline.** Each variant's outline is lobed: its edge lies between 0.78 and 1 of the radius.
- **Middle.** Tile density and even heights out to 70 % of the local edge, so there is no raised tuft.
- **Feathered edge.** Over the outer band, a blade survives where a clump-sized noise beats its depth into the band, so the
  edge breaks up into clusters and overlapping patches show no edge. A smooth radial falloff was tried first; its dense
  middle looked like a taller tuft.
- **Sink.** Roots sit 0.5 mm (fairway) or 3 mm (rough) below the pivot, so no Z offset is needed.
- **Assets.** `/OpenGolfSavanna/CutTurf/Meshes/<Family>/SM_Turf<Family>_Circle<NN>cm_<01-04>`, with the family's
  `MI_Turf<Family>Blades`. NN is the nominal diameter.

| Patch, variant 01 | Blades | Triangles |
| --- | --- | --- |
| Fairway 40 / 20 / 10 cm | 3,111 / 858 / 196 | 6,222 / 1,716 / 392 |
| Rough 60 / 30 / 15 cm | 3,765 / 886 / 208 | 22,590 / 5,316 / 1,248 |

A patch fills about 60 % of its nominal disc at tile density (`turf_foliage.PATCH_AREA_SHARE`).

### Fairway in the rough's style

The maintained fairway is the rough's tones scaled by `FAIRWAY_LIGHTNESS` 1.2, which the owner approved as seen. It shares the
rough's root-to-tip gradient and its `DetailStrength` 2.0, and keeps the fairway's mowing stripes. It bakes from the rough's
base colour, `4F6525`.

### Paint round turf clumps

The foliage types are `/OpenGolfSavanna/CutTurf/FoliageTypes/<Family>/FT_Turf<Family>_Circle<NN>cm_<01-04>`, one per mesh,
made by `ApplyTurfCircles.py` (`turf_foliage.py`). The base game always cooks them, so any course can use them. They have no
collision, shadows or motion, a random yaw, slopes up to 35° and a scale of 0.9–1.1. Fairway patches cull at 7.5–10 m and
rough at 18–24 m.

Foliage Mode places up to each type's density. Each size's four types together place twice the painted area in patches, which
closes the gaps between feathered edges. Instances per m² at full density:

| Size | Fairway | Size | Rough |
| --- | --- | --- | --- |
| 40 cm | 26.5 | 60 cm | 11.8 |
| 20 cm | 106.1 | 30 cm | 47.2 |
| 10 cm | 424.4 | 15 cm | 188.6 |

That is about 165–180k triangles per m² for fairway and 235–265k for rough. Nanite handles it, but paint bands and patches
rather than whole areas, and prefer the larger sizes.

To paint:

1. Make the level that should own the grass current, such as a course's vegetation level, and open **Foliage Mode**.
2. Drag the four foliage types of one size into the palette and select them together. They paint as one mix.
3. In the brush options, set **Paint Density** to 1, because the types already set the coverage, and filter to
   **Static Meshes**.
4. Keep rough patches at least their radius plus 8 cm from fairway, fringe, sand and tee. Keep putting surfaces clear.
5. Shift-paint erases the selected types.

Limits:

- `uopengolf.Grass3D` hides the scripted course grass, but not painted foliage.
- The patches take the shared field's colour, not the course's own. Compare them with the ground before painting a large area.
- Painted instances live in the level's `InstancedFoliageActor`. Paint where the camera comes close, and let the ground cover
  the rest.

### Tile repeat lines and hex tiling — 2026-11-26

Straight lines ran across the fairway as seen from the tee, toward the horizon and along the diagonals.

- **Cause.** The ground colour repeated one 50 cm square on a world-aligned grid. Looking down a fairway, each screen ray
  crosses the same column of that square again and again, and the eye adds the columns up into lines at 50, 25, 16.7 and
  12.5 cm spacing.
- **Fix.** `turf_tiling.py` hex tiles the fairway and rough ground textures (`HEX_TILED_FAMILIES`) and the relief normal map.
  This is offset-only stochastic texturing (Heitz and Neyret 2018, Mikkelsen 2022):
  - a triangle grid one texture repeat wide, turned 22.5° off the course axes;
  - each vertex samples the texture at its own hashed offset;
  - the three samples are blended with a variance-preserving weight, so the grain keeps its contrast;
  - every sample uses the unshifted coordinates' derivatives, so mips and the upscaler's bias match a single sample.
- **What keeps a single sample.** The collar, tee, green and all blades. Hex tiling the blades too raised the slow-pan flicker
  from 19.2 % to 22.6 % of pixels; the ground alone measured 19.6 %.
- **Result.** From the tee at 10–30 m, the 25 cm lines fell from 27 times their neighbouring spacings to 3.3 times, and the
  16.7 cm lines from 25 to 1.7. Brightness stayed within 0.5 %. It costs six more texture samples per ground pixel.
- **Tests.** `test_turf_tiling.py` checks the line removal, the grain contrast, the mean and the seams against a NumPy
  reference of the shader.

## Files

The art root is resolved by `Plugins/OpenGolfCourse/Scripts/art_root.py`: an explicit `--art-root`, then
`UOPENGOLF_BLENDER_ROOT`, then `~/Code/3D/blender/uopengolf`.

| Location | Contents |
| --- | --- |
| `<art root>/CutTurf/CutTurf.blend` | The editable source |
| `<art root>/CutTurf/CutTurf-<time>*.blend` | Backups. `.blend1` is Blender's rolling copy, not a backup |
| `<art root>/CutTurf/Bakes/` | Height-bake intermediates |
| `Saved/AssetImport/OpenGolfSavanna/CutTurf/` | FBX and PNG files ready for Unreal, and `export.json` |
| `Saved/TurfAssetBackups/`, `Saved/TerrainBackups/` | Copies of assets and maps the scripts replaced. Each script keeps its newest three backups (`backups.py`); older ones, and any backup it did not finish, stay until you delete them |
| `/OpenGolfSavanna/CutTurf/` | The Unreal assets: `Meshes/<Family>`, `Textures/<Family>`, `Materials`, `Presets`, `FoliageTypes/<Family>` |

`Saved/` and the art root are local and not in Git. A fresh checkout needs the source from the owner's art storage, or a newly
generated one. Only Unreal assets and 2K texture sources belong in the repository. The import renames the baked files by
[Content naming](ContentNaming.md): `T_Turf<Family>_Color.png` becomes `T_Turf<Family>_D`.

## Scripts and controls

All paths are under `Plugins/OpenGolfSavanna/Scripts/`.

| Script | Purpose |
| --- | --- |
| `blender/turf_rules.py` | Blade shapes, clumps, density, colours and repeatable seeds, in pure Python |
| `blender/ExportCutTurf.py` | Creates or opens the source, and exports its meshes and manifest |
| `blender/BakeCutTurf.py` | Bakes unlit colour, normals from filtered height, and roughness at 2K |
| `blender/PreviewCutTurf.py` | Renders matching patches of the current source and a backup |
| `BuildCutTurf.py` | Imports meshes and textures, and builds the turf materials and presets |
| `turf_field.py`, `turf_shading.py` | The shared field shader; its wiring and instance settings |
| `turf_palette.py`, `training_turf.py`, `turf_roughs.py` | The palettes, the current look and the rough kit |
| `turf_tiling.py` | Hex tiling: the shader code and its NumPy reference |
| `ApplyCutTurf.py --export-mask` | Writes the open level's outlines to `course-field.json` |
| `turf_mask.py` | Bakes a course field from outlines. Needs NumPy |
| `FixTurfTransitions.py` | Imports the shared field, builds the field materials and configures every instance |
| `ApplyTrainingTurf.py` | Applies the current look to the open level ([above](#run-it)) |
| `ApplyTurfCircles.py` | Imports the round patches and makes their foliage types |
| `ApplyTrainingShore.py`, `ApplyCourseWater.py` | The natural bank and pond water; gives them to a course's lakes |
| `course_turf.py`, `ApplyCourseTurf.py` | A course's own field, materials, presets and blades ([Course turf](CourseTurf.md#a-course-built-in-squares)) |

The exported families (`turf_rules.FOOTPRINTS`) each have four variants, `A`–`D`:

| Family | Squares |
| --- | --- |
| `Fairway`, `Collar`, `FirstCutTraining` | 50, 25, 12.5 and 6.25 cm |
| `RoughPrimary` | 1 m, 50, 25 and 12.5 cm |
| `RoughPrimaryTuft` | Four single tufts |
| `Fairway` and `Rough` circles | 40/20/10 cm and 60/30/15 cm |

`FirstCut`, `Green` and `Rough` tiles exist only to bake their textures. Objects share one origin for export, so isolate one
object to inspect it.

Change `SURFACES`, `ROUGHS` or `TRAINING_FIRST_CUT` in `turf_rules.py` for height, blade width, clump spacing, blades per clump,
filler and base colour. A normal export keeps direct mesh edits. Changed generator settings need the source rebuilt, after
backing up artist edits.

The vertex colour `BladeHeight` carries blade height in red, per-blade tone in green and clump tone in blue. Keep those channels
in the FBX import. Tips may overhang neighbouring tiles; don't clamp them into straight walls. Keep the green's `StripeContrast`
at zero.

## Edit the Blender source

Export the saved source, keeping your edits:

```sh
blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportCutTurf.py
```

`--regenerate` rebuilds and replaces the source, so back it up first. In an open Blender, import the module and call
`main()` with `--current` to export the open scene. Never run the exporter's last block there: it ends the process.

To rebuild the turf objects after a change to `turf_rules.py`, open `CutTurf.blend`, save a copy under another name, and run in
Blender:

```python
import sys
from pathlib import Path

project = Path('/absolute/path/to/uopengolf')
sys.path[:0] = [str(project / 'Plugins/OpenGolfSavanna/Scripts/blender'), str(project / 'Plugins/OpenGolfCourse/Scripts')]
import ExportCutTurf
from art_root import art_root

ExportCutTurf.build_source(art_root() / 'CutTurf/CutTurf.blend')   # shapes=('circle',) rebuilds only the round patches
```

Through Blender MCP, don't call `bpy.ops.wm.read_factory_settings()` or load another `.blend`: both can drop the connection.

## Bake and refresh Unreal assets

Open the saved source, then call `BakeCutTurf.bake()` for `Fairway`, `FirstCut`, `Collar`, `Rough` and `Green` in turn. Bake
again after geometry changes. `texture-means.json`, which the field needs, is written with them.

In Unreal, with Play stopped, run with `py "<project>/…"`:

| Command | Use |
| --- | --- |
| `BuildCutTurf.py --refresh` | Reimport changed meshes and maps, and rebuild the blade material. Keeps surface presets and placement |
| `BuildCutTurf.py --textures-only [--family F]` | Reimport maps only, or one family's |
| `BuildCutTurf.py` | Full first build. Restores starting materials and grass presets |
| `FixTurfTransitions.py [--no-backup]` | Rebuild the field materials |
| `FixTurfTransitions.py --mowing on` or `off`, `--rough-edge METRES` | Turn the mowing stripes on or off, or set the rough's rise |
| `ApplyTurfCircles.py` | Import the round patches and refresh their foliage types |

Wait for each script's completion marker, such as `OPEN_GOLF_CUT_TURF_REFRESH_COMPLETE` or `OPEN_GOLF_TURF_FIELD_COMPLETE`.
Back up assets that aren't committed before importing over them.

To rebuild the shared field from the open level's outlines:

1. `ApplyCutTurf.py --export-mask` in the editor.
2. In a shell, about a minute:

   ```sh
   python3 Plugins/OpenGolfSavanna/Scripts/turf_mask.py \
     Saved/AssetImport/OpenGolfSavanna/CutTurf/course-field.json \
     Saved/AssetImport/OpenGolfSavanna/CutTurf/T_CourseSurfaceField.tga
   ```

3. `FixTurfTransitions.py`.

A course's own field is baked with `course_turf.py bake <Course>` instead.

## Validation

```sh
python3 -m unittest discover -s Plugins/OpenGolfSavanna/Scripts/blender -p "test_*.py"
python3 -m unittest discover -s Plugins/OpenGolfSavanna/Scripts -p "test_*.py"
python3 -m unittest discover -s Plugins/OpenGolfCourse/Scripts -p "test_*.py"
```

After a turf edit, run `UOpenGolf.Visual.RangeTerrain` with one editor and a fixed layout. Compare the grass-on and grass-off
views (0/1, 4/5, 6/7): the blades should match their ground within a couple of sRGB levels. Analyse the captures with
`Assets/Scripts/grass_stability.py --profile terrain`. A Blender preview says nothing about shimmer or speed in Unreal.

Record results and limits in [Phase status](PhasesStatus.md). Only the owner's review settles how the turf looks. See
[Tests and validation](Testing.md) for the shared checks.
