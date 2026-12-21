# Open Golf Savanna asset notices

The tree assets in `Content/Trees/Jacaranda/` come from
[Jacaranda Tree by Poly Haven](https://polyhaven.com/a/jacaranda_tree).
They retain [CC0 1.0 Universal](https://polyhaven.com/license/); the full text is in
[LICENSES/CC0-1.0.txt](LICENSES/CC0-1.0.txt). Project scripts and original material
graphs are covered by the repository's MIT licence.

The source files are pinned by size and MD5 in `Scripts/FetchPolyHaven.py`.
The fetcher also records SHA-256 checksums beside the downloaded sources.
`Scripts/blender/ExportJacaranda.py` prepares a trunk-base pivot, reduces geometry,
realises leaves and exports colour and normal textures at 2K and masks at 1K.
Unreal materials preserve the bark's vertex-colour blend and leaf transparency.
The hidden collision copy uses only trunk and branch sections, with Nanite disabled;
visible trees retain Nanite. Trees are static in this milestone.

Blender projects and downloaded originals are kept outside this repository.

## Grass (Poly Haven)

`Content/Grass/Medium/Meshes/`, `Content/Grass/Medium/Materials/` and `Content/Grass/Medium/Textures/` come from
[Grass Medium 01 by Poly Haven](https://polyhaven.com/a/grass_medium_01); `Content/Ground/Textures/LeafyGrass/`
comes from [Leafy Grass by Poly Haven](https://polyhaven.com/a/leafy_grass). Both are CC0 1.0 Universal
(`LICENSES/CC0-1.0.txt`) and pinned by size and MD5 in `Scripts/FetchPolyHaven.py`.

Changes: `Scripts/blender/ExportPolyHavenGrass.py` joins Grass Medium's LOD1 tufts into seeded square tiles
(1 m, 0.5 m and 0.25 m) and 1 x 0.25 m edge strips of shorter tufts, one tuft per 1/16 m cell. Colour maps are
premultiplied by their alpha and every map is written at 8 bits, 2K for colour and normals and 1K for masks.
Leafy Grass supplies only the textures for the ground under the tiles.

## Surface textures (ambientCG)

`Content/Surfaces/Textures/<asset>/` holds the 2K JPG colour, DirectX normal and roughness maps of:

| Asset | Use | Archive SHA-256 (`<asset>_2K-JPG.zip`) |
| --- | --- | --- |
| [Grass008](https://ambientcg.com/view?id=Grass008) | Fairway and green turf | `e83f37c63c1f5e3e4ee7d66cdb6b32277108c94e19cab7754595c5c60ed750e7` |
| [Ground093C](https://ambientcg.com/view?id=Ground093C) | Bunker sand | `7f0223582641a1407ff6050029ed46ad3c4e66f21a15ffb51880d092617f9ecf` |

Both are released under CC0 1.0 Universal (`LICENSES/CC0-1.0.txt`). `Scripts/FetchAmbientCG.py` downloads and
verifies them. The shared `M_SavannaSurface` material scales each texture's colour to a target colour, adds
broad variation and mowing stripes, and reduces normal detail at distance; no displacement, other maps or
Blender project is distributed.

## Desert ground (Poly Haven, ambientCG)

`Content/Ground/Textures/RedSand/` holds the 2K JPG colour, normal and roughness maps of
[Red Sand by Poly Haven](https://polyhaven.com/a/red_sand), pinned by size and MD5 in `Scripts/FetchPolyHaven.py`.
`Content/Ground/Textures/Rock029/` holds the 2K JPG colour and DirectX normal maps of
[Rock029 by ambientCG](https://ambientcg.com/view?id=Rock029), archive SHA-256
`88ae30780d19bda3577503df76fda3e2e1c01076f1e76a1d76d6dcd630d48fe2`, verified by `Scripts/FetchAmbientCG.py`.
`Content/Ground/Textures/Ground079L/` holds the 4K JPG colour and DirectX normal maps and a 1K roughness map of
[Ground079L by ambientCG](https://ambientcg.com/view?id=Ground079L), archive `Ground079L_4K-JPG.zip`, SHA-256
`94d7aa2b2a3fa23e4a6212c0e4050ec62fd4fb23e3fe1c598bdae9b6de06a935`, verified by `Scripts/FetchAmbientCG.py`.
It is Club Campestre San José's desert sand (the site recipe's `turf.native_sand`).
All three are CC0 1.0 Universal (`LICENSES/CC0-1.0.txt`). `Ground/Materials/M_SavannaGround` (`Scripts/BuildSavannaGround.py`)
scales each to target colours, places Rock029 in noise-shaped patches over the sand, and blends in the Leafy
Grass rough near play through a per-course mask. No displacement, ambient occlusion or other files of the archives
are distributed.

## Understory (Nature Essentials, CC BY 4.0)

The content in `Content/NatureEssentials/Meshes/`, `Content/NatureEssentials/Materials/` and
`Content/NatureEssentials/Textures/` is adapted from **"Realistic Nature Essentials" by CG Geek, made with
Graswald** ([product page](https://superhivemarket.com/products/nature-essentials-asset-pack)), used under the
[Creative Commons Attribution 4.0 International licence](https://creativecommons.org/licenses/by/4.0/). The full
text is in [LICENSES/CC-BY-4.0.txt](LICENSES/CC-BY-4.0.txt). This content keeps CC BY 4.0; the repository's MIT
licence does not cover it. No warranties are given, as the licence states.

Changes from the original pack, made by `Scripts/blender/ExportNatureEssentials.py` and `ne_rules.py`:

- chosen variants of grass, dead moss, rocks and oak seedlings
- meshes decimated to fixed triangle budgets
- leaf-litter patches assembled from the pack's oak leaves, twigs and small branches
- materials rebuilt for Unreal and recoloured for a dry savanna (tints and saturation in
  `Scripts/ImportNatureEssentials.py`)
- textures reduced to 2K colour and normal maps and 1K masks

The pack's own `.blend`, the GScatter add-on (GPL code) and other Graswald library items are not
distributed. The editable Blender project stays outside the repository.

## Original cut turf

`Content/CutTurf/` (its `Meshes/`, `Textures/`, `Materials/`, including `M_CutTurfSurface`, and `Presets/`)
contains original project
artwork, material graphs and presets covered by the repository's MIT licence. The grass
ribbons are generated by `Scripts/blender/turf_rules.py`; their surface textures are baked
by `BakeCutTurf.py`. No third-party meshes, textures or material graphs are used. The cloned rough
material retains references to the open sources credited above.

## Tee marker (Poly Haven)

`Content/Props/TeeMarker/` holds a half-log tee marker in black, blue, white and red. Its bark is made from
[Pine Bark by Dimitrios Savva, Poly Haven](https://polyhaven.com/a/pine_bark), CC0 1.0 Universal
(`LICENSES/CC0-1.0.txt`). These 2K JPG maps were used:

| File | Bytes | MD5 |
| --- | --- | --- |
| `pine_bark_diff_2k.jpg` | 3167561 | `d10980446d36a65a73081cf61bc84992` |
| `pine_bark_nor_gl_2k.jpg` | 4637035 | `ee1de039967165665060653a0e12e571` |
| `pine_bark_rough_2k.jpg` | 2085022 | `9ea974ea3e298b30ee3b7a21ec05b566` |
| `pine_bark_disp_2k.jpg` | 1259109 | `4f46a23fd05aed2f2c5ab948abb1e589` |
| `pine_bark_ao_2k.jpg` | 2874296 | `604da5925849b0270b7ec46c211d909d` |

Changes: the log, its slanted painted ends and its ground spikes are original geometry built in Blender, with
original paint, end-grain, raw-wood and brass shaders. The bark maps were displaced into a high-detail log and
baked with those shaders onto a 1,936-triangle mesh: one 2K colour map per paint colour, a 2K normal map and a 1K
occlusion-roughness-metallic map. The instances use `M_SavannaSolid`, which has no metallic input, so the spikes
are not metallic in Unreal. No Poly Haven file is distributed as downloaded. The Blender project and the
downloaded maps stay outside the repository.

## Player avatars (Fluent Emoji, MIT)

`Content/UI/Avatars/T_Avatar_*` are 24 images from
[Fluent Emoji by Microsoft](https://github.com/microsoft/fluentui-emoji) (the 3D style, 256 px PNGs), at commit
`1ffb34c752ecf5d402f04cfb4b392c77f57c54bc`. They are MIT licensed, Copyright (c) Microsoft Corporation; the
licence text is in [LICENSES/MIT-fluentui-emoji.txt](LICENSES/MIT-fluentui-emoji.txt) and must accompany copies
of these images. The game offers them as built-in player avatars (Settings › Player).

`Scripts/FetchFluentEmoji.py` lists each avatar's upstream file and pins it by size and SHA-256; it downloads them
into the Blender art root, outside the repository. `Scripts/ImportAvatars.py` imports them unchanged as UI textures
(one mip, uncompressed sRGB). Only the names differ from upstream: each avatar is named for its use, such as
`T_Avatar_Bogey` for the ghost. The 2026-11-24 import used the editor's texture import tool with the same settings.
