# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from Assets.Scripts.check_course_install import (MISSING_DEFINITION, check_kept, installed_version,
                                                 write_bad_update)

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
        self.assertEqual(entry["definition"], MISSING_DEFINITION)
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


if __name__ == "__main__":
    unittest.main()
