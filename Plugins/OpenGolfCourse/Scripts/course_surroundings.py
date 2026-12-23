# SPDX-License-Identifier: MIT
"""The land and sea around a built course: its backdrop (UOpenGolfTerrainBuilder::BuildBackdrop) and its ocean
(AOpenGolfOcean), from what prepare_course_backdrop.py wrote into the course's source folder.

build_course.py builds them after the ground squares when the site recipe has a "backdrop" or an "ocean" block, and
BuildCourseBackdrop.py rebuilds them on a built course. The plain functions here run without Unreal, for the tests.
"""
import json
import math

from course_constants import TILE_M

BACKDROP_FILE = "backdrop_east_south.oge"
SHORE_FILE = "shore_east_south.json"
MARGIN_TILES = 2  # Ground squares beyond the boundary on every side.
OCEAN_LABEL = "Ocean"


def tile_range(boundary):
    """The ground squares a course is built in: its boundary (terrain metres) and MARGIN_TILES around it, as the
    first square and the one past the last, on each axis."""
    low = [math.floor(min(p[i] for p in boundary) / TILE_M) - MARGIN_TILES for i in range(2)]
    high = [math.ceil(max(p[i] for p in boundary) / TILE_M) + MARGIN_TILES for i in range(2)]
    return low, high


def ocean_placement(shore):
    """An ocean's settings in world centimetres from a prepared shore, whose points are course metres east and south:
    the terrain's own axes, with the terrain area at the world's origin."""
    def cm(point):
        return [round(point[0] * 100, 1), round(point[1] * 100, 1)]
    return {"land_cm": [cm(p) for p in shore["land_m"]], "zone_min_cm": cm(shore["zone_min_m"]),
            "zone_max_cm": cm(shore["zone_max_m"]), "level_cm": shore["sea_level_m"] * 100,
            "toward_deg": shore["swell_toward_deg"]}


def build(area, source, recipe, low, high, folder):
    """Build the backdrop into folder and place the ocean, as the recipe asks; returns what was built."""
    import unreal as ue
    built = []
    if recipe.get("backdrop"):
        grid = source / BACKDROP_FILE
        if not grid.is_file():
            raise ValueError(f"Prepare the course site again to generate {BACKDROP_FILE}.")
        result = ue.OpenGolfTerrainBuilder.build_backdrop(area, ue.IntPoint(*low), ue.IntPoint(*high), str(grid), folder)
        if result is False or (isinstance(result, tuple) and not result[0]):
            raise RuntimeError(f"Backdrop failed: {result}")
        built.append("backdrop")
    if recipe.get("ocean"):
        shore = source / SHORE_FILE
        if not shore.is_file():
            raise ValueError(f"Prepare the course site again to generate {SHORE_FILE}.")
        place_ocean(ocean_placement(json.loads(shore.read_text(encoding="utf-8"))), recipe["ocean"])
        built.append("ocean")
    return built


def apply_ocean_look(ocean, settings, load_asset):
    """Apply course overrides before SetShore sets the direction and rebuilds the water zone."""
    for key, path in settings.get("materials", {}).items():
        material = load_asset(path)
        if not material:
            raise ValueError(f"Missing ocean material: {path}")
        ocean.set_editor_property(key, material)
    if settings.get("swell"):
        swell = ocean.get_editor_property("swell")
        for key, value in settings["swell"].items():
            swell.set_editor_property(key, value)
        ocean.set_editor_property("swell", swell)


def place_ocean(placement, settings):
    """The level's one ocean, spawned the first time, set to placement (ocean_placement)."""
    import unreal as ue
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    oceans = [a for a in actors.get_all_level_actors() if isinstance(a, ue.OpenGolfOcean)]
    for extra in oceans[1:]:
        actors.destroy_actor(extra)
    ocean = oceans[0] if oceans else actors.spawn_actor_from_class(ue.OpenGolfOcean, ue.Vector())
    ocean.set_actor_label(OCEAN_LABEL)
    ocean.set_folder_path("Water")
    apply_ocean_look(ocean, settings, ue.load_asset)
    ocean.set_shore([ue.Vector2D(*p) for p in placement["land_cm"]], ue.Vector2D(*placement["zone_min_cm"]),
                    ue.Vector2D(*placement["zone_max_cm"]), placement["level_cm"], placement["toward_deg"])
    return ocean
