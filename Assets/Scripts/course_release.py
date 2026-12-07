# SPDX-License-Identifier: MIT
"""Save the shipped cook records, or use them to build a course for an existing release."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
from urllib.error import HTTPError
from urllib.request import Request, urlopen
from zipfile import ZipFile, ZIP_DEFLATED

sys.path.insert(0, str(Path(__file__).resolve().parent))
from course_catalog import PLATFORMS, USER_AGENT, read_base_url, platform_compatibility
from package_course import registered_course, sha256_file
from project_version import DEFAULT_INI, stamp_version, version_for_ref

ROOT = DEFAULT_INI.parents[1]


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def metadata(version, platform, engine):
    settings = DEFAULT_INI.read_text(encoding="utf-8")
    commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    return {"tag": f"v{version}", "commit": commit, "platform": platform,
            "engine": json.loads((engine / "Engine/Build/Build.version").read_text(encoding="utf-8")),
            "compatibility": platform_compatibility(settings, platform)[0]}


def records_name(version, platform):
    return f"CourseBuild-{version}-{platform}.zip"


def save(version, platform, engine):
    records = ROOT / "Saved/CoursePackaging/Releases" / f"Courses-{version}"
    if not any(records.rglob("AssetRegistry.bin")):
        raise ValueError(f"Missing shipped asset registry in {records}")
    destination = ROOT / "Packaged/dist" / records_name(version, platform)
    destination.parent.mkdir(parents=True, exist_ok=True)
    platform_dir = "Linux" if platform == "Linux" else "Win64"
    receipt = ROOT / "Binaries" / platform_dir / "UOpenGolf.target"
    with ZipFile(destination, "w", ZIP_DEFLATED) as archive:
        archive.writestr("build.json", json.dumps(metadata(version, platform, engine)))
        for path in sorted(records.rglob("*")):
            if path.is_file():
                archive.write(path, path.relative_to(ROOT))
        archive.write(receipt, receipt.relative_to(ROOT))
    Path(str(destination) + ".sha256").write_text(f"{sha256_file(destination)}  {destination.name}\n", encoding="utf-8")


def fetch_asset(url, destination):
    request = Request(url, headers={"User-Agent": USER_AGENT})
    with urlopen(request, timeout=120) as response, destination.open("wb") as stream:
        shutil.copyfileobj(response, stream)


def download(directory, tag, name):
    repo = os.environ["GITHUB_REPOSITORY"]
    base = f"https://github.com/{repo}/releases/download/{tag}/{name}"
    path = directory / name
    checksum = directory / (name + ".sha256")
    try:
        fetch_asset(base + ".sha256", checksum)
        fetch_asset(base, path)
    except HTTPError as error:
        if error.code == 404:
            raise ValueError(f"Published release {tag} is missing {name} or its checksum") from error
        raise
    if checksum.read_text(encoding="utf-8").strip().split() != [sha256_file(path), name]:
        raise ValueError(f"Checksum mismatch for {name}")
    return path


def prepare_checkout(tag, course):
    registered_course(course)
    recipe = ROOT / f"Assets/Data/CourseDesign/{course}.json"
    host = read_base_url(DEFAULT_INI.read_text(encoding="utf-8"))
    source = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    run("git", "checkout", "--detach", f"refs/tags/{tag}")
    if read_base_url(DEFAULT_INI.read_text(encoding="utf-8")) != host:
        raise ValueError(f"The game at {tag} uses a different course download address")
    run("git", "lfs", "fetch", "--include", f"Plugins/{course}/**", "origin", source)
    run("git", "restore", "--source", source, "--", "Assets/Scripts", f"Plugins/{course}",
        recipe.relative_to(ROOT), f"Assets/Data/CourseDesign/{course}")


def cook(version, course, revision, platform, engine, temp):
    tag = f"v{version}"
    record = download(temp, tag, records_name(version, platform))
    name = f"UOpenGolf-{version}-{platform}-x64"
    linux = platform == "Linux"
    game = download(temp, tag, name + (".tar.gz" if linux else ".zip"))
    with ZipFile(record) as archive:
        if json.loads(archive.read("build.json")) != metadata(version, platform, engine):
            raise ValueError("Release records do not match the selected tag, engine build, platform or course compatibility")
        archive.extractall(ROOT, [path for path in archive.namelist() if path != "build.json"])
    tar = "tar" if linux else Path(os.environ["SystemRoot"]) / "System32/tar.exe"
    run(tar, "-xf", game, "-C", temp)
    settings = DEFAULT_INI.read_text(encoding="utf-8")
    DEFAULT_INI.write_text(stamp_version(settings, version), encoding="utf-8")
    if linux:
        run("bash", "Assets/Scripts/ue.sh", "build", "--engine-root", engine)
    else:
        run(sys.executable, "Assets/Scripts/install_windows_dlss.py", os.environ["UOPENGOLF_DLSS_UNREAL_PLUGIN"])
        run("powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "Assets/Scripts/ue.ps1",
            "Build", "-EngineRoot", engine)
    host = ROOT / "Saved/CourseHosting"
    run(sys.executable, "-B", "Assets/Scripts/package_course.py", "--engine", engine, "--platform",
        "Linux" if linux else "Win64", "--course", course, "--base-release", f"Courses-{version}",
        "--version", revision, "--host", host)
    run(sys.executable, "-B", "Assets/Scripts/check_course_install.py",
        temp / name / ("UOpenGolf.sh" if linux else "UOpenGolf.exe"), host, "Saved/Automation/CourseInstall",
        "--course", course, "--game-version", version, "--previous-host", read_base_url(settings))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("record", "cook"))
    parser.add_argument("--tag", required=True)
    parser.add_argument("--platform", choices=PLATFORMS, required=True)
    parser.add_argument("--engine", type=Path, required=True)
    parser.add_argument("--course")
    parser.add_argument("--revision")
    args = parser.parse_args()
    version, _, _ = version_for_ref("tag", args.tag, "", "")
    if args.action == "record":
        save(version, args.platform, args.engine)
        return
    if not args.course or not args.revision or not args.revision.isdigit():
        parser.error("cook requires a registered course and numeric revision")
    prepare_checkout(args.tag, args.course)
    with TemporaryDirectory() as directory:
        cook(version, args.course, args.revision, args.platform, args.engine.resolve(), Path(directory))


if __name__ == "__main__":
    main()
