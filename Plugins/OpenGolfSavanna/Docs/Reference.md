# Open Golf Savanna

Paths in this reference are relative to the plugin root unless stated otherwise.

Reusable open artwork for the course kit. See [NOTICE.md](../NOTICE.md) for source credits
and licences. Course layout and physics remain in the course kit.

Content uses one folder per feature ([Content naming](../../../Docs/ContentNaming.md#folders)):
`<Feature>/Meshes`, `<Feature>/Materials`, `<Feature>/Textures` and `<Feature>/Presets`, for example
`CutTurf/`, `Grass/Medium/`, `Ground/`, `Surfaces/`, `NatureEssentials/` and `Trees/Jacaranda/`. The shared
`M_SavannaCard` and `M_SavannaSolid` parents and `T_WhiteMask` are in `Shared/`. Blender projects and
downloaded originals live outside the repository under the Blender art root
(`UOPENGOLF_BLENDER_ROOT`, default `~/Code/3D/blender/uopengolf`).

## Rough grass tiles

Since 2026-11-20 the range's rough band is the 50 mm cut-turf rough (`DA_TurfRoughGrass`; see
[Maintained turf](#maintained-turf)). These Grass Medium tiles and the presets below are no longer
placed on the range. They remain for the savanna generator (`BuildSavannaRange.py`) and as a rollback
(`DA_TurfTallRough`, `DA_TurfRoughEdge`).

Grass Medium 01 (Poly Haven, CC0) becomes a family of dense tiles, like a commercial grass
pack's `Dense` meshes, which fit edge to edge without gaps:

| Meshes (`Meshes/Grass/Medium/`) | Footprint | Use |
| --- | --- | --- |
| `SM_GrassMedium_30cm_1m_A`–`D` | 1 m square | Open rough |
| `SM_GrassMedium_30cm_50cm_A`–`B`, `_25cm_A`–`B` | 0.5 m, 0.25 m square | Near play edges and on curved ground |
| `SM_GrassMedium_30cm_Edge_A`–`B` | 1 m along the edge, 0.25 m deep | Shorter strip along play outlines |

Every tile holds one tuft per 1/16 m cell, so all sizes have the same density. To rebuild:

```sh
python3 Plugins/OpenGolfSavanna/Scripts/FetchPolyHaven.py grass_medium_01 leafy_grass
blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportPolyHavenGrass.py -- [--regenerate]
```

The exporter opens `<art root>/Grass/Grass.blend`, where tiles can be edited, and only
rebuilds it with `--regenerate`. Then in the editor run
`Scripts/ImportSavannaAssets.py <project>/Saved/AssetImport/OpenGolfSavanna/Grass/export.json`.
The export also records the blades' average colour, which the ground under them is tinted to.

The exporters write 8-bit PNGs through `blender/png8.py`, which sets each image's colour space
when it is loaded. To update only the textures after a re-export, add `--textures-only` to
`ImportSavannaAssets.py` or `ImportNatureEssentials.py`. It replaces the textures in place and
leaves material instances (and any values tuned in them) and meshes alone. Texture changes need
the shimmer checks in [Course turf](../../../Docs/CourseTurf.md#validate) and
[Range assets](../../../Docs/RangeAssets.md#validation).

## Course grass presets

`Scripts/BuildSavannaGrassPresets.py` (editor) creates, in `Grass/Presets/`:

- `DA_RoughGrassDense`: tiled 1, 0.5 and 0.25 m squares covering the rough from 0 to 12 m
  from play, kept 0.4 m clear of play outlines. Beyond it the ground stays open; scattered
  tiles there read as spots on bare soil.
- `DA_BoundaryGrass`: edge strips 0.15 m outside every fairway, fringe, green, tee and
  bunker outline.

Apply them with the course kit's `ApplyCourseGrass.py`; see
[Course grass](../../OpenGolfCourse/Docs/Reference.md#course-grass). Rebuilding the presets resets
their starting settings; copy a preset to tune it for another course.

## Surface textures

`Scripts/FetchAmbientCG.py Grass008 Ground093C` downloads and verifies the pinned CC0
archives (run it in a system terminal; if the host refuses the script, download the 2K-JPG
zip in a browser and pass `--archive`). Then run `Scripts/BuildSurfaceTextures.py` in the
editor. It builds one shared parent, `Materials/M_SavannaSurface`, and for each surface an
instance and a surface preset:

| Surface | Texture | Instance | Preset |
| --- | --- | --- | --- |
| Fairway | Grass008, 110 cm tiling, mowing stripes | `Materials/Fairway/MI_FairwayGrass008` | `Terrain/DA_FairwayGrass008` |
| Green | Grass008, finer, lighter, no stripes, little macro variation | `Materials/Green/MI_GreenGrass008` | `Terrain/DA_GreenGrass008` |
| Bunker | Ground093C sand | `Materials/Bunker/MI_BunkerGround093C` | `Terrain/DA_BunkerGround093C` |

Each instance keeps its surface's physical material (`PM_Fairway`, `PM_Green`, `PM_Sand`),
so play does not change. Normal detail fades with distance and roughness stays high.
The texture keeps its own colour detail: it is scaled so its mean (`TextureMean`, measured
from the pinned map) lands on `TargetColor`. `DetailStrength` blends from the flat target (0)
to the full texture (1). The instances also expose texture size, normal strength, macro
variation, roughness and mowing contrast. Apply a surface with `ApplyCourseGrass.py --surface-preset`.

Rendered acceptance and performance must be measured in the target course after application.
A successful asset import alone is not evidence of coverage or shimmer stability.

## Desert ground

`Scripts/BuildSavannaGround.py` (editor) builds `Materials/M_SavannaGround`, the ground outside
play: Poly Haven `red_sand` with noise-shaped Rock029 (ambientCG) patches, and the Leafy Grass
rough near play through a per-course mask texture. Fetch the sources first:

```sh
python3 Plugins/OpenGolfSavanna/Scripts/FetchPolyHaven.py red_sand leafy_grass
python3 Plugins/OpenGolfSavanna/Scripts/FetchAmbientCG.py Rock029 Ground079L
```

Each texture is scaled so its mean lands on a target colour (`SandTarget`, `RockTarget`), so a
sand can be swapped without retuning the rest. A course instance sets `CourseMask` (white near
play), `MaskBounds` (the mask's terrain-local minimum and size in metres), and `RoughLow` /
`RoughHigh` for the rough's shade; `NativeOnly` = 1 drops the rough for ground outside the course.
`RockAmount` sets how much of the desert is rock. Poly Haven's 16-bit PNGs import washed out, so
the sand uses its 8-bit JPG maps. The parent is saved with Nanite usage: course ground tiles are Nanite
meshes, and without the saved flag a cooked game draws them with the default material.

`SANDS` lists the sands an instance can choose (`configure_ground(..., sand=)`); a course's site recipe names
its own with `turf.native_sand`, and Training's `red_sand` is the default. A sand can set its own target colour
and parent settings:

| Sand | Source | Used by | Look |
| --- | --- | --- | --- |
| `red_sand` | Poly Haven, 2K | Training, and every course without `native_sand` | Scaled to `SandTarget` 835D45; Rock029 patches at `RockAmount` 0.3 |
| `Ground079L` | ambientCG, 4K colour and normal, 1K roughness | Club Campestre San José | Its own colour (B79B75), tiled every 3 m, normal strength 0.45; fewer Rock029 patches (0.15) tinted 8C7860 |

Ground079L is 4K because its pale gravel fills whole waste areas seen from a few metres: at 3 m per tile it
gives about 1,400 texels per metre, sharper than a 4K screen shows ground 3 m away. 8K would add detail only
within about 1.5 m of the camera, at 4 times the memory. The material is the same for every sand, so a larger
sand costs only texture memory, which streaming lowers with distance. Import it with
`py ".../BuildSavannaGround.py" --import-sand Ground079L`, which leaves the parent unchanged.

A course's mapped rough (`golf=rough`) is solid white in its mask all through (`course_mask` reads the regions
named `rough|…`). `ApplyCourseTurf.native_ground` gives a course three presets, all playing as rough:

| Preset | Material | For |
| --- | --- | --- |
| `DA_<Course>_NativeGround` | `MI_<Course>_NativeGround` | The default ground and the play area: rough near play, desert beyond |
| `DA_<Course>_NativeRough` | `MI_<Course>_NativeGround` | Mapped rough: `bFillPlayBand`, so the rough's blades fill it however far it reaches from play |
| `DA_<Course>_NativeBare` | `MI_<Course>_NativeBare` (`NativeOnly` = 1) | The desert beside a mapped rough: no rough underlay, and `bKeepVegetationOff` |

Every `native_ground` run makes all three with the same sand.

## Understory (Nature Essentials)

Grass tufts, dead moss, rocks, oak seedlings and leaf-litter patches for the ground under trees,
adapted from "Realistic Nature Essentials" by CG Geek (CC BY 4.0, attribution required; see
[NOTICE.md](../NOTICE.md#understory-nature-essentials-cc-by-40)). Content is in the
`NatureEssentials` folders under `Meshes/`, `Materials/` and `Textures/`.

1. Edit `<art root>/NatureEssentials/NatureEssentials.blend` and export:

   ```sh
   blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportNatureEssentials.py
   ```

   `-- --regenerate` rebuilds the project from the purchased pack (`--source PACK.blend` or
   `UOPENGOLF_NE_PACK`) and discards edits.
2. In the editor run `Scripts/ImportNatureEssentials.py` (`--materials-only` keeps the meshes;
   `--textures-only` replaces only the textures and keeps tuned material instances).

Cards and rocks use `M_SavannaCard` and `M_SavannaSolid`. The grass uses
`M_SavannaUnderstoryGrass`, dry by default; a course can set `CourseMask`, `MaskBounds`,
`TerrainFrame` and `UseCourseMask` = 1 to green it near play. The rule tests run from
`Scripts/blender/` with `python3 -m unittest test_ne_rules`.

## Savanna range

`Scripts/BuildSavannaRange.py` turns a range map into the savanna course, or rebuilds it.
With no arguments it converts the public range, `/Game/UOpenGolf/Maps/L_SavannaRange`, and writes
course assets to `/Game/UOpenGolf/Terrain/Savanna`; `--map`, `--course` and `--generated` select
another course. Build the savanna assets above first, then open the map and run it in the editor.
The script:

1. backs up the map and its terrain definition under `Saved/TerrainBackups/*-savanna-range`;
2. copies the definition to `<course>/DA_SavannaRange` the first time and switches the map to it;
3. lays out the [par-4 hole](#par-4-hole), sets the Grass008 and Ground093C surfaces, builds the
   course mask and ground instances (`MI_SavannaRough`, `MI_SavannaNative`, `DA_SavannaRough`),
   and places 36 seeded jacaranda patches (`savanna_layout.py`). Scattered grass presets are dropped;
4. rebuilds the terrain, trees, wood collision (`savanna_trees.py`) and understory
   (`understory.py`), then saves.

The importer sets the tree's Nanite shape preservation to Preserve Area. Without it, simplified
leaves shrink below a pixel at range: distant crowns look bare and shimmer under TSR.

Tree ball contact uses two hidden helpers exported with the tree by `blender/ExportJacaranda.py`:
`SM_Jacaranda_Collision` (the trunk and main limbs, triangle collision) blocks the ball, and
`SM_Jacaranda_Canopy` (one convex hull around the branches and leaves) slows a ball flying through
the crown without blocking it. To update them on an existing course, reimport only the helpers with
`ImportSavannaAssets.py <export.json> --meshes=SM_Jacaranda_Collision,SM_Jacaranda_Canopy`, then run
`Scripts/ApplyTreeCollision.py [--canopy]` on the open map; it backs up, applies, checks ball-sized
sweeps and saves. `Scripts/PlayTreeShots.py` plays trunk and canopy shots at one tree during Play.

Then place the course grass with the course kit's `ApplyCourseGrass.py`; the completion line
`OPEN_GOLF_SAVANNA_RANGE_COMPLETE` prints the command. The understory alone can be reapplied
with `Scripts/understory.py` on the open map. Layout rules are pure Python with tests
(`python -m unittest test_savanna_layout test_savanna_hole test_understory_layout`).

### Par-4 hole

The range plays as a 400-yard par 4 (`Scripts/savanna_hole.py`, built on the course kit's
[hole layout](../../OpenGolfCourse/Docs/Reference.md#laying-out-a-hole) helpers):

| Feature | Where | Notes |
| --- | --- | --- |
| Pin | 365.76 m (400 yd) on the target line | `AUOpenGolfRange::HoleDistanceM`; back left of the green's centre, under 1% grade within 1.5 m |
| Green and fringe | Centred at (363, 1.5) m | The former 150-yard green's outlines, moved; the old spot is fairway |
| Green contour | Three Gaussian mounds | A broad rise behind the green tilts it toward the fairway, with a swell back right and a softer one front left; under 2.5% grade anywhere on the green |
| Fairway | Ends 1 m short of the fringe | Its end is pulled back from 300 m on, keeping its shape |
| Fairway bunker | (240, -8) m | Left side of the drive landing area, a metre inside the fairway's edge, with its lip and hollow |
| Greenside bunker | (360, 19) m | Right of the green, 1.5 m off the fringe: the fairway bunker's shape and contours at three quarters size |
| Backdrop hill | Moved from 385 to 440 m, narrower | So it no longer tilts the green and still fades out before the Landscape at 504 m |

Terrain regions must nest or stay apart, so the bunkers and the fairway's end are placed to never cross another
outline. `savanna_hole.py` is applied by `BuildSavannaRange.py`; to turn an already built range into the hole
without rebuilding everything else, open the map with Play stopped and run

```text
py "<project>/Plugins/OpenGolfSavanna/Scripts/BuildParFourHole.py"
```

It backs up the map and definition, lays out the hole, rebuilds the ground meshes (the Landscape is kept),
stands the flag at the pin, re-bakes the course field for the cut turf (`turf_mask.py` needs NumPy: set
`OPEN_GOLF_NUMPY_PYTHON` to a Python that has it), places the course grass along the new outlines and rebuilds the
trees and understory away from them. It logs `OPEN_GOLF_PAR_FOUR_HOLE_COMPLETE`, then
`OPEN_GOLF_RANGE_VEGETATION_COMPLETE` once the map is saved. Running it again rebuilds the same hole.

NumPy is checked before anything changes. In an editor that is already open, set the variable from the
console first, for example `py import os; os.environ['OPEN_GOLF_NUMPY_PYTHON'] = r'C:\Python311\python.exe'`.
The rebuilt trees keep their wood colliders and canopy volumes because every jacaranda preset carries
`SM_Jacaranda_Collision` and `SM_Jacaranda_Canopy`; `ApplyTreeCollision.py --canopy` restores both on a course
whose presets predate the canopy.

## Wind

The jacarandas, the Grass Medium rough (when placed) and the Nature Essentials grasses move in the range's wind
through the course kit's [vegetation wind](../../OpenGolfCourse/Docs/Reference.md#vegetation-wind). The savanna
parents (`M_SavannaCard`, `M_SavannaSolid`, `M_SavannaGrass`, `M_SavannaUnderstoryGrass`) carry its
hook, switched off. `Scripts/vegetation_wind_assignments.py` lists which material instances turn it
on with which profile and the largest scale their meshes are placed at (from `savanna_layout.py` and
`understory_layout.py`), and which placed meshes run it and where they stop. Cut turf, litter, moss,
rocks and seedlings stay still.

`Scripts/ApplyVegetationWind.py` applies the list on the open map, saved and out of Play. It backs
up what it saves under `Saved/VegetationWindBackups/`, adds the hook to the parents without
rebuilding the rest of their graphs, sets each instance's profile sized to its tallest mesh, lets
the presets and the map's placed meshes run it, and saves only those. It prints
`OPEN_GOLF_VEGETATION_WIND_APPLIED`. After a change to the profiles, sizes or scales only,
`--materials-only` rebuilds `MF_VegetationWind` and the listed instances and leaves the parents,
presets and map alone. The importers and the preset and understory builders apply the
same list, so a re-import or rebuild keeps the motion. To add wind to other vegetation, add it to
the list (`python3 -m unittest test_vegetation_wind_assignments` checks it) and run the script again.

## Maintained turf

The original short-grass pipeline and its scoped import/apply commands are described in
[Maintained turf workflow](../../../Docs/TurfWorkflow.md), which also records validation status.
It includes the 50 mm rough: `CutTurf/Meshes/Rough/SM_TurfRough_{1m,50cm,25cm,125mm}_{A-D}`,
`CutTurf/Materials/MI_TurfRoughBlades` and `CutTurf/Presets/DA_TurfRoughGrass`, installed by
`Scripts/ApplyCutTurfRough.py`.
