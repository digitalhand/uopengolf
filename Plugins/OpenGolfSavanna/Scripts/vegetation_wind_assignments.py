# SPDX-License-Identifier: MIT
"""Which vegetation moves in the wind, and how: the savanna's and the courses' own trees. Pure Python, so it can be
tested without Unreal.

The motion itself is the course kit's (vegetation_wind.py profiles, vegetation_wind_assets.py wiring).
To give more vegetation wind:
  1. pick a profile in vegetation_wind.PROFILES, or add one there (data only)
  2. add its material instances to MATERIALS, with the meshes whose size the motion scales to and the
     largest scale they are placed at
  3. add its placed meshes to MESHES, with the distance beyond which they hold still
  4. run ApplyVegetationWind.py, then the shimmer checks in AGENTS.md
Its parent material must call add_vegetation_wind; the savanna parents (card, solid and both grasses) do.
Cut turf, litter, moss, rocks and seedlings stay still.
"""
from dataclasses import dataclass
from fnmatch import fnmatchcase

import savanna_layout
import understory_layout

MOJAVE_PLUM = "/OpenGolfSavanna/Vegetation/Shrubs/MojaveDesertPlum"
# The Blender vegetation workflow's palm (vegetation/scripts/export_vegetation.py): about 5.6 m tall at scale 1.
MEXICAN_FAN_PALM = "/OpenGolfSavanna/Trees/MexicanFanPalm"
# Its realism pass (Mexican_Fan_Palm_Mature_v2.blend), imported next to it for comparison.
MEXICAN_FAN_PALM_V2 = "/OpenGolfSavanna/Trees/MexicanFanPalmV2"
JACARANDA = "/OpenGolfSavanna/Trees/Jacaranda"
# The Blender vegetation workflow's blue oak, variant 01: 35 ft (10.7 m) tall at scale 1.
BLUE_OAK_01 = "/OpenGolfSavanna/Trees/BlueOak01"
NE = "/OpenGolfSavanna/NatureEssentials/Meshes"
GRASS_MEDIUM = "/OpenGolfSavanna/Grass/Medium/Meshes/SM_GrassMedium_30cm_"
# Hunter Ranch's tree, a blue-oak stand-in (Plugins/HunterRanch/Scripts/ExportIslandTree.py): about 9 m tall at
# scale 1 and placed at 0.8-1.3 (Docs/CourseDesign/course_vegetation.md).
ISLAND_TREE = "/HunterRanch/Vegetation/Trees/IslandTree02"
ISLAND_TREE_MAX_SCALE = 1.3
# Largest scale of a vegetation preset's default ScaleRange (OpenGolfTerrain.h).
PRESET_MAX_SCALE = 1.3
TREE_MAX_SCALE = max(settings["scale_range"][1] for settings in savanna_layout.TREE_SETTINGS.values())
UNDERSTORY_MAX_SCALE = max(PRESET_MAX_SCALE, *(category["scale"][1] for category in understory_layout.CATEGORIES.values()
                                               if any("Grass" in mesh for mesh in category["meshes"])))


@dataclass(frozen=True)
class MaterialWind:
    profile: str
    # The tallest of these sets the height (and crown) the motion scales to.
    size_meshes: tuple
    # Leaves and blades flutter; trunks and branches leave it to them.
    flutter: bool = True
    # Largest scale its meshes are placed at: motion grows with the instance, and this sizes its bound.
    max_scale: float = PRESET_MAX_SCALE


TREE = (f"{JACARANDA}/Meshes/SM_Jacaranda",)
ISLAND = (f"{ISLAND_TREE}/Meshes/SM_IslandTree02",)
PLUM = (f"{MOJAVE_PLUM}/Meshes/SM_MojaveDesertPlum",)
PALM = (f"{MEXICAN_FAN_PALM}/Meshes/SM_MexicanFanPalm",)
PALM_V2 = (f"{MEXICAN_FAN_PALM_V2}/Meshes/SM_MexicanFanPalmV2",)
OAK_01 = (f"{BLUE_OAK_01}/Meshes/SM_BlueOak01",)
MATERIALS = {
    **{f"{MOJAVE_PLUM}/Materials/MI_MojaveDesertPlum_{part}": MaterialWind("BroadleafTree", PLUM, flutter=part == "Leaves")
       for part in ("Trunk", "Branches", "Twigs", "Leaves")},
    # No palm profile yet: the broadleaf sway, with flutter on the fan blades only.
    **{f"{MEXICAN_FAN_PALM}/Materials/MI_MexicanFanPalm_{part}": MaterialWind("BroadleafTree", PALM, flutter=part == "Fronds")
       for part in ("Trunk", "LeafBases", "Petioles", "Fronds")},
    **{f"{MEXICAN_FAN_PALM_V2}/Materials/MI_MexicanFanPalmV2_{part}": MaterialWind("BroadleafTree", PALM_V2, flutter=part == "Fronds")
       for part in ("Trunk", "LeafBases", "Petioles", "Fronds")},
    **{f"{BLUE_OAK_01}/Materials/MI_BlueOak01_{part}": MaterialWind("BroadleafTree", OAK_01, flutter=part == "Leaves")
       for part in ("Trunk", "Branches", "Leaves")},
    f"{JACARANDA}/Materials/MI_Jacaranda_Leaves": MaterialWind("BroadleafTree", TREE, max_scale=TREE_MAX_SCALE),
    f"{JACARANDA}/Materials/MI_Jacaranda_Branches": MaterialWind("BroadleafTree", TREE, flutter=False, max_scale=TREE_MAX_SCALE),
    f"{JACARANDA}/Materials/MI_Jacaranda_Trunk": MaterialWind("BroadleafTree", TREE, flutter=False, max_scale=TREE_MAX_SCALE),
    f"{ISLAND_TREE}/Materials/MI_IslandTree02_Leaves": MaterialWind("BroadleafTree", ISLAND, max_scale=ISLAND_TREE_MAX_SCALE),
    f"{ISLAND_TREE}/Materials/MI_IslandTree02_Branches": MaterialWind("BroadleafTree", ISLAND, flutter=False,
                                                                    max_scale=ISLAND_TREE_MAX_SCALE),
    f"{ISLAND_TREE}/Materials/MI_IslandTree02_Trunk": MaterialWind("BroadleafTree", ISLAND, flutter=False, max_scale=ISLAND_TREE_MAX_SCALE),
    "/OpenGolfSavanna/Grass/Medium/Materials/MI_GrassMedium01": MaterialWind("TallGrass", (f"{GRASS_MEDIUM}1m_A",)),
    "/OpenGolfSavanna/NatureEssentials/Materials/MI_NE_Grass": MaterialWind(
        "UnderstoryGrass", tuple(f"{NE}/SM_NE_Grass{name}" for name in ("Clump", "Seedy", "Small")), max_scale=UNDERSTORY_MAX_SCALE),
}

# Placed meshes (patterns allowed) that run their material's wind, and the distance in m beyond which they
# hold still. Trees stop at 150 m so their distant shadows stay cached; grass stops where it fades out.
MESHES = {
    PLUM[0]: 150.0,
    PALM[0]: 150.0,
    PALM_V2[0]: 150.0,
    OAK_01[0]: 150.0,
    f"{JACARANDA}/Meshes/SM_Jacaranda": 150.0,
    f"{ISLAND_TREE}/Meshes/SM_IslandTree02": 150.0,
    f"{GRASS_MEDIUM}*": 90.0,
    f"{NE}/SM_NE_Grass*": 60.0,
}


def package_path(path):
    """/A/B/SM_X from /A/B/SM_X.SM_X or /A/B/SM_X."""
    return path.split(".", 1)[0]


def mesh_wind_distance_m(mesh_path):
    """Hold-still distance for a placed mesh, or None when it does not move in the wind."""
    path = package_path(mesh_path)
    return next((distance for pattern, distance in MESHES.items() if fnmatchcase(path, pattern)), None)
