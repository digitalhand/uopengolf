# SPDX-License-Identifier: MIT
"""Keep the committed copy of the layout a course map was built from.

Each downloadable course publishes the layout it was built from beside its pack, as the Open Database License
requires. The prepared site folder (Saved/CourseDesign/<Course>) is not in Git, so build_course.py copies the
published files into Assets/Data/CourseDesign/<Course>/, next to the author corrections, after every build. The
release workflows package them from there, so the published layout always matches the committed map.
"""
import os
from pathlib import Path
import re
import shutil
import tempfile

FILES = ("source_layout.json", "source.geojson")
SITE_ROOT = Path(__file__).resolve().parents[3] / "Assets" / "Data" / "CourseDesign"


def site_folder(course, root=SITE_ROOT):
    """The committed folder of one course, such as Assets/Data/CourseDesign/HunterRanch."""
    if not re.fullmatch(r"[A-Za-z0-9_-]+", course):
        raise ValueError(f"Course name {course!r} must use letters, digits, underscores or hyphens.")
    return root / course


def write_snapshot(source, site):
    """Copies FILES from the prepared folder into the course's committed folder and returns the names it changed.

    Every source file is checked before anything is written, each file is replaced in one rename, and files whose
    content is unchanged are left alone so their timestamps and Git status stay quiet.
    """
    missing = [name for name in FILES if not (source / name).is_file()]
    if missing:
        raise FileNotFoundError(f"The prepared layout in {source} is missing {', '.join(missing)}; prepare the site first")
    contents = {name: (source / name).read_bytes() for name in FILES}
    site.mkdir(parents=True, exist_ok=True)
    changed = []
    for name, data in contents.items():
        dest = site / name
        if dest.is_file() and dest.read_bytes() == data:
            continue
        handle, temp = tempfile.mkstemp(dir=site, prefix=f".{name}.", suffix=".tmp")
        try:
            with os.fdopen(handle, "wb") as stream:
                stream.write(data)
            shutil.copymode(source / name, temp)  # mkstemp creates 0600; keep the source's ordinary permissions.
            os.replace(temp, dest)
        except BaseException:
            Path(temp).unlink(missing_ok=True)
            raise
        changed.append(name)
    return changed
