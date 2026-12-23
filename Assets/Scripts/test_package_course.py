# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile
import unittest
from unittest import mock

from Assets.Scripts import package_course
from Assets.Scripts.package_course import (cook_commands, layout_files, merge_entry, parse_args, publish, run_cook,
                                           sha256_file)

ROOT = Path(package_course.__file__).resolve().parents[2]


def entry(version="3", platform="Linux", game_version="0.2.0"):
    return {"id": "HunterRanch", "name": "Hunter Ranch", "definition": "/HunterRanch/Course/DA_HunterRanch.DA_HunterRanch",
            "version": version, "platform": platform, "game_version": game_version, "files": []}


class PublishTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.host = self.root / "host"
        self.paks = []
        for suffix, body in ((".pak", b"pak"), (".utoc", b"toc"), (".ucas", b"cas" * 10)):
            path = self.root / f"HunterRanchLinux{suffix}"
            path.write_bytes(body)
            self.paks.append(path)
        self.layout = []
        for name, body in (("source_layout.json", "{}"), ("source.geojson", "{}"), ("corrections.json", "{}"), ("LICENSE.md", "ODbL")):
            path = self.root / name
            path.write_text(body)
            self.layout.append(path)

    def tearDown(self):
        self.temp.cleanup()

    def test_pack_files_are_renamed_hashed_and_listed(self):
        publish(self.paks, self.host, entry(), self.layout)
        catalog = json.loads((self.host / "catalog.json").read_text())
        files = catalog["courses"][0]["files"]
        self.assertEqual([f["name"] for f in files], ["Course.pak", "Course.utoc", "Course.ucas"])
        cas = self.host / "HunterRanch/3/Linux/Course.ucas"
        self.assertEqual(files[2]["size"], 30)
        self.assertEqual(files[2]["sha256"], hashlib.sha256(cas.read_bytes()).hexdigest())

    def test_the_derived_layout_is_published_beside_the_pack(self):
        publish(self.paks, self.host, entry(), self.layout)
        course = json.loads((self.host / "catalog.json").read_text())["courses"][0]
        self.assertEqual(course["layout"], "HunterRanch/3/layout/")
        self.assertIn("OpenStreetMap", course["attribution"])
        published = sorted(p.name for p in (self.host / "HunterRanch/3/layout").iterdir())
        self.assertEqual(published, ["LICENSE.md", "corrections.json", "source.geojson", "source_layout.json"])

    def test_a_second_platform_shares_the_layout_and_both_stay_listed(self):
        publish(self.paks, self.host, entry(), self.layout)
        publish(self.paks, self.host, entry(platform="Windows"), self.layout)
        courses = json.loads((self.host / "catalog.json").read_text())["courses"]
        self.assertEqual(sorted(c["platform"] for c in courses), ["Linux", "Windows"])

    def test_a_published_version_is_never_overwritten(self):
        publish(self.paks, self.host, entry(), self.layout)
        with self.assertRaisesRegex(ValueError, "already exists"):
            publish(self.paks, self.host, entry(), self.layout)

    def test_a_newer_version_replaces_the_catalog_entry_but_keeps_old_files(self):
        publish(self.paks, self.host, entry("3"), self.layout)
        publish(self.paks, self.host, entry("4"), self.layout)
        courses = json.loads((self.host / "catalog.json").read_text())["courses"]
        self.assertEqual([c["version"] for c in courses], ["4"])
        self.assertTrue((self.host / "HunterRanch/3/Linux/Course.pak").is_file())


class MergeEntryTests(unittest.TestCase):
    def test_replaces_only_the_same_course_platform_and_game_version(self):
        catalog = {"courses": [entry("1"), entry("1", "Windows"), entry("1", game_version="0.1.0")]}
        merged = merge_entry(catalog, entry("2"))
        self.assertEqual([(c["version"], c["platform"], c["game_version"]) for c in merged["courses"]],
                         [("1", "Windows", "0.2.0"), ("1", "Linux", "0.1.0"), ("2", "Linux", "0.2.0")])

    def test_returns_a_new_catalog_and_leaves_the_input_alone(self):
        catalog = {"courses": [entry("1")], "note": "kept"}
        merged = merge_entry(catalog, entry("2"))
        self.assertEqual([c["version"] for c in catalog["courses"]], ["1"])
        self.assertEqual(merged["note"], "kept")
        self.assertIsNot(merged, catalog)


class HashTests(unittest.TestCase):
    def test_matches_hashlib_across_several_chunks(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "Course.ucas"
            body = bytes(range(256)) * 9000  # Larger than one read chunk.
            path.write_bytes(body)
            self.assertEqual(sha256_file(path), hashlib.sha256(body).hexdigest())


class LayoutFileTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.site = Path(self.temp.name)
        for name, body in (("source_layout.json", "{}"), ("source.geojson", "{}"), ("corrections.json", "{}"),
                           ("LICENSE.md", "ODbL")):
            (self.site / name).write_text(body)

    def tearDown(self):
        self.temp.cleanup()

    def test_layout_files_come_from_the_committed_course_folder(self):
        self.assertEqual([p.name for p in layout_files(self.site)],
                         ["source_layout.json", "source.geojson", "corrections.json", "LICENSE.md"])

    def test_corrections_are_optional(self):
        (self.site / "corrections.json").unlink()
        self.assertEqual([p.name for p in layout_files(self.site)], ["source_layout.json", "source.geojson", "LICENSE.md"])

    def test_the_licence_note_is_required(self):
        (self.site / "LICENSE.md").unlink()
        with self.assertRaisesRegex(FileNotFoundError, "LICENSE.md"):
            layout_files(self.site)

    def test_a_missing_layout_file_stops_publishing(self):
        (self.site / "source_layout.json").unlink()
        with self.assertRaisesRegex(FileNotFoundError, "source_layout.json"):
            layout_files(self.site)

    def test_the_committed_hunter_ranch_snapshot_is_complete(self):
        site = Path(package_course.__file__).resolve().parents[2] / "Assets/Data/CourseDesign/HunterRanch"
        self.assertEqual([p.name for p in layout_files(site)],
                         ["source_layout.json", "source.geojson", "corrections.json", "LICENSE.md"])


class CookCommandTests(unittest.TestCase):
    ENGINE = Path("/engine")
    PROJECT = Path("/project/UOpenGolf.uproject")
    WORK = Path("/project/Saved/CoursePackaging")

    def commands(self, **options):
        return cook_commands(self.ENGINE, self.PROJECT, "Linux", "HunterRanch", self.WORK, Path("/stage"), **options)

    def test_without_a_base_release_it_cooks_its_own_base_first(self):
        base, dlc = self.commands(release="Courses-0.2.4")
        self.assertIn("-build", base)
        self.assertIn("-createreleaseversion=Courses-0.2.4", base)
        self.assertIn(f"-createreleaseversionroot={self.WORK / 'Releases'}", base)
        self.assertIn("-basedonreleaseversion=Courses-0.2.4", dlc)

    def test_its_own_base_has_the_maps_the_game_ships(self):
        base, _ = self.commands(release="Courses-0.2.4")
        ini = (package_course.ROOT / "Config/DefaultGame.ini").read_text(encoding="utf-8")
        shipped = re.findall(r'^\+MapsToCook=\(FilePath="([^"]+)"\)', ini, re.MULTILINE)
        self.assertIn("/TrainingRange/Course/L_TrainingRange", shipped)
        self.assertIn("-map=" + "+".join(shipped), base)

    def test_a_base_release_cooks_only_the_course(self):
        commands = self.commands(release="Courses-0.2.4", base_release=True)
        self.assertEqual(len(commands), 1)
        dlc = commands[0]
        self.assertIn("-dlcname=HunterRanch", dlc)
        self.assertIn("-basedonreleaseversion=Courses-0.2.4", dlc)
        self.assertIn(f"-basedonreleaseversionroot={self.WORK / 'Releases'}", dlc)
        self.assertIn(f"-stagingdirectory={Path('/stage')}", dlc)
        self.assertFalse(any(arg.startswith("-createreleaseversion") for arg in dlc))
        self.assertNotIn("-build", dlc)

    def test_windows_uses_the_batch_file(self):
        (dlc,) = cook_commands(self.ENGINE, self.PROJECT, "Win64", "HunterRanch", self.WORK, Path("/stage"),
                               release="Courses-0.2.4", base_release=True, windows=True)
        self.assertTrue(dlc[0].endswith("RunUAT.bat"))
        self.assertIn("-platform=Win64", dlc)

    def test_the_course_cook_keeps_the_engines_base_content_check(self):
        # With -DLCIncludeEngineContent, UAT drops -errorOnEngineContentUse and a pack can refer to content that
        # neither it nor the base game has: Hunter Ranch's bunkers and lake shipped without their materials.
        for commands in (self.commands(release="Courses-0.2.4"), self.commands(release="Courses-0.2.4", base_release=True)):
            self.assertNotIn("-DLCIncludeEngineContent", commands[-1])


class RunCookTests(unittest.TestCase):
    def failing(self):
        return mock.patch.object(package_course.subprocess, "run", side_effect=subprocess.CalledProcessError(1, "uat"))

    def test_a_failed_course_cook_names_the_base_content_fix(self):
        with self.failing(), self.assertRaisesRegex(RuntimeError, "course cook failed.*DirectoriesToAlwaysCook"):
            run_cook(["uat"], dlc=True)

    def test_a_failed_base_cook_is_reported_plainly(self):
        with self.failing(), self.assertRaises(RuntimeError) as raised:
            run_cook(["uat"], dlc=False)
        self.assertIn("base cook failed", str(raised.exception))
        self.assertNotIn("DirectoriesToAlwaysCook", str(raised.exception))

    def test_a_cook_that_succeeds_raises_nothing(self):
        with mock.patch.object(package_course.subprocess, "run") as run:
            run_cook(["uat", "-cook"], dlc=True)
        run.assert_called_once_with(["uat", "-cook"], check=True)


class BaseContentTests(unittest.TestCase):
    """The base game must ship what build_course.py builds every course from, so packs can refer to it."""

    def always_cooked(self):
        text = (ROOT / "Config/DefaultGame.ini").read_text(encoding="utf-8")
        return re.findall(r'^\+DirectoriesToAlwaysCook=\(Path="([^"]+)"\)', text, re.MULTILINE)

    def test_the_course_kit_is_always_cooked(self):
        self.assertIn("/OpenGolfCourse", self.always_cooked())

    def test_shared_content_only_the_course_packs_use_is_always_cooked(self):
        # Hunter Ranch places the oak, the red marker and the pond water, and every course's turf materials are
        # instances of the shared ones. Training, the base game's own map, uses only some of them.
        for folder in ("/OpenGolfSavanna/Trees/BlueOak01", "/OpenGolfSavanna/Props/TeeMarker",
                       "/OpenGolfSavanna/CutTurf/Materials", "/OpenGolfSavanna/Water"):
            self.assertIn(folder, self.always_cooked())
            self.assertTrue((ROOT / "Plugins" / folder.lstrip("/").replace("/", "/Content/", 1)).is_dir(), folder)

    def test_the_kit_holds_build_courses_presets_and_water(self):
        # build_course.py imports unreal, so its kit folders are read as text.
        build = (ROOT / "Plugins/OpenGolfCourse/Scripts/build_course.py").read_text(encoding="utf-8")
        self.assertIn('PRESET_FOLDER = "/OpenGolfCourse/', build)
        self.assertIn("course_water.lake_body(", build)


class ArgumentTests(unittest.TestCase):
    BASE = ["--engine", "/engine", "--platform", "Linux", "--version", "3", "--host", "/host"]

    def test_a_second_course_can_register_its_own_definition(self):
        with tempfile.TemporaryDirectory() as temp:
            recipes = Path(temp)
            recipe = {"publish_definition": "/NineHoles/Course/DA_Nine.DA_Nine", "name": "Nine Holes", "hole_count": 9}
            path = recipes / "NineHoles.json"
            path.write_text(json.dumps(recipe))
            self.assertEqual(package_course.registered_course("NineHoles", recipes), recipe)
            recipe["publish_definition"] = "/Other/Course/DA_Other.DA_Other"
            path.write_text(json.dumps(recipe))
            with self.assertRaisesRegex(ValueError, "publish_definition"):
                package_course.registered_course("NineHoles", recipes)

    def test_the_layout_defaults_to_the_committed_course_folder(self):
        args = parse_args(self.BASE)
        self.assertEqual(args.source, None)
        self.assertEqual(package_course.site_folder(args), Path(package_course.__file__).resolve().parents[2] /
                         "Assets/Data/CourseDesign/HunterRanch")

    def test_versions_with_dots_are_refused(self):
        with self.assertRaises(SystemExit):
            parse_args(["--engine", "/e", "--platform", "Linux", "--version", "1.3", "--host", "/h"])

    def test_base_release_names_are_checked(self):
        self.assertEqual(parse_args(self.BASE + ["--base-release", "Courses-0.2.4-rc.1"]).base_release, "Courses-0.2.4-rc.1")
        for bad in ("Courses/0.2.4", "", "../x"):
            with self.subTest(bad=bad), self.assertRaises(SystemExit):
                parse_args(self.BASE + ["--base-release", bad])


if __name__ == "__main__":
    unittest.main()
