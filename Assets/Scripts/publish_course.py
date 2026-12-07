# SPDX-License-Identifier: MIT
"""Pick a course pack's version label and publish packs to the course host (S3 behind CloudFront).

The release workflows run `label` on the packaging runner before cooking, and `upload` from a GitHub-hosted job that
assumed the course publisher role through GitHub OIDC; nobody publishes from a workstation. Both read the host
address, [CourseDownloads] BaseUrl, from Config/DefaultGame.ini, the same value the game reads.

Labels are whole numbers, because the game accepts only letters, digits, '_' and '-'. Compatible game releases share an existing platform pack until a new course revision is requested. A version the live catalog lists is
never overwritten; files an interrupted upload left behind are not listed, so no player has seen them, and a later
run replaces them.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
from urllib.parse import urlparse
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parent))
from course_catalog import (PLATFORMS, USER_AGENT, TIMEOUT_S, catalog_url, entry_problems, fetch,  # noqa: E402
                            compatible_entries, fetch_catalog, is_dev_version, read_base_url, platform_compatibility)
from package_course import merge_entry, sha256_file  # noqa: E402
from project_version import DEFAULT_INI, read_project_version  # noqa: E402

BUCKET = "digitalhand-uopengolf-courses"
PACK_CACHE = "public, max-age=31536000, immutable"
CATALOG_CACHE = "public, max-age=300"
CONTENT_TYPES = {".json": "application/json", ".geojson": "application/geo+json", ".md": "text/markdown; charset=utf-8"}
PACK_TYPE = "application/octet-stream"
# The catalog's max-age plus CloudFront's own delay.
CATALOG_WAIT_S = 330
CATALOG_POLL_S = 15
CONFLICTS = ("PreconditionFailed", "ConditionalRequestConflict")
HASH_CHUNK = 1 << 20


class PreconditionFailed(RuntimeError):
    """Another publish changed the catalog between our read and our write."""


def prefix_of(base_url):
    """The bucket key prefix the host address serves, such as courses."""
    prefix = urlparse(base_url).path.strip("/")
    if not prefix:
        raise ValueError(f"{base_url} has no path; the bucket only serves a prefix such as /courses")
    return prefix


def label_for(catalog, course, platform, game_version, new_revision=False, compatibility=None, legacy=()):
    """Reuse a compatible revision, or allocate a fresh immutable label for a new cook."""
    if is_dev_version(game_version):
        raise ValueError(f"{game_version} is a branch build; only release tags publish course packs")
    entries = [c for c in catalog.get("courses", []) if c.get("id") == course]
    same = compatible_entries(entries, course, game_version, compatibility, legacy)
    if not new_revision:
        for entry in same:
            if entry.get("platform") == platform:
                return entry["version"], True
        shared = sorted({c["version"] for c in same if str(c.get("version", "")).isdigit()}, key=int)
        if shared and not is_listed(catalog, course, shared[-1], platform):
            return shared[-1], False
    numbers = [int(c["version"]) for c in entries if str(c.get("version", "")).isdigit()]
    return str(max(numbers, default=0) + 1), False


class S3Store:
    """The bucket through the AWS CLI. Keys are relative to the prefix the host address serves."""

    def __init__(self, bucket, prefix, runner=None, dry_run=False):
        self.bucket = bucket
        self.prefix = prefix
        self.dry_run = dry_run
        self.runner = runner or (lambda args: subprocess.run(["aws", *args], capture_output=True, text=True))

    def _aws(self, args):
        result = self.runner(args)
        if result.returncode != 0:
            message = (result.stderr or result.stdout or "").strip()
            if any(code in message for code in CONFLICTS):
                raise PreconditionFailed(message)
            raise RuntimeError(f"aws {' '.join(args[:2])} failed: {message}")
        return json.loads(result.stdout) if result.stdout.strip() else {}

    def exists(self, key_prefix):
        listing = self._aws(["s3api", "list-objects-v2", "--bucket", self.bucket, "--prefix",
                             f"{self.prefix}/{key_prefix}", "--max-keys", "1", "--no-paginate", "--output", "json"])
        return listing.get("KeyCount", 0) > 0

    def read(self, key):
        """(body, ETag), or (None, None) when the key does not exist."""
        if not self.exists(key):
            return None, None
        with TemporaryDirectory() as temp:
            out = Path(temp) / "object"
            meta = self._aws(["s3api", "get-object", "--bucket", self.bucket, "--key", f"{self.prefix}/{key}",
                              str(out), "--output", "json"])
            return out.read_bytes(), meta["ETag"]

    def put(self, key, body, cache_control, content_type, if_match=None, if_none_match=False):
        """Uploads a file (Path) or bytes and returns the new ETag. if_match / if_none_match make it conditional."""
        if self.dry_run:
            print(f"Would upload s3://{self.bucket}/{self.prefix}/{key} ({content_type})", flush=True)
            return None
        with TemporaryDirectory() as temp:
            if not isinstance(body, Path):
                path = Path(temp) / "body"
                path.write_bytes(body)
                body = path
            args = ["s3api", "put-object", "--bucket", self.bucket, "--key", f"{self.prefix}/{key}", "--body", str(body),
                    "--cache-control", cache_control, "--content-type", content_type, "--checksum-algorithm", "SHA256",
                    "--output", "json"]
            if if_match:
                args += ["--if-match", if_match]
            if if_none_match:
                args += ["--if-none-match", "*"]
            return self._aws(args).get("ETag")


def local_pack(host, course, version, platform):
    """The local catalog entry and its checked files, from the folder package_course.py wrote."""
    catalog = json.loads((host / "catalog.json").read_text(encoding="utf-8"))
    entries = [c for c in catalog["courses"] if (c["id"], c["version"], c["platform"]) == (course, version, platform)]
    if len(entries) != 1:
        raise ValueError(f"{host / 'catalog.json'} does not list {course} version {version} for {platform}")
    entry = entries[0]
    problems = entry_problems(entry)
    if problems:
        raise ValueError(f"The game would skip this entry: {'; '.join(problems)}")
    if is_dev_version(entry["game_version"]):
        raise ValueError(f"{entry['game_version']} is a branch build; only release tags publish course packs")
    if not entry.get("layout"):
        raise ValueError("The entry has no layout folder; the Open Database License needs the layout published")
    folder = host / course / version / platform
    files = []
    for record in entry["files"]:
        path = folder / record["name"]
        if not path.is_file() or path.stat().st_size != record["size"] or sha256_file(path) != record["sha256"]:
            raise ValueError(f"{path} does not match its catalog size and SHA-256")
        files.append(path)
    layout = sorted(p for p in (host / entry["layout"]).iterdir() if p.is_file())
    if not layout:
        raise ValueError(f"{host / entry['layout']} is empty")
    return entry, files, layout


def is_listed(catalog, course, version, platform):
    return any((c.get("id"), c.get("version"), c.get("platform")) == (course, version, platform)
               for c in catalog.get("courses", []))


def write_catalog(store, entry):
    return write_entries(store, [entry])


def write_entries(store, entries, allow_retry=False):
    """Adds entry to the live catalog with a conditional write, re-reading once if another publish got there first."""
    for attempt in (1, 2):
        body, etag = store.read("catalog.json")
        live = json.loads(body) if body is not None else {"courses": []}
        merged = live
        for entry in entries:
            existing = [c for c in live["courses"] if c["id"] == entry["id"] and c["platform"] == entry["platform"]]
            if any(c["version"] == entry["version"] for c in existing):
                if allow_retry and entry in existing:
                    continue
                raise ValueError(f"{entry['id']} version {entry['version']} for {entry['platform']} is already published")
            merged = merge_entry(merged, entry)
        if merged is live:
            return live
        for listed in merged["courses"]:
            problems = entry_problems(listed)
            if problems:
                raise ValueError(f"Catalog entry {listed.get('id')} {listed.get('version')} {listed.get('platform')} "
                                 f"would be skipped by the game: {'; '.join(problems)}")
        try:
            store.put("catalog.json", (json.dumps(merged, indent=2) + "\n").encode(), CATALOG_CACHE, "application/json",
                      if_match=etag, if_none_match=etag is None)
            return merged
        except PreconditionFailed:
            if attempt == 2:
                raise
            print("The catalog changed while publishing; reading it again.", flush=True)


def download_sha256(url):
    digest = hashlib.sha256()
    with urlopen(Request(url, headers={"User-Agent": USER_AGENT}), timeout=TIMEOUT_S) as response:
        while chunk := response.read(HASH_CHUNK):
            digest.update(chunk)
    return digest.hexdigest()


def header(headers, name):
    return next((value for key, value in headers.items() if key.lower() == name.lower()), None)


def check_live(base_url, entry, fetch, hash_url, sleep, verify_download):
    """What players get through CloudFront: the catalog lists the entry, and every file has the right size (and hash)."""
    waited = 0
    while True:
        catalog = fetch_catalog(base_url, fetch)
        if any(c.get("id") == entry["id"] and c.get("version") == entry["version"] and
               c.get("platform") == entry["platform"] and c.get("files") == entry["files"] for c in catalog["courses"]):
            break
        if waited >= CATALOG_WAIT_S:
            raise RuntimeError(f"{catalog_url(base_url)} still does not list {entry['id']} {entry['version']} "
                               f"for {entry['platform']} after {waited} s")
        sleep(CATALOG_POLL_S)
        waited += CATALOG_POLL_S
    for record in entry["files"]:
        url = f"{base_url}/{entry['id']}/{entry['version']}/{entry['platform']}/{record['name']}"
        response = fetch(url, "HEAD")
        size = header(response.headers, "Content-Length")
        if response.status != 200 or size != str(record["size"]):
            raise RuntimeError(f"{url} answered {response.status} with Content-Length {size}, expected {record['size']}")
        if verify_download and hash_url(url) != record["sha256"]:
            raise RuntimeError(f"{url} does not match its SHA-256")
    print(f"Live: {catalog_url(base_url)} lists {entry['id']} {entry['version']} for {entry['platform']}", flush=True)


def upload(host, course, version, platform, store, base_url, fetch=fetch, hash_url=download_sha256, sleep=time.sleep,
           verify_download=False):
    """Publishes one platform's pack: pack files, then the shared layout, then the catalog, then a live check."""
    entry, files, layout = local_pack(host, course, version, platform)
    body, _ = store.read("catalog.json")
    if body is not None and is_listed(json.loads(body), course, version, platform):
        raise ValueError(f"{course} version {version} for {platform} is already published")
    pack_key = f"{course}/{version}/{platform}/"
    if store.exists(pack_key):
        print(f"Replacing files an earlier, unfinished upload left under {pack_key}; they were never listed.", flush=True)
    for path in files:
        store.put(pack_key + path.name, path, PACK_CACHE, PACK_TYPE)
    layout_key = entry["layout"]
    if store.exists(layout_key):
        print(f"{layout_key} is already published by another platform of this version; keeping it.", flush=True)
    else:
        for path in layout:
            store.put(layout_key + path.name, path, PACK_CACHE, CONTENT_TYPES.get(path.suffix, PACK_TYPE))
    write_catalog(store, entry)
    if getattr(store, "dry_run", False):
        print("Dry run: nothing was uploaded, so the live check was skipped.", flush=True)
        return entry
    check_live(base_url, entry, fetch, hash_url, sleep, verify_download)
    return entry


def upload_pair(hosts, course, version, store, base_url, verify=check_live):
    """Both platforms become visible in the same catalog write."""
    packs = [local_pack(hosts / platform, course, version, platform) for platform in PLATFORMS]
    entries = [pack[0] for pack in packs]
    first, second = entries
    for key in ("name", "definition", "game_version", "layout", "attribution"):
        if first.get(key) != second.get(key):
            raise ValueError(f"Platform packs disagree on {key}")
    layouts = [{p.name: sha256_file(p) for p in layout} for _, _, layout in packs]
    if layouts[0] != layouts[1]:
        raise ValueError("Platform packs have different course layouts")
    body, _ = store.read("catalog.json")
    listed = json.loads(body)["courses"] if body else []
    for entry in entries:
        matching = [c for c in listed if c["id"] == course and c["version"] == version]
        if matching and entry not in matching:
            raise ValueError(f"Revision {version} already belongs to another publish")
    if not all(entry in listed for entry in entries):
        if any(c["id"] == course and str(c["version"]).isdigit() and int(c["version"]) >= int(version) for c in listed):
            raise ValueError("A newer revision was published during the cook. Start a new run.")
        for entry, files, _ in packs:
            for path in files:
                store.put(f"{course}/{version}/{entry['platform']}/{path.name}", path, PACK_CACHE, PACK_TYPE)
        for path in packs[0][2]:
            store.put(first["layout"] + path.name, path, PACK_CACHE, CONTENT_TYPES.get(path.suffix, PACK_TYPE))
        write_entries(store, entries, allow_retry=True)
    for entry in entries:
        verify(base_url, entry, fetch, download_sha256, time.sleep, True)


def project_settings(platform):
    text = DEFAULT_INI.read_text(encoding="utf-8")
    return read_base_url(text), read_project_version(text), *platform_compatibility(text, platform)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    label = commands.add_parser("label", help="print version=<label> and skip=true|false for GitHub outputs")
    label.add_argument("--course", default="HunterRanch")
    label.add_argument("--platform", choices=PLATFORMS, required=True)
    label.add_argument("--new-revision", action="store_true", help="publish a new label for an already listed version")
    send = commands.add_parser("upload", help="publish one platform's pack from a package_course.py folder")
    send.add_argument("--host", type=Path, required=True)
    send.add_argument("--version", required=True)
    send.add_argument("--platform", choices=PLATFORMS, required=True)
    send.add_argument("--course", default="HunterRanch")
    send.add_argument("--bucket", default=BUCKET)
    send.add_argument("--verify-download", action="store_true", help="also download every file and check its SHA-256")
    send.add_argument("--dry-run", action="store_true")
    pair = commands.add_parser("upload-pair", help="publish checked Linux and Windows packs together")
    pair.add_argument("--hosts", type=Path, required=True)
    pair.add_argument("--course", required=True)
    pair.add_argument("--version", required=True)
    args = parser.parse_args(argv)
    if args.command == "upload-pair":
        base_url = read_base_url(DEFAULT_INI.read_text(encoding="utf-8"))
        upload_pair(args.hosts, args.course, args.version, S3Store(BUCKET, prefix_of(base_url)), base_url)
        return
    base_url, game_version, compatibility, legacy = project_settings(args.platform)
    if args.command == "label":
        version, skip = label_for(fetch_catalog(base_url), args.course, args.platform, game_version,
                                  args.new_revision, compatibility, legacy)
        print(f"{args.course} {args.platform} for game {game_version}: label {version}"
              f"{', already published' if skip else ''}", file=sys.stderr)
        print(f"version={version}\nskip={'true' if skip else 'false'}")
        return
    store = S3Store(args.bucket, prefix_of(base_url), dry_run=args.dry_run)
    upload(args.host.resolve(), args.course, args.version, args.platform, store, base_url,
           verify_download=args.verify_download)


if __name__ == "__main__":
    main()
