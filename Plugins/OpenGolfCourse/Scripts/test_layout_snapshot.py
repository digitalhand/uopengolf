# SPDX-License-Identifier: MIT
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import layout_snapshot
from layout_snapshot import FILES, site_folder, write_snapshot


class LayoutSnapshotTests(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        root = Path(self.temp.name)
        self.source = root / "Saved" / "HunterRanch"
        self.source.mkdir(parents=True)
        self.site = root / "Assets" / "HunterRanch"
        (self.source / "source_layout.json").write_text('{"holes": []}\n')
        (self.source / "source.geojson").write_text('{"type": "FeatureCollection"}\n')
        (self.source / "recipe.json").write_text("{}")

    def tearDown(self):
        self.temp.cleanup()

    def test_copies_the_published_layout_files_only(self):
        self.assertEqual(write_snapshot(self.source, self.site), list(FILES))
        self.assertEqual(sorted(p.name for p in self.site.iterdir()), sorted(FILES))
        for name in FILES:
            self.assertEqual((self.site / name).read_bytes(), (self.source / name).read_bytes())

    @unittest.skipUnless(os.name == "posix", "Windows has no group or other permissions to keep")
    def test_snapshot_keeps_the_source_permissions(self):
        for name in FILES:
            (self.source / name).chmod(0o644)
        write_snapshot(self.source, self.site)
        for name in FILES:
            self.assertEqual((self.site / name).stat().st_mode & 0o777, 0o644)

    def test_unchanged_files_are_left_alone(self):
        write_snapshot(self.source, self.site)
        stamps = {name: (self.site / name).stat().st_mtime_ns for name in FILES}
        self.assertEqual(write_snapshot(self.source, self.site), [])
        self.assertEqual({name: (self.site / name).stat().st_mtime_ns for name in FILES}, stamps)

    def test_changed_layout_replaces_the_snapshot(self):
        write_snapshot(self.source, self.site)
        (self.source / "source_layout.json").write_text('{"holes": [1]}\n')
        self.assertEqual(write_snapshot(self.source, self.site), ["source_layout.json"])
        self.assertEqual((self.site / "source_layout.json").read_text(), '{"holes": [1]}\n')

    def test_missing_source_file_writes_nothing(self):
        (self.source / "source.geojson").unlink()
        with self.assertRaises(FileNotFoundError):
            write_snapshot(self.source, self.site)
        self.assertFalse(self.site.exists())

    def test_keeps_other_files_in_the_course_folder(self):
        self.site.mkdir(parents=True)
        (self.site / "corrections.json").write_text("{}")
        write_snapshot(self.source, self.site)
        self.assertEqual((self.site / "corrections.json").read_text(), "{}")
        self.assertEqual([p.name for p in self.site.iterdir() if p.name.endswith(".tmp")], [])

    def test_site_folder_is_the_committed_course_design_folder(self):
        repo = Path(__file__).resolve().parents[3]
        self.assertEqual(layout_snapshot.SITE_ROOT, repo / "Assets" / "Data" / "CourseDesign")
        self.assertEqual(site_folder("HunterRanch"), repo / "Assets" / "Data" / "CourseDesign" / "HunterRanch")
        self.assertTrue((layout_snapshot.SITE_ROOT / "HunterRanch.json").is_file())

    def test_site_folder_refuses_unsafe_names(self):
        for name in ("", "..", "Hunter/Ranch", "Hunter Ranch"):
            with self.subTest(name=name), self.assertRaises(ValueError):
                site_folder(name)


if __name__ == "__main__":
    unittest.main()
