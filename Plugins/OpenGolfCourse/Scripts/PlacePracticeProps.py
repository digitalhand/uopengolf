# SPDX-License-Identifier: MIT
"""Stand a built practice range's flag, tee markers and golf bag on its ground, and save the map.

Run inside Unreal Editor after build_course.py has built the range, once the opened map's ground answers traces: after
about 100 frames, or several hundred the first time a new build is opened, while its meshes compile.

    py "<project>/Plugins/OpenGolfCourse/Scripts/PlacePracticeProps.py" --map /TrainingRange/Course/L_TrainingRange

The spots are the first Training range's (L_SavannaRange, 2026-12-16), as its author left them: a rock on each side of
the tee box and the bag to the left of it. A run replaces the props it placed before, so it can run again after a
rebuild; props moved by hand go back to these spots. Training shows the bag; a course round hides it.
"""
import argparse

import unreal as ue

ROCK = "/OpenGolfSavanna/NatureEssentials/Meshes/SM_NE_RockLight_A"
ROCK_SCALE = (0.125, 0.140625, 0.125)
FOLDER = "Range/Props"
TAG = "OpenGolf.PracticeProp"
# Label, centimetres ahead of the tee and right of the target line, and yaw from it in degrees.
ROCKS = (("TeeMarker_Left", 100, -190, -70), ("TeeMarker_Right", 100, 180, -70))
BAG = ("TrainingGolfBag", -10, -340, 132.25)


def ground(area, range_actor, ahead, right):
    """The ground (position, normal) at an offset from the tee; the target line runs down world +X."""
    tee = range_actor.get_actor_location()
    hit = area.ground_at(ue.Vector(tee.x + ahead, tee.y + right, tee.z), ue.CollisionChannel.ECC_VISIBILITY)
    if not hit:
        raise RuntimeError("The ground answers no traces yet: let the map tick, then run this again")
    return hit


def stand(actor, label, at, normal, yaw):
    forward = ue.MathLibrary.get_forward_vector(ue.Rotator(roll=0, pitch=0, yaw=yaw))
    actor.set_actor_location_and_rotation(at, ue.MathLibrary.make_rot_from_zx(normal, forward), False, True)
    actor.set_actor_label(label)
    actor.set_folder_path(FOLDER)
    actor.set_editor_property("tags", [TAG])


def place(map_path):
    levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    if (not world or world.get_path_name().split(".")[0] != map_path) and not levels.load_level(map_path):
        raise RuntimeError(f"Could not open {map_path}")
    placed = actors.get_all_level_actors()
    ranges = [a for a in placed if isinstance(a, ue.UOpenGolfRange)]
    if len(ranges) != 1 or not ranges[0].get_editor_property("terrain"):
        raise RuntimeError(f"{map_path} needs one RangeSettings with a terrain")
    controller, area = ranges[0], ranges[0].get_editor_property("terrain")
    for old in placed:
        if TAG in [str(tag) for tag in old.tags]:
            actors.destroy_actor(old)
    spots = {spot[0]: ground(area, controller, spot[1], spot[2]) for spot in (*ROCKS, BAG)}
    mesh = ue.load_asset(ROCK)
    if not mesh:
        raise RuntimeError(f"Missing {ROCK}")
    for label, _, _, yaw in ROCKS:
        rock = actors.spawn_actor_from_object(mesh, ue.Vector())
        stand(rock, label, *spots[label], yaw)
        rock.set_actor_scale3d(ue.Vector(*ROCK_SCALE))
    bag = actors.spawn_actor_from_class(ue.TrainingGolfBag, ue.Vector())
    stand(bag, BAG[0], *spots[BAG[0]], BAG[3])
    controller.align_layout_to_terrain()
    if not levels.save_current_level():
        raise RuntimeError("Could not save the map")
    ue.log(f"OPEN_GOLF_PRACTICE_PROPS {map_path}: {len(spots)} props beside the tee")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--map", required=True)
    place(parser.parse_args().map)
