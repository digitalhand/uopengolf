# Content naming and layout

Every asset, folder and placed actor in the game follows these rules, including content that scripts generate.
They extend Epic's
[recommended asset naming conventions](https://dev.epicgames.com/documentation/unreal-engine/recommended-asset-naming-conventions-in-unreal-engine-projects).

Two checks enforce them:

- `python3 Assets/Scripts/check_content_names.py` checks names and folders on disk. It runs without the editor,
  with the other script tests.
- `UOpenGolf.Content.Naming` runs in the editor. It checks each asset's prefix against its class, makes sure no
  redirector is left behind, and checks the label of every actor in the project's maps.

Generators get their names from shared helpers, so new content follows the rules too:

- `Plugins/OpenGolfCourse/Scripts/asset_naming.py` for Python.
- `OpenGolfAssetNames.h` for the C++ builders.

When you add a generator, use these helpers rather than writing names by hand.

Where both helpers make the same kind of name, `Plugins/OpenGolfCourse/Scripts/naming_cases.json` lists cases and the
name each must give. `test_asset_naming.py` checks the Python against it and `UOpenGolf.Course.AssetNames` the C++.
When you change a rule both share, change both helpers and add a case.

## Asset names

Asset names use the pattern `Prefix_AssetName_Descriptor_Variant`:

- Each part is a PascalCase segment of letters and digits, separated by underscores.
- Variants have two digits: `SM_Surface_02`, `FT_TurfRough_Circle30cm_01`.
- Leave download details out of names: resolution (`2K`), bit depth (`8bit`), file format (`JPG`) and LOD (`LOD0`).
- Never use the words "Draft" or "Coastal". Coastal is a retired early range.
- Never put spaces in a name.

| Asset | Prefix | Asset | Prefix |
| --- | --- | --- | --- |
| Blueprint | `BP_` | Widget Blueprint | `WBP_` |
| Static mesh | `SM_` | Skeletal mesh | `SK_` |
| Material | `M_` | Material instance | `MI_` |
| Material function* | `MF_` | Material parameter collection* | `MPC_` |
| Texture | `T_` | Physical material | `PM_` |
| Level (map)* | `L_` | Data asset, including presets and course definitions* | `DA_` |
| PCG graph* | `PCG_` | Data table | `DT_` |
| Foliage type | `FT_` | | |
| Niagara system / emitter | `FXS_` / `FXE_` | Enum / structure | `E_` / `F_` |

\* Epic's table has no entry for these. The prefix is common practice, as in Epic's Lyra sample.

A texture that a material samples as a surface ends in its role:

| Suffix | Role | Suffix | Role |
| --- | --- | --- | --- |
| `_D` | Colour (albedo, diffuse) | `_N` | Normal |
| `_R` | Roughness | `_A` | Opacity (alpha) |
| `_AO` | Ambient occlusion | `_ORM` | Packed occlusion, roughness, metallic |
| `_M` | Metallic | `_H` | Height |
| `_E` | Emissive | `_Mask` | A mask |

UI images and data textures, such as `T_Avatar_Eagle`, `T_HunterRanch_Preview` and `T_CourseSurfaceField`, end in a
descriptive word instead.

Imported third-party files are renamed on import:

- Poly Haven `leafy_grass_nor_gl_2k` becomes `T_LeafyGrass_N`.
- ambientCG `Rock029_2K-JPG_Color` becomes `T_Rock029_D`.

Map a new source to its asset name in `SOURCE_ASSETS` in `asset_naming.py`.

### Names that code depends on

Some names are read by code, so renaming them breaks something. Change the code in the same commit, or leave the
name as it is:

| Name | Who reads it |
| --- | --- |
| `PM_<Surface>`, from the `EOpenFairwaySurface` names | `OpenGolfCourse.h` builds the path; the terrain builders and five Python builders use it |
| `DA_<Course>`, for example `DA_HunterRanch` | It is the course's primary asset ID and its `?Course=` travel key. Saved setups and downloads use it |
| `/HunterRanch` and `/CampestreSanJose`: each is the course's plugin, content mount and pack ID | `CourseDownloads.cpp` and `package_course.py` |
| `SM_Surface_<NN>` in a terrain build | `UOpenGolfTerrainBuilder::SurfaceMeshIndex` reads the number back |
| `OpenGolf.Terrain.TreeCanopyFor.<tree mesh path>` canopy tag | Canopy rebuilds match on the tree mesh path. Rename a tree mesh and the old canopy actor stays behind |
| `OpenGolf.WoodProxy` metadata on a tree mesh | Holds the path of its collision mesh. Update it when you rename the collision mesh |
| `Flagstick` component and actor label, `WindIndicator` inside `WBP_WindIndicator` | `course_hole.py`, `RangePresentationTest`, `UOpenGolfHUD.cpp` |
| Map paths | `TestMaps.h`, `Config/DefaultEngine.ini`, `Config/DefaultGame.ini` and the packaging checks |

## Folders

- **One folder per feature.** Organise content by feature, such as `Trees/BlueOak01`, `CutTurf` or `Ground`,
  not by asset type. Inside a feature, put each type in its own subfolder: `Materials/`, `Meshes/`, `Textures/`,
  `Presets/` and `FoliageTypes/`. Shared parents go in `Shared/`.
- **Folder names** are PascalCase, with no spaces.
- **Game content** lives under `/Game/UOpenGolf`:
  - `Effects/` holds the overlay materials.
  - `UI/` holds the widgets, and `UI/Avatars/` the built-in player avatars.
- **Shared kits** are plugins of the base game:
  - `/OpenGolfCourse` holds the course kit.
  - `/OpenGolfSavanna` holds the shared open-licence art: turf, ground, trees and tee markers.
  - `/OpenGolfEnvironment` holds the sky and daylight.
  - `/TrainingRange` holds the Training map and its ground.
- **Downloadable courses** each have their own plugin, mounted under the course's name. See
  [Course vegetation](CourseDesign/course_vegetation.md#where-things-live).
- **Generated content** lives in a `Generated/` folder under the feature that owns it, one folder per build. That way
  nobody edits it by hand, and `generated_folders.py` can remove builds that nothing uses any more.
  - Terrain built whole: `Build_<GUID>/SM_Surface_<NN>`.
  - Vegetation runs: `Vegetation_<GUID>`.
  - Course ground: `<course>/Generated/Tiles/Tile_<x>_<y>_<key>/SM_<Surface>_Tile_<x>_<y>`. The key is a 32-digit hash
    of the square's content, so an unchanged square keeps its folder.
  - The land round a course: `Backdrop_<GUID>/SM_Backdrop_<ring>_<x>_<y>`.
  - Lakes are water bodies in the map, not generated assets. Courses built before them kept lake meshes in
    `<course>/Generated/Water/Water_<GUID>/SM_Lake_<NN>`; `MigrateCourseWater.py` removes them.
  - The water's look is built once into the course kit's `Water` folder by `course_water.build()`: `MI_GolfPond` (the
    lakes' surface), `M_WaterDroplet`, `M_WaterSpray` and `M_WaterFoam` (the splash's drops, spray and mist, and
    froth), and `FXS_WaterSplash`. The rings are the Water plugin's ripple simulation, not an asset of ours.

  The GUID gives every build a new package. Undo then keeps working, and the build never overwrites a mesh that the
  map has loaded.

Layout of a downloadable course plugin:

```text
Plugins/HunterRanch/Content/
  Course/
    L_HunterRanch                  the course map
    DA_HunterRanch                 course definition (ID, holes, tees, boundary)
    DA_HunterRanch_Terrain         terrain definition (elevation, regions, water beds)
    Generated/Tiles/Tile_<x>_<y>_<key>/SM_<Surface>_Tile_<x>_<y>
  Vegetation/Trees/BP_Tree_IslandTree02, IslandTree02/{Materials,Meshes,Textures}
```

## Actors

These rules are for a placed actor's label, the name shown in the Outliner.

- **An actor that shows one asset** carries that asset's name or prefix:
  - Ground squares: `SM_Rough_Tile_0_-10`.
  - A placed tree: `BP_Tree_IslandTree02_Hole01`.
- **Any other actor** is labelled by kind: `<Kind>_<Descriptor>`, or `<Kind>` alone when there is only one. Examples:
  - `TerrainArea_HunterRanch`
  - `Water_Lake01`: a water body
  - `Water_Lake01_Lake1`: a Water plugin lake its body made (`<Body>_Lake<N>`), attached to the body
  - `WaterZone`: the level's one Water Zone
  - `RangeSettings`
  - `Environment_Daylight`
  - `CourseTurf_Tile_0_-10`, a course built in squares' baked blades for one square
- **No spaces and no retired words** in any label.
- **Outliner folders group actors by kind:**
  - `Terrain/Rough`, `Terrain/Fairway`, `Terrain/Green`, `Terrain/Sand`
  - `Terrain/Landscape`
  - `Terrain/Trees`
  - `Terrain/Vegetation`
  - `Terrain/CourseTurf`
  - `Water`
  - `Range/Lighting`
  - `Range/Targets`

Labels are names for people. Code finds actors by tag or class, and course ground squares by their
`Tile_<x>_<y>` tag. The `Flagstick` label is the one exception.

## Renaming content

Rename assets in the editor or with a script, never in the file system: references then follow and redirectors can
be fixed up. Rename in this order:

1. Update every generator and every path written in code (C++, Python, INI files, tests) in the same change. Search
   with `grep -rn` across `Source`, `Plugins/*/Source`, `Plugins/*/Scripts`, `Assets/Scripts` and `Config`.
2. Rename in the Content Browser with the editor's **Rename**, or with `unreal.AssetToolsHelpers`, then fix up the
   redirectors with `unreal.OpenGolfContentTools.fix_up_redirectors`. The engine's own fix-up ends with a report dialog,
   which crashes a headless editor.
3. Run `check_content_names.py`, the script tests, `UOpenGolf.Content.Naming` and the tests of the features you
   touched.

Check every old path on disk afterwards: assets that class defaults keep loaded, such as `SM_Flagstick`, can survive a
rename or delete although the log says otherwise. Remove leftovers with the editor closed, once nothing refers to them.

To delete assets, use `Assets/Scripts/prune_unreferenced_assets.py`: it deletes the ones a manifest lists that no asset,
C++ or script refers to, and copies them to `Saved/AssetBackups/` first.

To rebuild a downloadable course from scratch with `build_course.py`, the course folder must be empty. Before
building:

- Record its hand-placed actors with `course_actors.py --record`. Put them back afterwards with `--restore`.
- Back up the folder to `Saved/CourseDesign/Backups/`.

Author corrections survive the rebuild, because they live in the site's `corrections.json`.
