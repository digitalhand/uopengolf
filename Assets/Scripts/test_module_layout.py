# SPDX-License-Identifier: MIT
"""Editor tools live in editor modules: the game's runtime module and the course plugin's runtime module ship in the
game, so they hold no editor tooling and name no course's content."""
import json
import re
from pathlib import Path
import unittest

PROJECT = Path(__file__).resolve().parents[2]
GAME = PROJECT / "Source" / "UOpenGolf"
COURSE_SOURCE = PROJECT / "Plugins" / "OpenGolfCourse" / "Source"
# Editor-only modules the game's tools need; the game module may still link UnrealEd and Water for its tests.
EDITOR_TOOL_MODULES = ("DesktopPlatform", "PythonScriptPlugin", "ToolMenus", "UMGEditor", "AssetTools")


def modules(build_cs):
    """Every quoted module name in a .Build.cs file."""
    return set(re.findall(r'"([A-Za-z0-9_]+)"', build_cs.read_text(encoding="utf-8")))


class EditorModuleTests(unittest.TestCase):
    def test_the_project_has_an_editor_module(self):
        project = json.loads((PROJECT / "UOpenGolf.uproject").read_text(encoding="utf-8"))
        editor = [m for m in project["Modules"] if m["Name"] == "UOpenGolfEditor"]
        self.assertEqual(len(editor), 1, "UOpenGolf.uproject lists the UOpenGolfEditor module")
        self.assertEqual(editor[0]["Type"], "Editor")
        self.assertTrue((PROJECT / "Source" / "UOpenGolfEditor" / "UOpenGolfEditor.Build.cs").is_file())

    def test_only_the_editor_target_builds_it(self):
        editor_target = (PROJECT / "Source" / "UOpenGolfEditor.Target.cs").read_text(encoding="utf-8")
        game_target = (PROJECT / "Source" / "UOpenGolf.Target.cs").read_text(encoding="utf-8")
        self.assertIn('ExtraModuleNames.Add("UOpenGolfEditor")', editor_target)
        self.assertNotIn("UOpenGolfEditor", game_target)

    def test_the_game_module_holds_no_editor_tools(self):
        self.assertFalse((GAME / "Private" / "Editor").exists(), "Source/UOpenGolf/Private/Editor moved to UOpenGolfEditor")
        linked = modules(GAME / "UOpenGolf.Build.cs")
        self.assertEqual(sorted(linked & set(EDITOR_TOOL_MODULES)), [])

    def test_the_course_plugin_names_no_course_content(self):
        """OpenGolfCourse is shared by every course; which script redraws a course's turf is project config."""
        named = [f"{path.relative_to(PROJECT).as_posix()}:{number}"
                 for path in sorted(COURSE_SOURCE.rglob("*")) if path.suffix in (".h", ".cpp")
                 for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
                 if "OpenGolfSavanna/" in line]
        self.assertEqual(named, [])

    def test_the_game_loads_nothing_from_the_course_art_plugin(self):
        """OpenGolfSavanna is art for the courses; what the game itself shows, such as the avatars, is in /Game."""
        loads = [f"{path.relative_to(PROJECT).as_posix()}:{number}"
                 for path in sorted((GAME / "Private").rglob("*")) + sorted((GAME / "Public").rglob("*"))
                 if path.suffix in (".h", ".cpp") and "Tests" not in path.relative_to(GAME).parts
                 for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
                 if 'TEXT("/OpenGolfSavanna/' in line]
        self.assertEqual(loads, [])

    def test_course_packs_check_their_files_without_the_game_updater(self):
        """Course downloads verify their files with SHA-256, which the OpenHash plugin holds for them and the updater."""
        course = GAME / "Private" / "Course"
        uses = [f"{path.relative_to(PROJECT).as_posix()}:{number}"
                for path in sorted(course.rglob("*")) if path.suffix in (".h", ".cpp")
                for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
                if re.match(r'\s*#include\s+"GameUpdate', line) or "GameUpdate::" in line]
        self.assertEqual(uses, [])
        plugin = json.loads((PROJECT / "Plugins" / "OpenHash" / "OpenHash.uplugin").read_text(encoding="utf-8"))
        self.assertEqual([(m["Name"], m["Type"]) for m in plugin["Modules"]], [("OpenHash", "Runtime")])
        updater = json.loads((PROJECT / "Plugins" / "OpenGameUpdate" / "OpenGameUpdate.uplugin").read_text(encoding="utf-8"))
        self.assertIn("OpenHash", [p["Name"] for p in updater.get("Plugins", [])])
        self.assertFalse((PROJECT / "Plugins" / "OpenGameUpdate" / "Source" / "OpenGameUpdate" / "Public" / "GameUpdateHash.h").exists())


if __name__ == "__main__":
    unittest.main()
