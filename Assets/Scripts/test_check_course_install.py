# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

from Assets.Scripts.check_course_install import (OFFLINE_BASE, check_kept, check_live, check_upgrade, game_args,
                                                 installed_version, live_version, write_bad_update)
from Assets.Scripts.course_catalog import Response

DEFINITION = "/HunterRanch/Course/DA_HunterRanch.DA_HunterRanch"


GAME = "0.2.1"


def published(host, version="1.3", platforms=("Linux",), game_version=GAME):
    """A host folder listing the course in version for each platform, as package_course.py writes it."""
    catalog = host / "catalog.json"
    courses = json.loads(catalog.read_text(encoding="utf-8"))["courses"] if catalog.is_file() else []
    for platform in platforms:
        folder = host / "HunterRanch" / version / platform
        folder.mkdir(parents=True)
        files = []
        for name, body in (("Course.pak", b"pak"), ("Course.utoc", b"toc"), ("Course.ucas", b"cas" * 10)):
            (folder / name).write_bytes(body)
            files.append({"name": name, "size": len(body), "sha256": hashlib.sha256(body).hexdigest()})
        courses.append({"id": "HunterRanch", "name": "Hunter Ranch", "definition": DEFINITION, "version": version,
                        "platform": platform, "game_version": game_version, "layout": f"HunterRanch/{version}/layout/",
                        "files": files})
    catalog.write_text(json.dumps({"courses": courses}), encoding="utf-8")


def installed_folder(profile, versions, rejected=None, pending=False):
    folder = profile / "Saved" / "InstalledCourses" / "HunterRanch"
    for version in versions:
        (folder / version).mkdir(parents=True)
    (folder / ".staging").mkdir(parents=True, exist_ok=True)
    if rejected:
        (folder / "rejected").write_text(rejected, encoding="utf-8")
    if pending:
        (folder / "pending.json").write_text("{}", encoding="utf-8")
    return folder


class BadUpdateTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.catalog = self.root / "catalog"
        self.host = self.root / "host"
        self.host.mkdir()

    def tearDown(self):
        self.temp.cleanup()

    def bad_entries(self, kind, platforms=("Linux",)):
        published(self.catalog, platforms=platforms)
        version = write_bad_update(self.catalog, GAME, self.host, kind)
        return version, json.loads((self.host / "catalog.json").read_text(encoding="utf-8"))["courses"]

    def test_bad_mount_lists_a_checksummed_file_that_is_not_a_pak(self):
        version, courses = self.bad_entries("badmount")
        self.assertEqual(version, "1.3-badmount")
        [entry] = courses
        [record] = entry["files"]
        pak = self.host / "HunterRanch" / version / "Linux" / "Course.pak"
        self.assertEqual(record["name"], "Course.pak")
        self.assertEqual(record["size"], pak.stat().st_size)
        self.assertEqual(record["sha256"], hashlib.sha256(pak.read_bytes()).hexdigest())
        self.assertEqual(entry["definition"], DEFINITION)
        self.assertNotIn("layout", entry)

    def test_bad_definition_serves_the_installed_files_under_a_missing_definition(self):
        version, courses = self.bad_entries("baddefinition")
        [entry] = courses
        self.assertEqual(version, "1.3-baddefinition")
        self.assertEqual(entry["definition"], "/HunterRanch/Missing/DA_Missing.DA_Missing")
        self.assertTrue(entry["definition"].startswith("/HunterRanch/"))
        source = self.catalog / "HunterRanch" / "1.3" / "Linux"
        for record in entry["files"]:
            copied = self.host / "HunterRanch" / version / "Linux" / record["name"]
            self.assertEqual(copied.read_bytes(), (source / record["name"]).read_bytes())
            self.assertEqual(record["sha256"], hashlib.sha256(copied.read_bytes()).hexdigest())

    def test_every_platform_gets_the_bad_version(self):
        _, courses = self.bad_entries("badmount", platforms=("Linux", "Windows"))
        self.assertEqual(sorted(entry["platform"] for entry in courses), ["Linux", "Windows"])
        self.assertEqual({entry["version"] for entry in courses}, {"1.3-badmount"})

    def test_unknown_kind_is_refused(self):
        published(self.catalog)
        with self.assertRaises(ValueError):
            write_bad_update(self.catalog, GAME, self.host, "slow")

    def test_installed_version_must_be_unambiguous(self):
        published(self.catalog)
        self.assertEqual(installed_version(self.catalog, GAME), "1.3")
        data = json.loads((self.catalog / "catalog.json").read_text(encoding="utf-8"))
        data["courses"].append(dict(data["courses"][0], version="1.4", platform="Windows"))
        (self.catalog / "catalog.json").write_text(json.dumps(data), encoding="utf-8")
        with self.assertRaises(RuntimeError):
            installed_version(self.catalog, GAME)

    def test_packs_for_other_game_versions_are_ignored(self):
        published(self.catalog, version="4", game_version="0.2.0")
        published(self.catalog, version="5")
        self.assertEqual(installed_version(self.catalog, GAME), "5")
        version = write_bad_update(self.catalog, GAME, self.host, "badmount")
        courses = json.loads((self.host / "catalog.json").read_text(encoding="utf-8"))["courses"]
        self.assertEqual(version, "5-badmount")
        self.assertEqual([entry["game_version"] for entry in courses], [GAME])

    def test_second_course_is_checked_independently(self):
        published(self.catalog)
        path = self.catalog / "catalog.json"
        catalog = json.loads(path.read_text())
        catalog["courses"].append(dict(catalog["courses"][0], id="NineHoles", version="4"))
        path.write_text(json.dumps(catalog))
        self.assertEqual(installed_version(self.catalog, GAME, course="NineHoles"), "4")
        version = write_bad_update(self.catalog, GAME, self.host, "badmount", course="NineHoles")
        self.assertTrue((self.host / "NineHoles" / version / "Linux/Course.pak").is_file())

    def test_missing_course_is_reported(self):
        self.catalog.mkdir()
        (self.catalog / "catalog.json").write_text(json.dumps({"courses": []}), encoding="utf-8")
        with self.assertRaises(RuntimeError):
            installed_version(self.catalog, GAME)


class CheckKeptTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.profile = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_kept_version_and_recorded_rejection_pass(self):
        installed_folder(self.profile, ["1.3"], rejected="1.3-badmount\n")
        check_kept(self.profile, "1.3", "1.3-badmount")

    def test_leftover_bad_version_fails(self):
        installed_folder(self.profile, ["1.3", "1.3-badmount"], rejected="1.3-badmount")
        with self.assertRaisesRegex(RuntimeError, "version folders"):
            check_kept(self.profile, "1.3", "1.3-badmount")

    def test_pending_receipt_left_behind_fails(self):
        installed_folder(self.profile, ["1.3"], rejected="1.3-badmount", pending=True)
        with self.assertRaisesRegex(RuntimeError, "pending.json"):
            check_kept(self.profile, "1.3", "1.3-badmount")

    def test_missing_rejection_fails(self):
        installed_folder(self.profile, ["1.3"])
        with self.assertRaisesRegex(RuntimeError, "rejected"):
            check_kept(self.profile, "1.3", "1.3-badmount")


class LiveTests(unittest.TestCase):
    BASE = "https://d1.cloudfront.net/courses"

    def fetch(self, *entries):
        body = json.dumps({"courses": list(entries)}).encode()
        return lambda url, method="GET": Response(200, {}, body)

    @staticmethod
    def entry(version, platform="Linux", game_version=GAME):
        return {"id": "HunterRanch", "version": version, "platform": platform, "game_version": game_version}

    def test_live_version_is_this_platforms_entry_for_the_game_version(self):
        fetch = self.fetch(self.entry("2", "Windows"), self.entry("1", game_version="0.2.0"), self.entry("3"))
        self.assertEqual(live_version(self.BASE, GAME, "Linux", fetch), "3")

    def test_a_course_missing_from_the_live_catalog_is_reported(self):
        with self.assertRaisesRegex(RuntimeError, "does not list"):
            live_version(self.BASE, GAME, "Linux", self.fetch(self.entry("2", "Windows")))

    def test_the_live_run_uses_the_packaged_address_then_plays_offline(self):
        calls = []

        def run(game, profile, base_url, action, report, version=None, project_version=None):
            calls.append((action, base_url, version, project_version))
        with tempfile.TemporaryDirectory() as temp:
            installed = check_live(Path("/game"), self.BASE, Path(temp), GAME, "Linux", run=run,
                                   fetch=self.fetch(self.entry("3")))
        self.assertEqual(installed, "3")
        self.assertEqual(calls, [("absent", None, None, None), ("install", None, None, None),
                                 ("play", OFFLINE_BASE, "3", None), ("play", OFFLINE_BASE, "3", GAME + "-upgrade-test"),
                                 ("remove", OFFLINE_BASE, None, None), ("absent", OFFLINE_BASE, None, None)])

    def test_upgrade_uses_one_profile_and_checks_both_revisions_offline(self):
        launch = Mock()
        old = {"version": "6", "definition": DEFINITION}
        with tempfile.TemporaryDirectory() as temp:
            host = Path(temp)
            with patch("Assets.Scripts.check_course_install.serve") as server:
                server.return_value.__enter__.return_value = "http://127.0.0.1:1234"
                check_upgrade(Path("/release/game"), self.BASE, old, host, "7", host / "reports", launch)
        calls = launch.call_args_list
        self.assertEqual(len({call.args[:2] for call in calls}), 1)
        self.assertEqual([(call.args[2:4], call.args[5:]) for call in calls],
                         [((self.BASE, "install"), ()), ((OFFLINE_BASE, "play"), ("6",)),
                          (("http://127.0.0.1:1234", "update"), ()), ((OFFLINE_BASE, "play"), ("7",))])
        self.assertEqual(calls[0].kwargs, {"definition": DEFINITION, "holes": None})
        self.assertEqual(calls[-1].kwargs, {})

    def test_game_arguments_keep_the_packaged_address_when_none_is_given(self):
        args = game_args(Path("/game"), Path("/profile"), None, "install", Path("/report"))
        self.assertFalse(any(arg.startswith("-ini:Game:[CourseDownloads]") for arg in args))
        args = game_args(Path("/game"), Path("/profile"), "http://127.0.0.1:9", "play", Path("/report"), "3")
        self.assertIn("-ini:Game:[CourseDownloads]:BaseUrl=http://127.0.0.1:9", args)
        self.assertIn("-CourseTestVersion=3", args)


if __name__ == "__main__":
    unittest.main()
