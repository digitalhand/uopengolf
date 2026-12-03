# SPDX-License-Identifier: MIT
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from urllib.error import URLError

from Assets.Scripts.course_catalog import (Response, catalog_url, entry_problems, fetch_catalog, is_dev_version,
                                           read_base_url, read_compatibility)

SHA = "ab" * 32


def entry(**changes):
    base = {"id": "HunterRanch", "name": "Hunter Ranch", "definition": "/HunterRanch/Course/DA_HunterRanch.DA_HunterRanch",
            "version": "3", "platform": "Linux", "game_version": "0.2.4",
            "files": [{"name": "Course.pak", "size": 3, "sha256": SHA}, {"name": "Course.utoc", "size": 3, "sha256": SHA},
                      {"name": "Course.ucas", "size": 30, "sha256": SHA}]}
    return {**base, **changes}


class EntryRuleTests(unittest.TestCase):
    """A Python copy of ParsePack in Source/UOpenGolf/Private/Course/CourseDownloads.cpp."""

    def test_a_complete_entry_passes(self):
        self.assertEqual(entry_problems(entry()), [])
        self.assertEqual(entry_problems(entry(platform="Windows")), [])

    def test_pak_alone_is_enough(self):
        self.assertEqual(entry_problems(entry(files=[{"name": "Course.pak", "size": 3, "sha256": SHA}])), [])

    def test_rejected_entries(self):
        cases = {
            "malformed compatibility": entry(course_compatibility=[]),
            "empty compatibility": entry(course_compatibility=""),
            "dotted version": entry(version="1.3"),
            "empty version": entry(version=""),
            "long id": entry(id="H" * 81, definition="/" + "H" * 81 + "/Course/DA.DA"),
            "unknown platform": entry(platform="Mac"),
            "definition outside the course": entry(definition="/Other/Course/DA_HunterRanch.DA_HunterRanch"),
            "definition without object": entry(definition="/HunterRanch/Course/DA_HunterRanch"),
            "missing name": {k: v for k, v in entry().items() if k != "name"},
            "missing game version": {k: v for k, v in entry().items() if k != "game_version"},
            "no pak": entry(files=[{"name": "Course.utoc", "size": 3, "sha256": SHA}, {"name": "Course.ucas", "size": 3, "sha256": SHA}]),
            "utoc without ucas": entry(files=[{"name": "Course.pak", "size": 3, "sha256": SHA}, {"name": "Course.utoc", "size": 3, "sha256": SHA}]),
            "other file": entry(files=[{"name": "Course.pak", "size": 3, "sha256": SHA}, {"name": "readme.txt", "size": 3, "sha256": SHA}]),
            "duplicate file": entry(files=[{"name": "Course.pak", "size": 3, "sha256": SHA}] * 2),
            "zero size": entry(files=[{"name": "Course.pak", "size": 0, "sha256": SHA}]),
            "short hash": entry(files=[{"name": "Course.pak", "size": 3, "sha256": "ab"}]),
        }
        for label, value in cases.items():
            with self.subTest(label):
                self.assertNotEqual(entry_problems(value), [])


class VersionTests(unittest.TestCase):
    def test_read_course_compatibility_settings(self):
        text = "[CourseDownloads]\nCompatibilityVersion=1\nLegacyGameVersions=0.2.3, 0.2.4"
        self.assertEqual(read_compatibility(text), ("1", ("0.2.3", "0.2.4")))
        with TemporaryDirectory() as temp:
            override = Path(temp) / "WindowsGame.ini"
            override.write_text("[CourseDownloads]\nLegacyGameVersions=0.2.5", encoding="utf-8")
            self.assertEqual(read_compatibility(text, override), ("1", ("0.2.5",)))

    def test_dev_versions_from_project_version_are_recognised(self):
        self.assertTrue(is_dev_version("0.2.3-dev.abc1234"))
        self.assertTrue(is_dev_version("0.2.3-rc.1.dev.abc1234"))
        self.assertFalse(is_dev_version("0.2.3"))
        self.assertFalse(is_dev_version("0.2.3-rc.1"))
        self.assertFalse(is_dev_version("0.2.3-devices.1"))


class BaseUrlTests(unittest.TestCase):
    def test_reads_the_quoted_course_downloads_address(self):
        text = '[/Script/X]\nBaseUrl=wrong\n\n[CourseDownloads]\nBaseUrl="https://d1.cloudfront.net/courses"\n'
        self.assertEqual(read_base_url(text), "https://d1.cloudfront.net/courses")

    def test_missing_or_plain_http_address_is_refused(self):
        for text in ("[CourseDownloads]\n", "[Other]\nBaseUrl=https://x\n", "[CourseDownloads]\nBaseUrl=http://x/courses\n",
                     "[CourseDownloads]\nBaseUrl=https://x/courses/\n"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                read_base_url(text)

    def test_catalog_url(self):
        self.assertEqual(catalog_url("https://d1.cloudfront.net/courses"), "https://d1.cloudfront.net/courses/catalog.json")


class FetchCatalogTests(unittest.TestCase):
    def fetch_returning(self, status, body=b""):
        calls = []

        def fetch(url, method="GET"):
            calls.append((url, method))
            return Response(status, {}, body)
        return fetch, calls

    def test_reads_the_catalog(self):
        fetch, calls = self.fetch_returning(200, json.dumps({"courses": [entry()]}).encode())
        self.assertEqual(fetch_catalog("https://h/courses", fetch)["courses"][0]["id"], "HunterRanch")
        self.assertEqual(calls, [("https://h/courses/catalog.json", "GET")])

    def test_no_catalog_yet_is_empty(self):
        for status in (403, 404):
            fetch, _ = self.fetch_returning(status)
            with self.subTest(status=status):
                self.assertEqual(fetch_catalog("https://h/courses", fetch), {"courses": []})

    def test_server_errors_and_bad_json_are_raised(self):
        for status, body in ((500, b""), (200, b"not json"), (200, b'{"other": []}')):
            fetch, _ = self.fetch_returning(status, body)
            with self.subTest(status=status, body=body), self.assertRaises(RuntimeError):
                fetch_catalog("https://h/courses", fetch)

    def test_network_errors_are_raised(self):
        def fetch(url, method="GET"):
            raise URLError("offline")
        with self.assertRaises(RuntimeError):
            fetch_catalog("https://h/courses", fetch)


if __name__ == "__main__":
    unittest.main()
