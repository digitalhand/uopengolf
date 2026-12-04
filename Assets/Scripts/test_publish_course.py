# SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from Assets.Scripts.course_catalog import Response
from Assets.Scripts.package_course import publish
from Assets.Scripts.publish_course import (CATALOG_CACHE, PACK_CACHE, PreconditionFailed, S3Store, label_for,
                                           prefix_of, upload, upload_pair)

BASE = "https://d1.cloudfront.net/courses"
DEFINITION = "/HunterRanch/Course/DA_HunterRanch.DA_HunterRanch"


def listed(version, platform="Linux", game_version="0.2.4", course="HunterRanch"):
    return {"id": course, "version": version, "platform": platform, "game_version": game_version}


class LabelTests(unittest.TestCase):
    def test_compatible_release_reuses_latest_tagged_revision(self):
        catalog = {"courses": [listed("14"), dict(listed("2"), course_compatibility="1"),
                               dict(listed("10"), course_compatibility="1"),
                               dict(listed("12"), course_compatibility="2")]}
        label = label_for(catalog, "HunterRanch", "Linux", "0.2.5", compatibility="1", legacy=("0.2.4",))
        self.assertEqual(label, ("10", True))

    def test_verified_legacy_reused_and_format_bump_allocates_new_label(self):
        catalog = {"courses": [listed("3"), dict(listed("4"), course_compatibility="1")]}
        self.assertEqual(label_for(catalog, "HunterRanch", "Linux", "0.2.5", compatibility="2"), ("5", False))
        self.assertEqual(label_for(catalog, "HunterRanch", "Linux", "0.2.5", compatibility="2",
                                   legacy=("0.2.4",)), ("3", True))

    def test_first_publish_is_one(self):
        self.assertEqual(label_for({"courses": []}, "HunterRanch", "Linux", "0.2.4"), ("1", False))

    def test_a_new_game_version_takes_the_next_number_across_all_game_versions(self):
        catalog = {"courses": [listed("1", game_version="0.2.3"), listed("2", "Windows", "0.2.3"),
                               listed("9", course="Other")]}
        self.assertEqual(label_for(catalog, "HunterRanch", "Linux", "0.2.4"), ("3", False))

    def test_the_second_platform_reuses_the_first_platforms_label(self):
        catalog = {"courses": [listed("1", game_version="0.2.3"), listed("2", "Windows")]}
        self.assertEqual(label_for(catalog, "HunterRanch", "Linux", "0.2.4"), ("2", False))

    def test_an_already_published_platform_is_skipped(self):
        catalog = {"courses": [listed("2")]}
        self.assertEqual(label_for(catalog, "HunterRanch", "Linux", "0.2.4"), ("2", True))

    def test_a_new_revision_always_takes_the_next_number(self):
        catalog = {"courses": [listed("2"), listed("2", "Windows")]}
        self.assertEqual(label_for(catalog, "HunterRanch", "Linux", "0.2.4", new_revision=True), ("3", False))

    def test_dev_builds_never_get_a_label(self):
        with self.assertRaisesRegex(ValueError, "branch build"):
            label_for({"courses": []}, "HunterRanch", "Linux", "0.2.4-dev.abc1234")

    def test_non_numeric_labels_are_ignored_when_counting(self):
        catalog = {"courses": [listed("legacy", game_version="0.1.0"), listed("4", game_version="0.2.0")]}
        self.assertEqual(label_for(catalog, "HunterRanch", "Linux", "0.2.4"), ("5", False))

    def test_prefix_is_the_address_path(self):
        self.assertEqual(prefix_of(BASE), "courses")
        with self.assertRaises(ValueError):
            prefix_of("https://d1.cloudfront.net")


class FakeStore:
    """An in-memory bucket with S3's conditional-write rules."""

    def __init__(self, prefix="courses"):
        self.prefix = prefix
        self.objects = {}
        self.writes = []
        self.count = 0

    def exists(self, key_prefix):
        return any(key.startswith(f"{self.prefix}/{key_prefix}") for key in self.objects)

    def read(self, key):
        found = self.objects.get(f"{self.prefix}/{key}")
        return (found["body"], found["etag"]) if found else (None, None)

    def put(self, key, body, cache_control, content_type, if_match=None, if_none_match=False):
        full = f"{self.prefix}/{key}"
        body = body.read_bytes() if isinstance(body, Path) else body
        current = self.objects.get(full)
        if (if_none_match and current) or (if_match and (not current or current["etag"] != if_match)):
            raise PreconditionFailed(full)
        self.count += 1
        etag = f'"{self.count}"'
        self.objects[full] = {"body": body, "etag": etag, "cache": cache_control, "type": content_type}
        self.writes.append(key)
        return etag


class FakeEdge:
    """CloudFront in front of the fake bucket."""

    def __init__(self, store):
        self.store = store
        self.requests = []

    def fetch(self, url, method="GET"):
        self.requests.append((method, url))
        key = url[len(BASE) + 1:]
        body, _ = self.store.read(key)
        if body is None:
            return Response(403, {}, b"")
        return Response(200, {"Content-Length": str(len(body))}, b"" if method == "HEAD" else body)

    def sha256(self, url):
        return hashlib.sha256(self.fetch(url).body).hexdigest()


class UploadTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        root = Path(self.temp.name)
        self.host = root / "host"
        self.store = FakeStore()
        self.edge = FakeEdge(self.store)
        self.paks = []
        for suffix, body in ((".pak", b"pak"), (".utoc", b"toc"), (".ucas", b"cas" * 10)):
            path = root / f"HunterRanchLinux{suffix}"
            path.write_bytes(body)
            self.paks.append(path)
        self.layout = []
        for name in ("source_layout.json", "source.geojson", "corrections.json", "LICENSE.md"):
            (root / name).write_text("{}")
            self.layout.append(root / name)

    def tearDown(self):
        self.temp.cleanup()

    def pack(self, version="1", platform="Linux", game_version="0.2.4", host=None):
        publish(self.paks, host or self.host, {"id": "HunterRanch", "name": "Hunter Ranch", "definition": DEFINITION,
                                               "version": version, "platform": platform, "game_version": game_version,
                                               "files": []}, self.layout)

    def upload(self, version="1", platform="Linux", host=None, **options):
        return upload(host or self.host, "HunterRanch", version, platform, self.store, BASE, fetch=self.edge.fetch,
                      hash_url=self.edge.sha256, sleep=lambda s: None, **options)

    def live_catalog(self):
        return json.loads(self.store.read("catalog.json")[0])

    def test_pair_requires_both_packs_and_retries_without_another_catalog_write(self):
        self.pack(host=self.host / "Linux")
        args = self.host, "HunterRanch", "1", self.store, BASE
        with self.assertRaises(FileNotFoundError):
            upload_pair(*args)
        self.assertEqual(self.store.writes, [])
        self.pack(platform="Windows", host=self.host / "Windows")
        checked = []
        verify = lambda url, entry, *_: checked.append(entry["platform"])
        upload_pair(*args, verify=verify)
        self.assertEqual(self.store.writes.count("catalog.json"), 1)
        self.assertEqual(self.store.writes[-1], "catalog.json")
        writes = list(self.store.writes)
        upload_pair(*args, verify=verify)
        self.assertEqual(self.store.writes, writes)
        self.assertEqual(checked, ["Linux", "Windows"] * 2)

    def test_pair_blocks_mismatched_layout_or_older_revision(self):
        self.pack(host=self.host / "Linux")
        self.pack(platform="Windows", host=self.host / "Windows")
        self.pack(version="2")
        self.upload(version="2")
        args = self.host, "HunterRanch", "1", self.store, BASE
        with self.assertRaisesRegex(ValueError, "newer revision"):
            upload_pair(*args)
        (self.host / "Windows/HunterRanch/1/layout/LICENSE.md").write_text("another layout")
        with self.assertRaisesRegex(ValueError, "different course layouts"):
            upload_pair(*args)
        self.assertEqual(self.store.writes.count("catalog.json"), 1)

    def test_publishes_pack_layout_then_catalog(self):
        self.pack()
        self.upload(verify_download=True)
        self.assertEqual(self.store.writes[:3], ["HunterRanch/1/Linux/Course.pak", "HunterRanch/1/Linux/Course.utoc",
                                                 "HunterRanch/1/Linux/Course.ucas"])
        self.assertEqual(self.store.writes[-1], "catalog.json")
        self.assertEqual(sorted(w for w in self.store.writes if "/layout/" in w),
                         ["HunterRanch/1/layout/LICENSE.md", "HunterRanch/1/layout/corrections.json",
                          "HunterRanch/1/layout/source.geojson", "HunterRanch/1/layout/source_layout.json"])
        pak = self.store.objects["courses/HunterRanch/1/Linux/Course.pak"]
        self.assertEqual((pak["cache"], pak["type"]), (PACK_CACHE, "application/octet-stream"))
        catalog = self.store.objects["courses/catalog.json"]
        self.assertEqual((catalog["cache"], catalog["type"]), (CATALOG_CACHE, "application/json"))
        self.assertEqual([c["version"] for c in self.live_catalog()["courses"]], ["1"])
        self.assertIn(("HEAD", f"{BASE}/HunterRanch/1/Linux/Course.ucas"), self.edge.requests)

    def test_the_second_platform_keeps_the_first_and_shares_its_layout(self):
        self.pack()
        self.upload()
        other = Path(self.temp.name) / "windows-host"
        self.pack(platform="Windows", host=other)
        self.upload(platform="Windows", host=other)
        self.assertEqual(sorted(c["platform"] for c in self.live_catalog()["courses"]), ["Linux", "Windows"])
        layout_writes = [w for w in self.store.writes if "/layout/" in w]
        self.assertEqual(len(layout_writes), 4)

    def test_other_game_versions_stay_listed(self):
        self.pack("1", game_version="0.2.3")
        self.upload("1")
        other = Path(self.temp.name) / "next"
        self.pack("2", game_version="0.2.4", host=other)
        self.upload("2", host=other)
        self.assertEqual(sorted((c["version"], c["game_version"]) for c in self.live_catalog()["courses"]),
                         [("1", "0.2.3"), ("2", "0.2.4")])

    def test_a_listed_version_is_never_overwritten(self):
        self.pack()
        self.upload()
        writes = len(self.store.writes)
        with self.assertRaisesRegex(ValueError, "already published"):
            self.upload()
        self.assertEqual(len(self.store.writes), writes)

    def test_an_unlisted_earlier_upload_is_replaced(self):
        self.pack()
        self.store.put("HunterRanch/1/Linux/Course.pak", b"partial", PACK_CACHE, "application/octet-stream")
        self.upload()
        self.assertEqual(self.store.read("HunterRanch/1/Linux/Course.pak")[0], b"pak")

    def test_a_changed_local_file_is_refused_before_any_upload(self):
        self.pack()
        (self.host / "HunterRanch/1/Linux/Course.ucas").write_bytes(b"other")
        with self.assertRaisesRegex(ValueError, "Course.ucas"):
            self.upload()
        self.assertEqual(self.store.writes, [])

    def test_a_missing_local_entry_is_refused(self):
        self.pack()
        with self.assertRaisesRegex(ValueError, "does not list"):
            self.upload(version="2")

    def test_dev_game_versions_are_refused(self):
        self.pack(game_version="0.2.4-dev.abc1234")
        with self.assertRaisesRegex(ValueError, "branch build"):
            self.upload()
        self.assertEqual(self.store.writes, [])

    def test_a_catalog_write_conflict_is_retried_once(self):
        self.pack()
        original_put = self.store.put
        conflicts = {"left": 1}

        def put(key, *args, **kwargs):
            if key == "catalog.json" and conflicts["left"]:
                conflicts["left"] -= 1
                raise PreconditionFailed(key)
            return original_put(key, *args, **kwargs)
        self.store.put = put
        self.upload()
        self.assertEqual([c["platform"] for c in self.live_catalog()["courses"]], ["Linux"])

    def test_two_catalog_conflicts_fail(self):
        self.pack()
        original_put = self.store.put

        def put(key, *args, **kwargs):
            if key == "catalog.json":
                raise PreconditionFailed(key)
            return original_put(key, *args, **kwargs)
        self.store.put = put
        with self.assertRaises(PreconditionFailed):
            self.upload()

    def test_a_new_catalog_is_written_only_if_none_exists(self):
        self.pack()
        calls = []
        original_put = self.store.put

        def put(key, *args, **kwargs):
            if key == "catalog.json":
                calls.append(kwargs)
            return original_put(key, *args, **kwargs)
        self.store.put = put
        self.upload()
        self.assertEqual(calls, [{"if_match": None, "if_none_match": True}])

    def test_an_invalid_live_entry_stops_the_catalog_write(self):
        self.pack()
        broken = {"courses": [{"id": "HunterRanch", "version": "1.3", "platform": "Linux", "game_version": "0.1.0",
                               "name": "x", "definition": DEFINITION, "files": []}]}
        self.store.put("catalog.json", json.dumps(broken).encode(), CATALOG_CACHE, "application/json")
        with self.assertRaisesRegex(ValueError, "version '1.3'"):
            self.upload()
        self.assertEqual(json.loads(self.store.read("catalog.json")[0]), broken)

    def test_a_wrong_size_at_the_edge_fails_the_live_check(self):
        self.pack()
        real = self.edge.fetch

        def fetch(url, method="GET"):
            response = real(url, method)
            if method == "HEAD" and url.endswith("Course.utoc"):
                return Response(200, {"content-length": "1"}, b"")
            return response
        with self.assertRaisesRegex(RuntimeError, "Course.utoc"):
            upload(self.host, "HunterRanch", "1", "Linux", self.store, BASE, fetch=fetch, hash_url=self.edge.sha256,
                   sleep=lambda s: None)

    def test_a_catalog_that_never_shows_the_entry_fails_after_waiting(self):
        self.pack()
        waits = []

        def stale(url, method="GET"):
            if url.endswith("catalog.json"):
                return Response(200, {}, b'{"courses": []}')
            return self.edge.fetch(url, method)
        with self.assertRaisesRegex(RuntimeError, "catalog"):
            upload(self.host, "HunterRanch", "1", "Linux", self.store, BASE, fetch=stale, hash_url=self.edge.sha256,
                   sleep=waits.append)
        self.assertGreaterEqual(sum(waits), 300)

    def test_a_bad_download_hash_fails_verification(self):
        self.pack()
        with self.assertRaisesRegex(RuntimeError, "SHA-256"):
            upload(self.host, "HunterRanch", "1", "Linux", self.store, BASE, fetch=self.edge.fetch,
                   hash_url=lambda url: "0" * 64, sleep=lambda s: None, verify_download=True)


class FakeAws:
    def __init__(self, results):
        self.results = list(results)
        self.calls = []

    def __call__(self, args):
        self.calls.append(args)
        code, out, err = self.results.pop(0)
        return subprocess.CompletedProcess(args, code, out, err)


class S3StoreTests(unittest.TestCase):
    def test_exists_lists_one_key_under_the_prefix(self):
        aws = FakeAws([(0, '{"KeyCount": 1}', ""), (0, '{"KeyCount": 0}', "")])
        store = S3Store("bucket", "courses", aws)
        self.assertTrue(store.exists("HunterRanch/1/Linux/"))
        self.assertFalse(store.exists("HunterRanch/1/layout/"))
        self.assertEqual(aws.calls[0], ["s3api", "list-objects-v2", "--bucket", "bucket", "--prefix",
                                        "courses/HunterRanch/1/Linux/", "--max-keys", "1", "--no-paginate",
                                        "--output", "json"])

    def test_read_of_a_missing_key_does_not_fetch(self):
        aws = FakeAws([(0, '{"KeyCount": 0}', "")])
        self.assertEqual(S3Store("bucket", "courses", aws).read("catalog.json"), (None, None))
        self.assertEqual(len(aws.calls), 1)

    def test_read_returns_body_and_etag(self):
        def get(args):
            if args[1] == "get-object":
                Path(args[-3]).write_bytes(b'{"courses": []}')
                return subprocess.CompletedProcess(args, 0, '{"ETag": "\\"e1\\""}', "")
            return subprocess.CompletedProcess(args, 0, '{"KeyCount": 1}', "")
        self.assertEqual(S3Store("bucket", "courses", get).read("catalog.json"), (b'{"courses": []}', '"e1"'))

    def test_put_sends_cache_type_checksum_and_condition(self):
        aws = FakeAws([(0, '{"ETag": "\\"e2\\""}', "")])
        etag = S3Store("bucket", "courses", aws).put("catalog.json", b"{}", CATALOG_CACHE, "application/json",
                                                     if_match='"e1"')
        self.assertEqual(etag, '"e2"')
        args = aws.calls[0]
        self.assertEqual(args[:6], ["s3api", "put-object", "--bucket", "bucket", "--key", "courses/catalog.json"])
        for flag, value in (("--cache-control", CATALOG_CACHE), ("--content-type", "application/json"),
                            ("--checksum-algorithm", "SHA256"), ("--if-match", '"e1"')):
            self.assertEqual(args[args.index(flag) + 1], value)
        self.assertNotIn("--if-none-match", args)

    def test_put_if_none_match(self):
        aws = FakeAws([(0, '{"ETag": "\\"e1\\""}', "")])
        S3Store("bucket", "courses", aws).put("catalog.json", b"{}", CATALOG_CACHE, "application/json", if_none_match=True)
        self.assertEqual(aws.calls[0][aws.calls[0].index("--if-none-match") + 1], "*")

    def test_failed_preconditions_are_recognised(self):
        for message in ("An error occurred (PreconditionFailed) when calling the PutObject operation",
                        "An error occurred (ConditionalRequestConflict) when calling the PutObject operation"):
            aws = FakeAws([(254, "", message)])
            with self.subTest(message=message), self.assertRaises(PreconditionFailed):
                S3Store("bucket", "courses", aws).put("catalog.json", b"{}", CATALOG_CACHE, "application/json",
                                                      if_match='"e1"')

    def test_other_errors_are_reported(self):
        aws = FakeAws([(254, "", "An error occurred (AccessDenied)")])
        with self.assertRaisesRegex(RuntimeError, "AccessDenied"):
            S3Store("bucket", "courses", aws).exists("x/")

    def test_dry_run_reads_but_does_not_write(self):
        aws = FakeAws([])
        store = S3Store("bucket", "courses", aws, dry_run=True)
        self.assertIsNone(store.put("catalog.json", b"{}", CATALOG_CACHE, "application/json"))
        self.assertEqual(aws.calls, [])


if __name__ == "__main__":
    unittest.main()
