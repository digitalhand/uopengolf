# SPDX-License-Identifier: MIT
"""Cook a content-only course pack against a base release, then add it to a static download catalog.

The release workflows pass --base-release with the release version that `ue.sh package --release-version` wrote
during the shipped game's own cook, so the pack is cooked against exactly what players install. Without it, the
script first cooks a Development base of its own.

A pack holds only its course plugin's content. The course cook keeps the engine's check on (no
-DLCIncludeEngineContent, so UAT passes -errorOnEngineContentUse): it fails when the course refers to anything the base
release did not cook, instead of shipping a pack that loads without it.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parent))
from course_catalog import platform_compatibility
from project_version import DEFAULT_INI, read_project_version


ATTRIBUTION = "Course layout © OpenStreetMap contributors, available under the Open Database License 1.0"
ROOT = Path(__file__).resolve().parents[2]
SITE_ROOT = ROOT / "Assets" / "Data" / "CourseDesign"
LAYOUT_FILES = ("source_layout.json", "source.geojson")
OPTIONAL_LAYOUT_FILES = ("corrections.json",)
LICENCE_FILE = "LICENSE.md"
NAME = re.compile(r"[A-Za-z0-9_-]+")
RELEASE_NAME = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]*", re.ASCII)
HASH_CHUNK = 1 << 20
BASE_CONTENT_HINT = ('If the log says "is being referenced by DLC", the course uses content the base game does not '
                     "ship. Add its folder to DirectoriesToAlwaysCook in Config/DefaultGame.ini (the game must be "
                     "released again), or keep that content inside the course plugin.")


def registered_course(course, recipes=SITE_ROOT):
    if not NAME.fullmatch(course):
        raise ValueError(f"Invalid course ID: {course}")
    path = recipes / f"{course}.json"
    if not path.is_file():
        raise ValueError(f"No course recipe for {course}")
    recipe = json.loads(path.read_text(encoding="utf-8"))
    definition = recipe.get("publish_definition", "")
    if not re.fullmatch(rf"/{re.escape(course)}/(?:[A-Za-z0-9_]+/)*([A-Za-z0-9_]+)\.\1", definition):
        raise ValueError(f"Set publish_definition in {path} to the course definition's object path")
    if not recipe.get("name") or not isinstance(recipe.get("hole_count"), int) or recipe["hole_count"] <= 0:
        raise ValueError(f"Set name and hole_count in {path}")
    return recipe


def layout_files(site):
    """The derived layout published with each pack, as the Open Database License requires.

    They come from the course's committed folder (Assets/Data/CourseDesign/<course>), where build_course.py keeps a
    copy of the layout the map was built from: the prepared layout, the map extract, the author corrections when the
    course has them, and the licence note.
    """
    files = [site / name for name in LAYOUT_FILES]
    files += [site / name for name in OPTIONAL_LAYOUT_FILES if (site / name).is_file()]
    files.append(site / LICENCE_FILE)
    for path in files:
        if not path.is_file():
            raise FileNotFoundError(f"Publishing needs {path}; build the course to write its layout snapshot")
    return files


def sha256_file(path):
    """SHA-256 of a file read in chunks (hashlib.file_digest needs Python 3.11)."""
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(HASH_CHUNK):
            digest.update(chunk)
    return digest.hexdigest()


def merge_entry(catalog, entry):
    """A new catalog with entry replacing any entry for the same course, platform and game version."""
    key = (entry["id"], entry["platform"], entry["game_version"])
    courses = [c for c in catalog.get("courses", []) if (c["id"], c["platform"], c["game_version"]) != key]
    return {**catalog, "courses": [*courses, entry]}


def publish(files, host, entry, layout=()):
    """Copies a pack and its layout into the static host and lists it in catalog.json.

    A published version is never overwritten. Every platform of one version shares its layout folder.
    """
    folder = host / entry["id"] / entry["version"] / entry["platform"]
    folder.parent.mkdir(parents=True, exist_ok=True)
    if folder.exists():
        raise ValueError("This version already exists. Publish a new course version.")
    layout_folder = folder.parent / "layout"
    if layout:
        entry = {**entry, "layout": f"{entry['id']}/{entry['version']}/layout/", "attribution": ATTRIBUTION}
    with TemporaryDirectory(dir=folder.parent) as stage:
        content = Path(stage) / "files"
        content.mkdir()
        files_list = []
        for path in files:
            name = "Course" + path.suffix
            dest = content / name
            shutil.copyfile(path, dest)
            files_list.append({"name": name, "size": dest.stat().st_size, "sha256": sha256_file(dest)})
        entry = {**entry, "files": files_list}
        staged_layout = Path(stage) / "layout"
        if layout and not layout_folder.exists():
            staged_layout.mkdir()
            for path in layout:
                shutil.copyfile(path, staged_layout / path.name)
        catalog = host / "catalog.json"
        data = json.loads(catalog.read_text()) if catalog.is_file() else {"courses": []}
        temp = Path(stage) / "catalog.json"
        temp.write_text(json.dumps(merge_entry(data, entry), indent=2))
        if staged_layout.exists():
            staged_layout.rename(layout_folder)
        content.rename(folder)
        temp.replace(catalog)


def shipped_maps(ini=DEFAULT_INI):
    """The maps the game's own cook names (Config/DefaultGame.ini), so a base cooked here has the same content."""
    return re.findall(r'^\+MapsToCook=\(FilePath="([^"]+)"\)', Path(ini).read_text(encoding="utf-8"), re.MULTILINE)


def cook_commands(engine, project, platform, course, work, staging, release, base_release=False, windows=None):
    """The BuildCookRun calls: a base cook that records `release` (unless base_release), then the course cook."""
    windows = os.name == "nt" if windows is None else windows
    uat = engine / "Engine/Build/BatchFiles" / ("RunUAT.bat" if windows else "RunUAT.sh")
    registry = work / "Releases"
    common = [str(uat), "BuildCookRun", f"-project={project}", "-nop4", "-utf8output", "-unattended",
              f"-platform={platform}", "-clientconfig=Development", "-cook", "-stage", "-pak", "-iostore"]
    # No -DLCIncludeEngineContent: it would turn off the engine's check for content outside the pack and the base.
    dlc = common + [f"-dlcname={course}", f"-basedonreleaseversion={release}", f"-basedonreleaseversionroot={registry}",
                    f"-stagingdirectory={staging}"]
    if base_release:
        return [dlc]
    base = common + ["-build", "-map=" + "+".join(shipped_maps()), f"-createreleaseversion={release}",
                     f"-createreleaseversionroot={registry}", f"-stagingdirectory={work / 'Base'}"]
    return [base, dlc]


def run_cook(command, dlc):
    """Runs one BuildCookRun call; a failed course cook names the usual cause and its fix."""
    try:
        subprocess.run(command, check=True)
    except subprocess.CalledProcessError as error:
        what = "The course cook" if dlc else "The base cook"
        hint = " " + BASE_CONTENT_HINT if dlc else ""
        raise RuntimeError(f"{what} failed with exit code {error.returncode}.{hint}") from error


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", required=True, type=Path)
    parser.add_argument("--platform", choices=["Linux", "Win64"], required=True)
    parser.add_argument("--course", default="HunterRanch")
    parser.add_argument("--definition", help="Override the course recipe definition for a local cook")
    parser.add_argument("--name", help="Override the course recipe display name for a local cook")
    parser.add_argument("--version", required=True)
    parser.add_argument("--host", required=True, type=Path)
    parser.add_argument("--source", type=Path, help="Committed layout folder (default Assets/Data/CourseDesign/<course>)")
    parser.add_argument("--base-release", help="Release version the shipped game's cook wrote; skips the base cook")
    args = parser.parse_args(argv)
    if not all(NAME.fullmatch(x) for x in (args.course, args.version)):
        parser.error("Use letters, digits, underscores or hyphens in the course ID and version.")
    if args.base_release is not None and not RELEASE_NAME.fullmatch(args.base_release):
        parser.error("The base release name must start with a letter or digit and use letters, digits, '.', '_' or '-'.")
    return args


def site_folder(args):
    return args.source or SITE_ROOT / args.course


def main(argv=None):
    args = parse_args(argv)
    if not args.definition or not args.name:
        recipe = registered_course(args.course)
        args.definition = args.definition or recipe["publish_definition"]
        args.name = args.name or recipe["name"]
    layout = layout_files(site_folder(args))
    settings = DEFAULT_INI.read_text(encoding="utf-8")
    version = read_project_version(settings)
    platform = "Windows" if args.platform == "Win64" else "Linux"
    compatibility, _ = platform_compatibility(settings, platform)
    release = args.base_release or "Courses-" + version
    work = ROOT / "Saved/CoursePackaging"
    if args.base_release and not (work / "Releases" / release).is_dir():
        raise FileNotFoundError(f"Base release {work / 'Releases' / release} not found; package the game with "
                                f"--release-version {release} first")
    work.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=work) as temp:
        commands = cook_commands(args.engine, ROOT / "UOpenGolf.uproject", args.platform, args.course, work,
                                 Path(temp), release, base_release=bool(args.base_release))
        for command in commands:
            run_cook(command, dlc=command is commands[-1])
        paks = list(Path(temp).rglob("*.pak"))
        if len(paks) != 1:
            raise ValueError(f"Expected one standalone course container, found {paks}")
        base = paks[0]
        publish([base, base.with_suffix(".utoc"), base.with_suffix(".ucas")], args.host.resolve(),
                {"id": args.course, "name": args.name, "definition": args.definition, "version": args.version,
                 "platform": platform, "game_version": version,
                 "course_compatibility": compatibility, "files": []},
                layout)


if __name__ == "__main__":
    main()
