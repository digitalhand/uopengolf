# SPDX-License-Identifier: MIT
"""Build an editable course map from a prepared layout inside Unreal Editor.

Run headless with OPENGOLF_DESIGN_SOURCE (the folder prepare_course_site.py wrote) and OPENGOLF_DESIGN_DEST
(an empty content folder, such as /HunterRanch/Course) set, or from the Course Designer's Build button.
The author corrections named in the source's recipe.json are applied over the prepared layout. After the map
saves, the prepared layout it was built from is copied to Assets/Data/CourseDesign/<Course>/ (layout_snapshot.py),
where the release workflows publish it beside the course pack; commit it with the map.

Names follow Docs/ContentNaming.md (asset_naming.py): the map L_<Course>, the course definition DA_<Course>, the
terrain DA_<Course>_Terrain, and the ground squares under Generated/ (SM_Rough_Tile_0_-10). Each lake is a water body
(Water_Lake01, AOpenGolfWaterBody) whose bed is carved into the terrain before the squares are built.

A layout with a "practice_range" block (practice_range.py) builds a range map instead of a course: no holes and no
course definition. Its RangeSettings tees off at the block's tee, plays down its target line, and has its flag on the
putting green. PlacePracticeProps.py then adds the golf bag and the tee markers.
"""
import json
import math
import os
from pathlib import Path
import re
import sys

import unreal as ue

sys.path.insert(0, str(Path(__file__).resolve().parent))
from course_coordinates import AXES_TAG, EAST_SOUTH, GRID_FILE, unreal_xy  # noqa: E402
import asset_naming as names  # noqa: E402
import course_constants  # noqa: E402
import course_corrections  # noqa: E402
import course_hole  # noqa: E402
import course_recipe_turf  # noqa: E402
import course_surroundings  # noqa: E402
import course_validate  # noqa: E402
import course_water  # noqa: E402
import generated_folders  # noqa: E402
import layout_snapshot  # noqa: E402
import PlaceOutOfBounds  # noqa: E402

PRESETS = {"rough": "Rough", "fairway": "Fairway", "fringe": "Fringe", "green": "Green", "bunker": "Sand", "tee": "Fairway"}
PRESET_FOLDER = "/OpenGolfCourse/Terrain/Presets"
# Sample spacing in metres. The elevation grid is 1 m, so finer spacing on greens and bunkers keeps their edges
# and contours smooth rather than adding new height detail.
SPACING_M = {"rough": 2.0, "fairway": 1.0, "tee": 1.0, "fringe": 0.5, "green": 0.5, "bunker": 0.5}
OUTSIDE_SPACING_M = 4.0  # Rough beyond the play area, which is out of play and seen from afar.
PLAY_AREA_NAME = "PlayArea"  # No separator, so SaveCourseCorrections.py skips it: it is built, not map data.
TILE_M = course_constants.TILE_M
REGION_NAME_SEPARATOR = "|"  # SaveCourseCorrections.py splits "<surface>|<source id>".


def asset(folder, name, cls):
    factory = ue.DataAssetFactory()
    factory.set_editor_property("data_asset_class", cls)
    result = ue.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, cls, factory)
    if not result:
        raise RuntimeError("Could not create " + name)
    return result


def require(result, action):
    if result is None or result is False or (isinstance(result, tuple) and not result[0]):
        raise RuntimeError(f"{action} failed: {result}")


def position(point):
    return ue.Vector(*unreal_xy(point, 100), 0)


def load_layout(source):
    recipe = json.loads((source / "recipe.json").read_text(encoding="utf-8"))
    layout = json.loads((source / "source_layout.json").read_text(encoding="utf-8"))
    return course_corrections.apply(layout, course_corrections.read(recipe))


def apply_information(course, recipe, layout):
    """The round setup's Course information: location and designer from the site recipe, elevation from the layout."""
    course.set_editor_property("location", recipe.get("location", ""))
    course.set_editor_property("designer", recipe.get("designer", ""))
    course.set_editor_property("elevation_m", layout.get("elevation_m") or 0.0)


def preset_path(surface):
    """The course kit's surface preset, such as /OpenGolfCourse/Terrain/Presets/DA_TerrainSurface_Rough."""
    return f"{PRESET_FOLDER}/{names.join('DA_', 'TerrainSurface', surface)}"


def course_name(layout):
    return names.pascal(layout["name"])


def apply_preview(course, root, course_id):
    """Use the course plugin's menu image when rebuilding its definition."""
    name = names.texture(course_id, "D", "Preview")
    plugin = root.split("/")[1]
    source = Path(__file__).resolve().parents[2] / plugin / "Images" / f"{name}.png"
    if not source.is_file():
        return
    task = ue.AssetImportTask()
    task.filename = str(source)
    task.destination_path = root
    task.destination_name = name
    task.automated = True
    ue.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    texture = ue.EditorAssetLibrary.load_asset(f"{root}/{name}")
    if not isinstance(texture, ue.Texture2D):
        raise RuntimeError(f"Could not import the course preview from {source}")
    texture.set_editor_property("lod_group", ue.TextureGroup.TEXTUREGROUP_UI)
    texture.set_editor_property("compression_settings", ue.TextureCompressionSettings.TC_EDITOR_ICON)
    texture.set_editor_property("mip_gen_settings", ue.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    require(ue.EditorAssetLibrary.save_loaded_asset(texture), "Saving course preview")
    course.set_editor_property("preview", texture)


def terrain_definition(root, layout, presets, source):
    terrain = asset(root, names.course_terrain(course_name(layout)), ue.OpenGolfTerrainDefinition)
    terrain.set_editor_property("default_surface", presets["rough"])
    min_tile, max_tile = course_surroundings.tile_range([unreal_xy(point) for point in layout["boundary_m"]])
    # The shared terrain validator still expects a 63-quad Landscape border around its legacy detail rectangle.
    low = [math.floor(v * TILE_M / 63) * 63 for v in min_tile]
    high = [math.ceil(v * TILE_M / 63) * 63 for v in max_tile]
    for key, values in {"minimum_m": low, "maximum_m": high, "detail_minimum_m": [v + 63 for v in low],
                        "detail_maximum_m": [v - 63 for v in high]}.items():
        terrain.set_editor_property(key, ue.Vector2D(*values))
    terrain.set_editor_property("landscape_spacing_m", 1)
    play_area = layout.get("play_area_m")
    terrain.set_editor_property("detail_spacing_m", OUTSIDE_SPACING_M if play_area else SPACING_M["rough"])
    require(ue.OpenGolfTerrainBuilder.import_elevation(terrain, str(source / GRID_FILE)), "Elevation import")
    regions = []
    for r in ([{"id": None, "surface": "rough", "outline_m": play_area}] if play_area else []) + layout["regions"]:
        region = ue.OpenGolfTerrainRegion()
        region.name = PLAY_AREA_NAME if r["id"] is None else f"{r['surface']}{REGION_NAME_SEPARATOR}{r['id']}"
        # Native and bare ground have rough ball physics and get the course's desert material before the tile build.
        surface = "rough" if r["surface"] in ("native", "bare") else r["surface"]
        region.surface = presets[surface]
        region.spacing_m = SPACING_M[surface]
        region.outline_m = [ue.Vector2D(*unreal_xy(p)) for p in r["outline_m"]]
        regions.append(region)
    terrain.set_editor_property("regions", regions)
    return terrain, min_tile, max_tile


def hole_records(layout):
    holes = []
    for slot, record in enumerate(layout["holes"], start=1):
        route = record["routing_m"]
        hole = ue.GolfCourseHole()
        if record["number"] != slot:
            hole.set_editor_property("display_number", record["number"])
        hole.set_editor_property("par", record["par"])
        hole.set_editor_property("cup_cm", position(record["cup_m"]))
        hole.set_editor_property("routing_cm", [position(p) for p in route[1:-1]])
        tees = []
        for name, yards in record["published_yards"].items():
            tee = ue.GolfCourseTee()
            tee.set_editor_property("set_name", name)
            tee.set_editor_property("published_yards", yards)
            tee.set_editor_property("position_cm", position(record["tees_m"][name]))
            tees.append(tee)
        hole.set_editor_property("tees", tees)
        holes.append(hole)
    return holes


def range_settings(area, recipe, tee):
    """The map's one range controller: the tee, the flag, the daylight, the wind and the mowing."""
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    controller = actors.spawn_actor_from_class(ue.UOpenGolfRange, position(tee))
    controller.set_actor_label("RangeSettings")
    controller.set_editor_property("terrain", area)
    if mowing := course_recipe_turf.mowing_collection(recipe):
        collection = ue.load_asset(mowing)
        if not collection:
            raise RuntimeError(f"Missing mowing collection {mowing}")
        controller.set_editor_property("turf_mowing", collection)
    return controller


def practice_settings(area, recipe, practice):
    """RangeSettings of a practice range: an open target line, and the flag on the putting green."""
    controller = range_settings(area, recipe, practice["tee_m"])
    controller.set_editor_property("target_line_m", practice["length_m"])
    controller.build_default_layout()
    course_hole.place_flag(controller, area, unreal_xy(practice["cup_m"]))


def course_asset(root, recipe, layout):
    """The course definition the Courses screen plays: its holes, tees, card and menu image."""
    course = asset(root, names.course_definition(course_name(layout)), ue.GolfCourseDefinition)
    course.set_editor_property("display_name", recipe.get("display_name", layout["name"]))
    ue.EditorAssetLibrary.set_metadata_tag(course, AXES_TAG, EAST_SOUTH)
    apply_information(course, recipe, layout)
    apply_preview(course, root, course_name(layout))
    course.set_editor_property("layout", hole_records(layout))
    course.set_editor_property("holes", len(layout["holes"]))
    course.set_editor_property("par", sum(h["par"] for h in layout["holes"]))
    course.set_editor_property("length_m", sum(max(h["published_yards"].values()) for h in layout["holes"]) * 0.9144)
    course.set_editor_property("map", ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world())
    # The built area's edge, judged only on holes that no out-of-bounds line is played on.
    course.set_editor_property("InBoundsCm", [ue.Vector2D(*unreal_xy(p, 100)) for p in layout["boundary_m"]])
    require(ue.EditorAssetLibrary.save_loaded_asset(course), "Saving course")


def start_line(layout):
    """Where the editor opens the map: behind hole 1's back tee looking down its line of play, or behind a practice
    range's tee looking down the range."""
    if practice := layout.get("practice_range"):
        return practice["tee_m"], practice["target_m"]
    first = layout["holes"][0]
    back = max(first["published_yards"], key=first["published_yards"].get)
    return first["tees_m"][back], first["routing_m"][1]


def build(source, root):
    if not re.fullmatch(r"/[A-Za-z0-9_]+(?:/[A-Za-z0-9_]+)*", root):
        raise ValueError("Select a mounted Unreal content folder.")
    if not (source / GRID_FILE).is_file():
        raise ValueError(f"Prepare the course elevation again to generate {GRID_FILE}.")
    layout = load_layout(source)
    practice = layout.get("practice_range")
    if not practice and (not layout["holes"] or any(len(h["routing_m"]) < 2 or "cup_m" not in h for h in layout["holes"])):
        raise ValueError("Resolve missing or disconnected hole routes in the corrections file.")
    if not layout.get("boundary_m"):
        raise ValueError("Add a closed course boundary.")
    level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    library = ue.EditorAssetLibrary
    map_path = f"{root}/{names.course_map(course_name(layout))}"
    # Only the ground squares may stay: a square whose content is unchanged keeps its folder (BuildCourseTile).
    held = course_validate.destination_problems(library.list_assets(root, recursive=True), root, names.generated_tiles(root))
    if held:
        raise ValueError(held[0])
    if ue.EditorLoadingAndSavingUtils.get_dirty_map_packages() or ue.EditorLoadingAndSavingUtils.get_dirty_content_packages():
        raise ValueError("Save your editor changes before building a new course.")
    recipe = json.loads((source / "recipe.json").read_text(encoding="utf-8"))
    # The site recipe's "turf" block can give the course its own surface presets (course_recipe_turf.py).
    preset_paths = course_recipe_turf.surface_presets(recipe, {k: preset_path(v) for k, v in PRESETS.items()})
    mowing, native_sand = course_recipe_turf.mowing_collection(recipe), course_recipe_turf.native_sand(recipe)
    missing_field = []
    runtime_blades = course_recipe_turf.blades(recipe) == "runtime"
    if recipe.get("turf", {}).get("bake_from_layout") or runtime_blades:
        sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "OpenGolfSavanna" / "Scripts"))
        import course_turf
        # A practice range's blades are baked (course_turf.blade_mode), refused here before anything is made.
        course_turf.blade_mode(recipe)
    if recipe.get("turf", {}).get("bake_from_layout"):
        preset_paths = {k: preset_path(v) for k, v in PRESETS.items()}
        missing_field = course_turf.missing_field_files(course_name(layout))
    # Everything the build needs is checked before the level is made: files left by a failed build block the next one.
    course_validate.require_valid(
        course_validate.recipe_problems(recipe),
        course_validate.build_problems(layout, [*preset_paths.values(), *([mowing] if mowing else [])], missing_field,
                                       library.does_asset_exist), log=ue.log_warning)
    if not level.new_level(map_path):
        raise RuntimeError("Could not create " + map_path)
    presets = {k: ue.load_asset(path) for k, path in preset_paths.items()}
    missing = [preset_paths[k] for k, preset in presets.items() if not preset]
    if missing:
        raise RuntimeError(f"Missing surface presets: {missing}")
    terrain, min_tile, max_tile = terrain_definition(root, layout, presets, source)
    area = actors.spawn_actor_from_class(ue.OpenGolfTerrainArea, ue.Vector())
    area.set_actor_label(f"TerrainArea_{course_name(layout)}")
    area.set_editor_property("definition", terrain)
    # A new course can create its field-bound presets on its first build, before any tile takes a material.
    if recipe.get("turf", {}).get("bake_from_layout"):
        import ApplyCourseTurf
        course_id = course_name(layout)
        ApplyCourseTurf.apply(course_id, area, verify_outlines=False)
        # The mask reads the mapped rough by its regions' names, so it is traced before they take their presets.
        native, mapped_rough, bare = ApplyCourseTurf.native_ground(course_id, terrain, native_sand)
        terrain.set_editor_property("default_surface", native)
        regions = list(terrain.regions)
        for region in regions:
            surface = course_turf.region_surface(str(region.name))
            if str(region.name) == PLAY_AREA_NAME or surface == "native":
                region.surface = native
            elif surface == "rough":
                region.surface = mapped_rough
            elif surface == "bare":
                region.surface = bare
            elif surface in course_turf.GROUND:
                region.surface = ue.load_asset(course_turf.preset_path(course_id, surface))
        terrain.set_editor_property("regions", regions)
    for index, lake in enumerate(layout["water"], start=1):
        course_water.lake_body([ue.Vector2D(*unreal_xy(p, 100)) for p in lake["outline_m"]], index)
    ue.OpenGolfTerrainBuilder.sync_water_beds(area)
    tiles = [(col, row) for row in range(min_tile[1], max_tile[1]) for col in range(min_tile[0], max_tile[0])]
    tile_root = names.generated_tiles(root)
    kept = generated_folders.run_folders(library, tile_root, ("Tile_",))
    with ue.ScopedSlowTask(len(tiles), "Building course ground") as task:
        for col, row in tiles:
            task.enter_progress_frame(1)
            # A square whose content is unchanged reuses its folder; the water zone is fitted once, after the last one.
            require(ue.OpenGolfTerrainBuilder.build_course_tile(area, ue.IntPoint(col, row), tile_root, False), f"Tile {col},{row}")
    ue.OpenGolfTerrainBuilder.update_water_zone(area)
    new = generated_folders.run_folders(library, tile_root, ("Tile_",)) - kept
    # The land out to the horizon and the sea beside the course, when the site recipe has them.
    surroundings = course_surroundings.build(area, source, recipe, min_tile, max_tile, names.generated_backdrop(root))
    # The out-of-bounds lines the author can reshape (course_bounds.py); without any, InBoundsCm below judges alone.
    for line in layout.get("out_of_bounds", []):
        PlaceOutOfBounds.bounds_actor(line)
    if practice:
        practice_settings(area, recipe, practice)
    else:
        range_settings(area, recipe, next(iter(layout["holes"][0]["tees_m"].values()))).build_default_layout()
        course_asset(root, recipe, layout)
    if runtime_blades:
        # The game places the blades round play from these (ApplyCourseTurf.py --blades); the map holds none.
        import ApplyCourseTurf
        ApplyCourseTurf.set_runtime_blades(course_name(layout), area)
    tee, aim = start_line(layout)
    require(ue.OpenGolfTerrainBuilder.set_start_view(area, position(tee), position(aim)), "Setting the start view")
    require(library.save_loaded_asset(terrain), "Saving terrain")
    require(level.save_current_level(), "Saving map")
    # Squares the new map no longer uses: once it is saved, the asset registry shows which ones those are.
    removed, _ = generated_folders.remove_unreferenced(library, [tile_root], prefixes=("Tile_",), log=ue.log)
    ue.log(f"COURSE_TILES reused={len(tiles) - len(new)} built={len(new)} removed={len(removed)}")
    site = layout_snapshot.site_folder(course_name(layout))
    changed = layout_snapshot.write_snapshot(source, site)
    ue.log(f"COURSE_LAYOUT_SNAPSHOT {site} changed={','.join(changed) or 'none'}")
    ue.log(f"COURSE_BUILD_COMPLETE {map_path} tiles={len(tiles)} regions={len(layout['regions'])} lakes={len(layout['water'])} "
           f"out_of_bounds={len(layout.get('out_of_bounds', []))} surroundings={','.join(surroundings) or 'none'}")


if __name__ == "__main__":
    build(Path(os.environ["OPENGOLF_DESIGN_SOURCE"]).resolve(), os.environ["OPENGOLF_DESIGN_DEST"])
