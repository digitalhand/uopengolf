# SPDX-License-Identifier: MIT
"""Exercise the public catalog, offline play, failed updates and removal using the packaged game."""
import argparse
from contextlib import contextmanager
from functools import partial
import hashlib
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
from threading import Thread

sys.path.insert(0, str(Path(__file__).resolve().parent))
from project_version import DEFAULT_INI, read_project_version  # noqa: E402  (run as a script or imported as Assets.Scripts.check_course_install)

COURSE_ID = "HunterRanch"
# Updates that pass their checksums and still do not open: the game must keep the installed version.
BAD_UPDATES = ("badmount", "baddefinition")
MISSING_DEFINITION = f"/{COURSE_ID}/Missing/DA_Missing.DA_Missing"
OFFLINE_BASE = "http://127.0.0.1:9"


def run(game, profile, base_url, action, report, version=None):
    report.mkdir(parents=True, exist_ok=True)
    args = [str(game), "-nullrhi", "-nosound", "-unattended", "-nopause", "-nosplash", "-stdout",
            f"-UserDir={profile}", "-SaveToUserDir", f"-ini:Game:[CourseDownloads]:BaseUrl={base_url}",
            f"-CourseTestAction={action}", "-ExecCmds=Automation RunTests UOpenGolf.Course.PackagedDownload",
            "-TestExit=Automation Test Queue Empty", f"-ReportExportPath={report}", f"-abslog={report/'game.log'}"]
    if version:
        args.append(f"-CourseTestVersion={version}")
    with (report / "stdout.log").open("wb") as log:
        result = subprocess.run(args, stdout=log, stderr=subprocess.STDOUT, timeout=150)
    path = report / "index.json"
    # -TestExit makes Unreal exit with 1 on Linux even after a clean run (see ue.sh), so the report decides.
    if result.returncode > 1 or not path.exists():
        raise RuntimeError(f"Test {action} exited {result.returncode}. See {report}.")
    data = json.loads(path.read_text(encoding="utf-8-sig"))
    if data["succeeded"] + data.get("succeededWithWarnings", 0) != 1 or data["failed"]:
        raise RuntimeError(f"Course {action} failed. See {report}.")
    print(f"{action} passed", flush=True)


@contextmanager
def serve(folder):
    """Serves folder over local HTTP for as long as the block runs, and yields its base URL."""
    with ThreadingHTTPServer(("127.0.0.1", 0), partial(SimpleHTTPRequestHandler, directory=folder.resolve())) as http:
        server = Thread(target=http.serve_forever, daemon=True)
        server.start()
        try:
            yield f"http://127.0.0.1:{http.server_port}"
        finally:
            http.shutdown()
            server.join()


def course_entries(catalog_folder, game_version):
    """The catalog's entries for the tested course and game version, one per platform; the game ignores the rest."""
    data = json.loads((catalog_folder / "catalog.json").read_text(encoding="utf-8"))
    entries = [entry for entry in data["courses"] if entry["id"] == COURSE_ID and entry["game_version"] == game_version]
    if not entries:
        raise RuntimeError(f"{catalog_folder / 'catalog.json'} does not list {COURSE_ID} for game version {game_version}.")
    return entries


def installed_version(catalog_folder, game_version):
    """The version the game installs from catalog_folder: its entries for the course must all name the same one."""
    versions = {entry["version"] for entry in course_entries(catalog_folder, game_version)}
    if len(versions) != 1:
        raise RuntimeError(f"{COURSE_ID} is listed in more than one version ({sorted(versions)}); host one version.")
    return versions.pop()


def file_record(path):
    body = path.read_bytes()
    return {"name": path.name, "size": len(body), "sha256": hashlib.sha256(body).hexdigest()}


def write_bad_update(catalog_folder, game_version, host, kind):
    """Writes a catalog to host whose next version of the course passes its checksums but does not open.

    badmount: Course.pak is not a pak, so mounting fails. baddefinition: the installed pack's files under a new
    version, naming a course definition the pack does not contain. Returns the new version.
    """
    if kind not in BAD_UPDATES:
        raise ValueError(f"Unknown bad update {kind}.")
    courses = []
    for source in course_entries(catalog_folder, game_version):
        entry = {key: value for key, value in source.items() if key != "layout"}
        entry["version"] = f"{source['version']}-{kind}"
        folder = host / COURSE_ID / entry["version"] / entry["platform"]
        folder.mkdir(parents=True)
        if kind == "badmount":
            pak = folder / "Course.pak"
            pak.write_bytes(b"This is not a pak file.\n" * 64)
            entry["files"] = [file_record(pak)]
        else:
            original = catalog_folder / COURSE_ID / source["version"] / source["platform"]
            for record in source["files"]:
                shutil.copyfile(original / record["name"], folder / record["name"])
            entry["files"] = [dict(record) for record in source["files"]]
            entry["definition"] = MISSING_DEFINITION
        courses.append(entry)
    (host / "catalog.json").write_text(json.dumps({"courses": courses}, indent=2), encoding="utf-8")
    return courses[0]["version"]


def check_kept(profile, kept, rejected):
    """After a start that rejected an update: only the kept version's files remain, and the rejection is recorded."""
    folders = list(profile.rglob(f"InstalledCourses/{COURSE_ID}"))
    if len(folders) != 1:
        raise RuntimeError(f"Expected one installed {COURSE_ID} folder under {profile}, found {folders}.")
    folder = folders[0]
    # The hidden staging folder of a finished download is not a version.
    versions = sorted(path.name for path in folder.iterdir() if path.is_dir() and not path.name.startswith("."))
    problems = []
    if versions != [kept]:
        problems.append(f"version folders {versions}, expected [{kept!r}]")
    if (folder / "pending.json").exists():
        problems.append("pending.json is still there")
    marker = folder / "rejected"
    if not marker.is_file() or marker.read_text(encoding="utf-8").strip() != rejected:
        problems.append(f"rejected does not name {rejected}")
    if problems:
        raise RuntimeError(f"{folder}: " + "; ".join(problems) + ".")
    print(f"{rejected} rejected, {kept} kept", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("catalog_folder", type=Path)
    parser.add_argument("reports", type=Path)
    parser.add_argument("--game-version", help="the packaged game's ProjectVersion (default: Config/DefaultGame.ini's)")
    args = parser.parse_args()
    game_version = args.game_version or read_project_version(DEFAULT_INI.read_text(encoding="utf-8"))
    game = args.game.resolve()
    catalog_folder = args.catalog_folder.resolve()
    reports = args.reports.resolve()
    reports.mkdir(parents=True, exist_ok=True)
    installed = installed_version(catalog_folder, game_version)
    with TemporaryDirectory() as temp:
        profile = Path(temp)
        with serve(catalog_folder) as base:
            for action in ("absent", "install"):
                run(game, profile, base, action, reports / action)
        run(game, profile, OFFLINE_BASE, "play", reports / "offline-play", installed)
        for kind in BAD_UPDATES:
            with TemporaryDirectory() as host_temp:
                host = Path(host_temp)
                version = write_bad_update(catalog_folder, game_version, host, kind)
                with serve(host) as base:
                    run(game, profile, base, "update", reports / f"update-{kind}")
            run(game, profile, OFFLINE_BASE, "play", reports / f"offline-play-after-{kind}", installed)
            check_kept(profile, installed, version)
        for action in ("remove", "absent"):
            run(game, profile, OFFLINE_BASE, action, reports / ("offline-" + action))


if __name__ == "__main__":
    main()
