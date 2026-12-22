# SPDX-License-Identifier: MIT
"""Backups the asset scripts take before they change something: one folder per run, <stamp>-<kind>, under a root in
Saved such as Saved/TerrainBackups.

A run calls new_folder, copies what it is about to change into it, then calls finish. finish marks the folder complete
and keeps the newest KEEP complete backups of its kind under that root. Only folders finish has marked are ever removed:
a backup taken by hand, by an older script or by a run that failed part-way stays until someone deletes it.

No unreal import, so the rules run under plain Python tests.
"""
from datetime import datetime
from pathlib import Path
import re
import shutil

KEEP = 3
MARKER = ".opengolf-backup"
NAME = re.compile(r"\d{8}-\d{6}-\d{6}-(?P<kind>.+)")


def new_folder(root, kind, now=None):
    """A new, empty backup folder for kind under root."""
    folder = Path(root) / f"{(now or datetime.now()).strftime('%Y%m%d-%H%M%S-%f')}-{kind}"
    folder.mkdir(parents=True)
    return folder


def finish(folder, keep=KEEP, log=print):
    """Marks folder complete, then removes all but the newest keep complete backups of its kind. Returns the removed."""
    folder = Path(folder)
    kind = NAME.fullmatch(folder.name)["kind"]
    (folder / MARKER).write_text("complete\n", encoding="utf-8")
    complete = sorted(p for p in folder.parent.iterdir()
                      if p.is_dir() and (p / MARKER).is_file() and (m := NAME.fullmatch(p.name)) and m["kind"] == kind)
    removed = complete[:-keep]
    for old in removed:
        shutil.rmtree(old)
        log(f"Removed old backup {old}; the newest {keep} stay")
    return removed
