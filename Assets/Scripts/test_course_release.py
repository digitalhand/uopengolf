# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock
from urllib.error import HTTPError
from zipfile import ZipFile

from Assets.Scripts import course_release


def http_error(code):
    return HTTPError("https://github.com/example", code, "error", {}, None)


class DownloadTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.folder = Path(self.temp.name)
        patcher = mock.patch.dict("os.environ", {"GITHUB_REPOSITORY": "owner/repo"})
        patcher.start()
        self.addCleanup(patcher.stop)
        self.addCleanup(self.temp.cleanup)

    def fake_fetch(self, bodies):
        def fetch(url, destination):
            body = bodies[url.rsplit("/", 1)[-1]]
            if isinstance(body, Exception):
                raise body
            destination.write_bytes(body)
        return fetch

    def test_a_missing_release_asset_is_reported_plainly(self):
        fetch = self.fake_fetch({"Records.zip.sha256": http_error(404)})
        with mock.patch.object(course_release, "fetch_asset", side_effect=fetch):
            with self.assertRaisesRegex(ValueError, "missing Records.zip or its checksum"):
                course_release.download(self.folder, "v1.0.0", "Records.zip")

    def test_other_http_failures_are_not_hidden(self):
        fetch = self.fake_fetch({"Records.zip.sha256": http_error(500)})
        with mock.patch.object(course_release, "fetch_asset", side_effect=fetch):
            with self.assertRaises(HTTPError):
                course_release.download(self.folder, "v1.0.0", "Records.zip")

    def test_a_checksum_mismatch_is_refused(self):
        fetch = self.fake_fetch({"Records.zip": b"records", "Records.zip.sha256": b"0" * 64 + b"  Records.zip\n"})
        with mock.patch.object(course_release, "fetch_asset", side_effect=fetch):
            with self.assertRaisesRegex(ValueError, "Checksum mismatch"):
                course_release.download(self.folder, "v1.0.0", "Records.zip")

    def test_a_matching_checksum_returns_the_file(self):
        digest = hashlib.sha256(b"records").hexdigest()
        fetch = self.fake_fetch({"Records.zip": b"records", "Records.zip.sha256": f"{digest}  Records.zip\n".encode()})
        with mock.patch.object(course_release, "fetch_asset", side_effect=fetch):
            path = course_release.download(self.folder, "v1.0.0", "Records.zip")
        self.assertEqual(path.read_bytes(), b"records")


class CheckoutTests(unittest.TestCase):
    def test_a_release_with_another_course_host_is_refused_before_any_restore(self):
        commands = []
        with mock.patch.object(course_release, "registered_course"), \
                mock.patch.object(course_release, "read_base_url",
                                  side_effect=["https://one.example/courses", "https://two.example/courses"]), \
                mock.patch.object(course_release.subprocess, "check_output", return_value="abc123\n"), \
                mock.patch.object(course_release, "run", side_effect=lambda *args: commands.append(args)):
            with self.assertRaisesRegex(ValueError, "different course download address"):
                course_release.prepare_checkout("v1.0.0", "HunterRanch")
        self.assertEqual(commands, [("git", "checkout", "--detach", "refs/tags/v1.0.0")])

    def test_the_same_host_restores_the_course_from_the_source_commit(self):
        commands = []
        with mock.patch.object(course_release, "registered_course"), \
                mock.patch.object(course_release, "read_base_url", return_value="https://one.example/courses"), \
                mock.patch.object(course_release.subprocess, "check_output", return_value="abc123\n"), \
                mock.patch.object(course_release, "run", side_effect=lambda *args: commands.append(args)):
            course_release.prepare_checkout("v1.0.0", "HunterRanch")
        self.assertEqual(commands[1][:3], ("git", "lfs", "fetch"))
        self.assertEqual(commands[2][:5], ("git", "restore", "--source", "abc123", "--"))
        self.assertIn("Plugins/HunterRanch", commands[2])


class CookTests(unittest.TestCase):
    def test_records_from_another_build_are_refused_before_anything_is_extracted(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            records = folder / "CourseBuild-1.0.0-Linux.zip"
            with ZipFile(records, "w") as archive:
                archive.writestr("build.json", json.dumps({"commit": "other"}))
                archive.writestr("Saved/marker.txt", "should not be extracted")
            with mock.patch.object(course_release, "download", side_effect=[records, folder / "game.tar.gz"]), \
                    mock.patch.object(course_release, "metadata", return_value={"commit": "shipped"}), \
                    mock.patch.object(ZipFile, "extractall") as extract, \
                    mock.patch.object(course_release, "run") as run:
                with self.assertRaisesRegex(ValueError, "do not match"):
                    course_release.cook("1.0.0", "HunterRanch", "5", "Linux", folder, folder)
            extract.assert_not_called()
            run.assert_not_called()


class ArgumentTests(unittest.TestCase):
    def test_cook_needs_a_numeric_revision(self):
        argv = ["course_release.py", "cook", "--tag", "v1.0.0", "--platform", "Linux", "--engine", "/engine",
                "--course", "HunterRanch", "--revision", "next"]
        with mock.patch("sys.argv", argv), mock.patch("sys.stderr"), \
                mock.patch.object(course_release, "prepare_checkout") as prepare:
            with self.assertRaises(SystemExit):
                course_release.main()
        prepare.assert_not_called()


if __name__ == "__main__":
    unittest.main()
