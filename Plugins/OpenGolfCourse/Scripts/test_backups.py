# SPDX-License-Identifier: MIT
from datetime import datetime, timedelta
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import backups

START = datetime(2026, 12, 21, 9, 0, 0)


class BackupTest(unittest.TestCase):
    def setUp(self):
        self.temp = TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def made(self, label, minute, finish=True):
        folder = backups.new_folder(self.root, label, now=START + timedelta(minutes=minute))
        (folder / "L_Map.umap").write_bytes(b"map")
        if finish:
            backups.finish(folder, log=lambda _: None)
        return folder

    def test_the_newest_three_finished_backups_of_a_kind_stay(self):
        folders = [self.made("course-grass", minute) for minute in range(5)]
        self.assertEqual(sorted(p for p in self.root.iterdir()), folders[2:])

    def test_a_backup_made_by_hand_or_an_older_script_is_never_removed(self):
        by_hand = self.root / "20261030-014728-191852-course-grass"
        by_hand.mkdir()
        for minute in range(5):
            self.made("course-grass", minute)
        self.assertTrue(by_hand.is_dir())

    def test_each_kind_keeps_its_own_three(self):
        for minute in range(4):
            self.made("course-grass", minute)
            self.made("vegetation", minute)
        names = [p.name for p in self.root.iterdir()]
        self.assertEqual(sum(n.endswith("-course-grass") for n in names), 3)
        self.assertEqual(sum(n.endswith("-vegetation") for n in names), 3)

    def test_an_unfinished_backup_neither_counts_nor_goes(self):
        failed = self.made("course-grass", 0, finish=False)
        for minute in range(1, 5):
            self.made("course-grass", minute)
        self.assertTrue(failed.is_dir())
        self.assertEqual(sum(1 for p in self.root.iterdir() if p != failed), 3)

    def test_finish_reports_what_it_removed(self):
        first = self.made("course-grass", 0)
        for minute in range(1, 3):
            self.made("course-grass", minute)
        folder = backups.new_folder(self.root, "course-grass", now=START + timedelta(minutes=3))
        self.assertEqual(backups.finish(folder, log=lambda _: None), [first])


if __name__ == "__main__":
    unittest.main()
