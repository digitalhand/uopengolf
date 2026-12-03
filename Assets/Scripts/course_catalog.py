# SPDX-License-Identifier: MIT
"""The course download catalog as the game reads it: entry rules, the host address and an HTTPS fetch.

entry_problems mirrors ParsePack in Source/UOpenGolf/Private/Course/CourseDownloads.cpp, so a catalog the game would
skip never goes live. Keep the two in step.
"""
from dataclasses import dataclass
from configparser import ConfigParser
import json
import os
from pathlib import Path
import re
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

TOKEN = re.compile(r"[A-Za-z0-9_-]{1,80}")
OBJECT_PATH = re.compile(r"/[A-Za-z0-9_]+(?:/[A-Za-z0-9_]+)+\.[A-Za-z0-9_]+")
PLATFORMS = ("Linux", "Windows")
PACK_FILES = ("Course.pak", "Course.utoc", "Course.ucas")
SHA256 = re.compile(r"[0-9a-f]{64}")
# project_version.py stamps branch builds <version>-dev.<sha>, or <prerelease>.dev.<sha>; only releases publish.
DEV_VERSION = re.compile(r"[-.]dev\.[0-9a-f]{7,40}$")
SECTION = "[CourseDownloads]"
DEFAULT_INI = Path(__file__).resolve().parents[2] / "Config" / "DefaultGame.ini"
USER_AGENT = "uopengolf-course-tools"
TIMEOUT_S = 30


@dataclass(frozen=True)
class Response:
    status: int
    headers: dict
    body: bytes


def entry_problems(entry):
    """Why the game would skip this catalog entry; empty when it would list it."""
    problems = []
    for key in ("id", "version", "name", "game_version", "definition", "platform"):
        if not isinstance(entry.get(key), str):
            problems.append(f"{key} is missing")
    if problems:
        return problems
    if "course_compatibility" in entry and (not isinstance(entry["course_compatibility"], str) or
                                            not TOKEN.fullmatch(entry["course_compatibility"])):
        problems.append("invalid course_compatibility")
    if not TOKEN.fullmatch(entry["id"]):
        problems.append(f"id {entry['id']!r} must be 1-80 letters, digits, '_' or '-'")
    if not TOKEN.fullmatch(entry["version"]):
        problems.append(f"version {entry['version']!r} must be 1-80 letters, digits, '_' or '-'")
    if entry["platform"] not in PLATFORMS:
        problems.append(f"platform {entry['platform']!r} is not one of {', '.join(PLATFORMS)}")
    definition = entry["definition"]
    if not definition.startswith(f"/{entry['id']}/") or not OBJECT_PATH.fullmatch(definition):
        problems.append(f"definition {definition!r} must be an object path under /{entry['id']}/")
    files = entry.get("files")
    if not isinstance(files, list):
        return problems + ["files is missing"]
    seen = set()
    for record in files:
        name = record.get("name") if isinstance(record, dict) else None
        if name not in PACK_FILES or name in seen:
            problems.append(f"file {name!r} is not an expected, unique pack file")
            continue
        seen.add(name)
        size = record.get("size")
        if not isinstance(size, int) or isinstance(size, bool) or size <= 0:
            problems.append(f"{name} size must be a positive whole number")
        if not isinstance(record.get("sha256"), str) or not SHA256.fullmatch(record["sha256"]):
            problems.append(f"{name} sha256 must be 64 lowercase hex digits")
    if "Course.pak" not in seen:
        problems.append("Course.pak is missing")
    if ("Course.utoc" in seen) != ("Course.ucas" in seen):
        problems.append("Course.utoc and Course.ucas must be listed together")
    return problems


def read_compatibility(text, platform_ini=None):
    config = ConfigParser(strict=False, interpolation=None)
    config.read_string(text)
    if platform_ini:
        config.read(platform_ini, encoding="utf-8")
    settings = config["CourseDownloads"]
    version = settings["CompatibilityVersion"].strip()
    if not TOKEN.fullmatch(version):
        raise ValueError("Invalid course CompatibilityVersion")
    legacy = tuple(v.strip() for v in settings.get("LegacyGameVersions", "").split(",") if v.strip())
    return version, legacy


def platform_compatibility(settings, platform):
    platform_ini = DEFAULT_INI.parent / platform / f"{platform}Game.ini"
    return read_compatibility(settings, platform_ini)


def compatible_entries(entries, course, game_version, compatibility=None, legacy=()):
    """The preferred available revision for each platform, as selected by the game."""
    chosen = {}
    for entry in entries:
        if entry.get("id") != course:
            continue
        tagged = "course_compatibility" in entry
        if tagged:
            if entry["course_compatibility"] != compatibility:
                continue
        elif entry.get("game_version") not in (game_version, *legacy):
            continue
        revision = entry["version"]
        rank = (tagged, int(revision) if revision.isascii() and revision.isdigit() else -1)
        platform = entry["platform"]
        if platform not in chosen or rank > chosen[platform][0]:
            chosen[platform] = rank, entry
    return [entry for _, entry in chosen.values()]


def is_dev_version(version):
    return bool(DEV_VERSION.search(version))


def current_platform():
    return "Windows" if os.name == "nt" else "Linux"


def read_base_url(ini_text):
    """The [CourseDownloads] BaseUrl from DefaultGame.ini text: HTTPS, without a trailing slash."""
    section = None
    for raw in ini_text.splitlines():
        line = raw.strip()
        if line.startswith("[") and line.endswith("]"):
            section = line
        elif section == SECTION and line.startswith("BaseUrl="):
            value = line[len("BaseUrl="):].strip().strip('"')
            if not value.startswith("https://") or value.endswith("/"):
                raise ValueError(f"[CourseDownloads] BaseUrl {value!r} must be an https:// address without a trailing /")
            return value
    raise ValueError("Config/DefaultGame.ini has no [CourseDownloads] BaseUrl")


def catalog_url(base_url):
    return f"{base_url}/catalog.json"


def fetch(url, method="GET"):
    """One HTTPS request; HTTP errors come back as their status rather than raising."""
    request = Request(url, method=method, headers={"User-Agent": USER_AGENT})
    try:
        with urlopen(request, timeout=TIMEOUT_S) as response:
            return Response(response.status, dict(response.headers), b"" if method == "HEAD" else response.read())
    except HTTPError as error:
        return Response(error.code, dict(error.headers or {}), b"")


def fetch_catalog(base_url, fetch=fetch):
    """The live catalog. Before the first publish the private bucket answers 403 or 404, which means empty."""
    url = catalog_url(base_url)
    try:
        response = fetch(url, "GET")
    except (URLError, OSError) as error:
        raise RuntimeError(f"Could not reach {url}: {error}") from error
    if response.status in (403, 404):
        return {"courses": []}
    if response.status != 200:
        raise RuntimeError(f"{url} answered {response.status}")
    try:
        data = json.loads(response.body)
    except ValueError as error:
        raise RuntimeError(f"{url} is not JSON: {error}") from error
    if not isinstance(data, dict) or not isinstance(data.get("courses"), list):
        raise RuntimeError(f"{url} has no courses list")
    return data


if __name__ == "__main__":
    # Prints the course host address from this checkout's Config/DefaultGame.ini, for workflow steps.
    print(read_base_url(DEFAULT_INI.read_text(encoding="utf-8")))
