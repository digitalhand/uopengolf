# SPDX-License-Identifier: MIT
"""Exercise the public catalog, offline play, failed updates and removal using the packaged game.

The catalog is either a local folder package_course.py wrote, served here over HTTP, or the live https:// host. With
the live host the game keeps the BaseUrl packaged in its own config for absent and install, so the check covers what
players get through CloudFront; the failed-update steps need a local folder and are skipped.
"""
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
from course_catalog import compatible_entries, current_platform, fetch, fetch_catalog, platform_compatibility  # noqa: E402

from package_course import registered_course  # noqa: E402

DEFAULT_COURSE = "HunterRanch"
# Updates that pass their checksums and still do not open: the game must keep the installed version.
BAD_UPDATES = ("badmount", "baddefinition")
OFFLINE_BASE = "http://127.0.0.1:9"


def game_args(game, profile, base_url, action, report, version=None, project_version=None, *,
              course=DEFAULT_COURSE, definition=None, holes=None):
    """The packaged game's command line for one test action. base_url None keeps the packaged BaseUrl."""
    args = [str(game), "-nullrhi", "-nosound", "-unattended", "-nopause", "-nosplash", "-stdout",
            f"-UserDir={profile}", "-SaveToUserDir"]
    if base_url is not None:
        args.append(f"-ini:Game:[CourseDownloads]:BaseUrl={base_url}")
    args += [f"-CourseTestAction={action}", "-ExecCmds=Automation RunTests UOpenGolf.Course.PackagedDownload",
             "-TestExit=Automation Test Queue Empty", f"-ReportExportPath={report}", f"-abslog={report/'game.log'}"]
    args.append(f"-CourseTestId={course}")
    if definition:
        args.append(f"-CourseTestDefinition={definition}")
    if holes:
        args.append(f"-CourseTestHoles={holes}")
    if project_version:
        args.append(f"-ini:Game:[/Script/EngineSettings.GeneralProjectSettings]:ProjectVersion={project_version}")
    if action == "remove-incompatible":
        args.append("-ini:Game:[CourseDownloads]:CompatibilityVersion=incompatible-test")
    if version:
        args.append(f"-CourseTestVersion={version}")
    return args


def run(game, profile, base_url, action, report, version=None, project_version=None, *,
        course=DEFAULT_COURSE, definition=None, holes=None):
    report.mkdir(parents=True, exist_ok=True)
    args = game_args(game, profile, base_url, action, report, version, project_version,
                     course=course, definition=definition, holes=holes)
    path = report / "index.json"
    path.unlink(missing_ok=True)
    with (report / "stdout.log").open("wb") as log:
        result = subprocess.run(args, stdout=log, stderr=subprocess.STDOUT, timeout=150)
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


def course_entries(catalog_folder, game_version, compatibility=None, legacy=(), course=DEFAULT_COURSE):
    """The catalog's entries for the tested course and game version, one per platform; the game ignores the rest."""
    data = json.loads((catalog_folder / "catalog.json").read_text(encoding="utf-8"))
    entries = compatible_entries(data["courses"], course, game_version, compatibility, legacy)
    if not entries:
        raise RuntimeError(f"{catalog_folder / 'catalog.json'} does not list {course} for game version {game_version}.")
    return entries


def installed_version(catalog_folder, game_version, compatibility=None, legacy=(), platform=None, course=DEFAULT_COURSE):
    """The version the game installs from catalog_folder: its entries for the course must all name the same one."""
    versions = {entry["version"] for entry in course_entries(catalog_folder, game_version, compatibility, legacy, course)
                if platform is None or entry["platform"] == platform}
    if len(versions) != 1:
        raise RuntimeError(f"{course} is listed in more than one version ({sorted(versions)}); host one version.")
    return versions.pop()


def file_record(path):
    body = path.read_bytes()
    return {"name": path.name, "size": len(body), "sha256": hashlib.sha256(body).hexdigest()}


def write_bad_update(catalog_folder, game_version, host, kind, compatibility=None, legacy=(), platform=None,
                     course=DEFAULT_COURSE):
    """Writes a catalog to host whose next version of the course passes its checksums but does not open.

    badmount: Course.pak is not a pak, so mounting fails. baddefinition: the installed pack's files under a new
    version, naming a course definition the pack does not contain. Returns the new version.
    """
    if kind not in BAD_UPDATES:
        raise ValueError(f"Unknown bad update {kind}.")
    courses = []
    for source in course_entries(catalog_folder, game_version, compatibility, legacy, course):
        if platform and platform != source["platform"]:
            continue
        entry = {key: value for key, value in source.items() if key != "layout"}
        entry["version"] = f"{source['version']}-{kind}"
        folder = host / course / entry["version"] / entry["platform"]
        folder.mkdir(parents=True)
        if kind == "badmount":
            pak = folder / "Course.pak"
            pak.write_bytes(b"This is not a pak file.\n" * 64)
            entry["files"] = [file_record(pak)]
        else:
            original = catalog_folder / course / source["version"] / source["platform"]
            for record in source["files"]:
                shutil.copyfile(original / record["name"], folder / record["name"])
            entry["files"] = [dict(record) for record in source["files"]]
            entry["definition"] = f"/{course}/Missing/DA_Missing.DA_Missing"
        courses.append(entry)
    (host / "catalog.json").write_text(json.dumps({"courses": courses}, indent=2), encoding="utf-8")
    return courses[0]["version"]


def check_kept(profile, kept, rejected, course=DEFAULT_COURSE):
    """After a start that rejected an update: only the kept version's files remain, and the rejection is recorded."""
    folders = list(profile.rglob(f"InstalledCourses/{course}"))
    if len(folders) != 1:
        raise RuntimeError(f"Expected one installed {course} folder under {profile}, found {folders}.")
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


def live_version(base_url, game_version, platform, fetch=fetch, compatibility=None, legacy=(), course=DEFAULT_COURSE):
    """The version the live catalog offers this platform's build of game_version."""
    courses = compatible_entries(fetch_catalog(base_url, fetch)["courses"], course, game_version, compatibility, legacy)
    for entry in courses:
        if entry["platform"] == platform:
            return entry["version"]
    raise RuntimeError(f"{base_url}/catalog.json does not list {course} for {platform} game version {game_version}.")


def check_live(game, base_url, reports, game_version, platform, run=run, fetch=fetch, compatibility=None, legacy=(),
               course=DEFAULT_COURSE):
    """Absent and install through the packaged BaseUrl, then offline play, remove and absent. Returns the version."""
    installed = live_version(base_url, game_version, platform, fetch, compatibility, legacy, course)
    with TemporaryDirectory() as temp:
        profile = Path(temp)
        for action in ("absent", "install"):
            run(game, profile, None, action, reports / f"live-{action}")
        run(game, profile, OFFLINE_BASE, "play", reports / "live-offline-play", installed)
        run(game, profile, OFFLINE_BASE, "play", reports / "live-offline-upgrade", installed,
            project_version=game_version + "-upgrade-test")
        for action in ("remove", "absent"):
            run(game, profile, OFFLINE_BASE, action, reports / f"live-offline-{action}")
    return installed


def check_upgrade(game, previous_host, previous, catalog_folder, version, reports, launch):
    with TemporaryDirectory() as temp:
        profile = Path(temp)
        prior = {"definition": previous["definition"], "holes": None}
        launch(game, profile, previous_host, "install", reports / "install-previous", **prior)
        launch(game, profile, OFFLINE_BASE, "play", reports / "play-previous", previous["version"], **prior)
        with serve(catalog_folder) as base:
            launch(game, profile, base, "update", reports / "upgrade-previous", **prior)
        launch(game, profile, OFFLINE_BASE, "play", reports / "play-upgrade", version)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game", type=Path)
    parser.add_argument("catalog", help="a folder package_course.py wrote, or the live https:// course host")
    parser.add_argument("reports", type=Path)
    parser.add_argument("--game-version", help="the packaged game's ProjectVersion (default: Config/DefaultGame.ini's)")
    parser.add_argument("--course", default=DEFAULT_COURSE)
    parser.add_argument("--previous-host", help="Test upgrading an existing compatible download from this host")
    args = parser.parse_args()
    course = args.course
    recipe = registered_course(course)
    launch = partial(run, course=course, definition=recipe["publish_definition"], holes=recipe["hole_count"])
    settings = DEFAULT_INI.read_text(encoding="utf-8")
    game_version = args.game_version or read_project_version(settings)
    platform = current_platform()
    compatibility, legacy = platform_compatibility(settings, platform)
    game = args.game.resolve()
    reports = args.reports.resolve()
    reports.mkdir(parents=True, exist_ok=True)
    if args.catalog.startswith("https://"):
        installed = check_live(game, args.catalog.rstrip("/"), reports, game_version, platform,
                               run=launch, compatibility=compatibility, legacy=legacy, course=course)
        print(f"Live {course} {installed} installed, played offline and removed", flush=True)
        return
    catalog_folder = Path(args.catalog).resolve()
    installed = installed_version(catalog_folder, game_version, compatibility, legacy, platform, course)
    if args.previous_host:
        previous = compatible_entries(fetch_catalog(args.previous_host, fetch)["courses"], course, game_version,
                                      compatibility, legacy)
        old = next((entry for entry in previous if entry["platform"] == platform), None)
        if old and old["version"] != installed:
            check_upgrade(game, args.previous_host, old, catalog_folder, installed, reports, launch)
    with TemporaryDirectory() as temp:
        profile = Path(temp)
        with serve(catalog_folder) as base:
            for action in ("absent", "install"):
                launch(game, profile, base, action, reports / action)
        launch(game, profile, OFFLINE_BASE, "play", reports / "offline-play", installed)
        launch(game, profile, OFFLINE_BASE, "play", reports / "offline-upgrade", installed,
            project_version=game_version + "-upgrade-test")
        for kind in BAD_UPDATES:
            with TemporaryDirectory() as host_temp:
                host = Path(host_temp)
                version = write_bad_update(catalog_folder, game_version, host, kind, compatibility, legacy, platform, course)
                with serve(host) as base:
                    launch(game, profile, base, "update", reports / f"update-{kind}")
            launch(game, profile, OFFLINE_BASE, "play", reports / f"offline-play-after-{kind}", installed)
            check_kept(profile, installed, version, course)
        for action in ("remove", "absent"):
            launch(game, profile, OFFLINE_BASE, action, reports / ("offline-" + action))
        with serve(catalog_folder) as base:
            launch(game, profile, base, "install", reports / "install-before-bump")
        launch(game, profile, OFFLINE_BASE, "remove-incompatible", reports / "remove-incompatible")
        if any(profile.rglob(f"InstalledCourses/{course}")):
            raise RuntimeError("The incompatible pack still occupies disk space after uninstall.")


if __name__ == "__main__":
    main()
