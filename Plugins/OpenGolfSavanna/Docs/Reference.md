# Open Golf Savanna

Paths in this reference are relative to the plugin root unless stated otherwise.

Reusable open artwork for the course kit. See [NOTICE.md](../NOTICE.md) for source credits
and licences. Course layout and physics remain in the course kit.

Content uses one folder per feature ([Content naming](../../../Docs/ContentNaming.md#folders)):
`<Feature>/Meshes`, `<Feature>/Materials`, `<Feature>/Textures` and `<Feature>/Presets`, for example
`CutTurf/`, `Ground/`, `Props/TeeMarker/` and `Trees/BlueOak01/`. The shared
`M_SavannaCard` and `M_SavannaSolid` parents and `T_WhiteMask` are in `Shared/`. Blender projects and
downloaded originals live outside the repository under the Blender art root
(`UOPENGOLF_BLENDER_ROOT`, default `~/Code/3D/blender/uopengolf`).

## Desert ground

`Scripts/BuildSavannaGround.py` (editor) builds `Ground/Materials/M_SavannaGround`, the ground outside
play: Poly Haven `red_sand` with noise-shaped Rock029 (ambientCG) patches, and the Leafy Grass
rough near play through a per-course mask texture. Fetch the sources first:

```sh
python Plugins/OpenGolfSavanna/Scripts/FetchPolyHaven.py red_sand leafy_grass
python Plugins/OpenGolfSavanna/Scripts/FetchAmbientCG.py Rock029 Ground079L
```

The fetchers verify each file against its pinned size and checksum. If a host refuses the script, download the archive in
a browser and pass `--archive` to `FetchAmbientCG.py`. Leafy Grass goes through Blender for its 8-bit colour and normal
maps: run `blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportLeafyGrass.py`, then
`ImportSavannaAssets.py <project>/Saved/AssetImport/OpenGolfSavanna/Grass/export.json` in the editor.

Each texture is scaled so its mean lands on a target colour (`SandTarget`, `RockTarget`), so a
sand can be swapped without retuning the rest. A course instance sets `CourseMask` (white near
play), `MaskBounds` (the mask's terrain-local minimum and size in metres), and `RoughLow` /
`RoughHigh` for the rough's shade; `NativeOnly` = 1 drops the rough for ground outside the course.
`RockAmount` sets how much of the desert is rock. Poly Haven's 16-bit PNGs import washed out, so
the sand uses its 8-bit JPG maps. The parent is saved with Nanite usage: course ground tiles are Nanite
meshes, and without the saved flag a cooked game draws them with the default material.

`SANDS` lists the sands an instance can choose (`configure_ground(..., sand=)`); a course's site recipe names
its own with `turf.native_sand`, and `red_sand` is the default. A sand can set its own target colour
and parent settings:

| Sand | Source | Used by | Look |
| --- | --- | --- | --- |
| `red_sand` | Poly Haven, 2K | Hunter Ranch, and every course without `native_sand` | Scaled to `SandTarget` 835D45; Rock029 patches at `RockAmount` 0.3 |
| `Ground079L` | ambientCG, 4K colour and normal, 1K roughness | Club Campestre San José and the Training range | Its own colour (B79B75), tiled every 3 m, normal strength 0.45; fewer Rock029 patches (0.15) tinted 8C7860 |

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

## Model hole

`Scripts/savanna_hole.py` lays out a 400-yard par 4 with plain Python: its green and fringe, a fairway bunker, a
greenside bunker and the contours round them. No map is built from it any more. It stays because the
[map building standard](../../../Docs/CourseDesign/map_building_standard.md#numbers) takes its fringe, fairway-gap and
clearance sizes from it, and `test_map_building_standard.py` checks `course_layout.py` against it.

## Trees and wind

`Trees/` holds a blue oak and a Mexican fan palm (`MexicanFanPalmV2`), and `Vegetation/Shrubs/` a Mojave desert plum. Each tree has a hidden
wood mesh that blocks the ball and a crown volume that slows it
([Tree collision](../../../Docs/CourseDesign/course_vegetation.md)).

They move in the wind through the course kit's [vegetation wind](../../OpenGolfCourse/Docs/Reference.md#vegetation-wind).
The shared parents (`M_SavannaCard` and `M_SavannaSolid`) carry its hook, switched off.
`Scripts/vegetation_wind_assignments.py` lists which material instances turn it on, with which profile and at what
largest scale, and which placed meshes run it and where they stop.

`Scripts/ApplyVegetationWind.py` applies the list on the open map, saved and out of Play. It backs up what it saves under
`Saved/VegetationWindBackups/`, adds the hook to the parents without rebuilding the rest of their graphs, sets each
instance's profile sized to its tallest mesh, lets the map's placed meshes run it, and saves only those. It prints
`OPEN_GOLF_VEGETATION_WIND_APPLIED`. After a change to the profiles, sizes or scales only, `--materials-only` rebuilds
`MF_VegetationWind` and the listed instances and leaves the parents and map alone. The importer applies the same list, so
a re-import keeps the motion. To add wind to other vegetation, add it to the list
(`python -m unittest test_vegetation_wind_assignments` checks it) and run the script again.

## Maintained turf

The cut turf in `CutTurf/` is original project art: blade meshes for the fairway, fringe, first cut and primary rough,
feathered round patches to paint by hand, their ground textures, and the materials and presets courses use.

- [Course turf recipe](../../../Docs/CourseTurf.md): put it on a course.
- [Maintained turf workflow](../../../Docs/TurfWorkflow.md): its Blender sources, export, bake and import.
- [Turf boundaries](../../../Docs/TurfBoundaries.md): draw a level's turf with splines.

Texture changes need the shimmer checks in [Course turf](../../../Docs/CourseTurf.md#validate).
