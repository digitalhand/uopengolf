# SPDX-License-Identifier: MIT
"""Rebuilds every water body in a map over its ground as built (AOpenGolfWaterBody::RebuildWater) and saves the map.

Each body's water fills the ground below its level that its outline reaches, so its edge is wherever the level meets
the ground, and the Water plugin draws it: one lake per body of water, inside a Water Zone that takes the built terrain
as its ground. The plugin builds lakes in the editor only, so a map must be rebuilt here and saved before it is played
or packaged. Training rebuilds on its own whenever its turf regenerates; run this on a course map, such as Hunter
Ranch, after the water code or a lake changes. It does not carve the beds: if a lake's outline or level moved, run
MigrateCourseWater.py instead, which carves them and rebuilds the ground squares they reach (and refills the water).

Run it headless with the editor closed (the map is otherwise open and locked):

    UnrealEditor-Cmd.exe <UOpenGolf.uproject> -unattended -nosplash -nopause -nosound -RenderOffscreen
        -DisablePlugins=ModelContextProtocol "-ExecCmds=\"py <this file> --map /HunterRanch/Course/L_HunterRanch,QUIT_EDITOR\""

It writes what it did to Saved/RebuildWater.txt.
"""
import argparse
from pathlib import Path

import unreal as ue

PROJECT = Path(__file__).resolve().parents[3]
REPORT = PROJECT / 'Saved/RebuildWater.txt'


def rebuild(map_path, lines):
    level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    if not level.load_level(map_path):
        raise RuntimeError(f'Could not open {map_path}')
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    bodies = [a for a in actors.get_all_level_actors() if isinstance(a, ue.OpenGolfWaterBody)]
    if not bodies:
        lines.append(f'{map_path} has no water bodies; nothing to do.')
        return True
    for body in bodies:
        body.modify()
        body.rebuild_water()
        lakes = body.get_editor_property('lakes')
        lines.append(f'{body.get_actor_label()}: filled at level {body.get_level_cm():.1f} cm, drawn by {len(lakes)} lake(s).')
    zones = [a for a in actors.get_all_level_actors() if isinstance(a, ue.WaterZone)]
    lines.append(f'{len(zones)} water zone(s).')
    if not level.save_current_level():
        raise RuntimeError(f'Could not save {map_path}')
    lines.append(f'Saved {map_path}. Any spill or empty-water warnings are in the Output Log.')
    return True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--map', required=True, help='The map, such as /HunterRanch/Course/L_HunterRanch')
    arguments = parser.parse_args()
    lines = []
    try:
        ok = rebuild(arguments.map, lines)
    except Exception as error:  # The report is the only output a headless run leaves.
        lines.append(f'Failed: {error!r}')
        ok = False
    lines.append('COMPLETE' if ok else 'FAILED')
    REPORT.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    for line in lines:
        ue.log(line)


main()
