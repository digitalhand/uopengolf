#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Download pinned Poly Haven (CC0) sources into the Blender art root.

    python3 Plugins/OpenGolfSavanna/Scripts/FetchPolyHaven.py [asset ...] [--art-root DIR]

Each file lands in <art root>/PolyHaven/<asset>/ and must match the size and MD5 that Poly
Haven publishes for it; files that already match are kept. A SHA256SUMS file is written
beside them for provenance. Nothing here is committed: the export scripts turn these sources
into Unreal-ready assets. Poly Haven assets are CC0 (https://polyhaven.com/license).
"""
from pathlib import Path
import hashlib
import sys
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "OpenGolfCourse/Scripts"))
from art_root import art_root

USER_AGENT = "UOpenGolf-FetchPolyHaven/1 (+https://github.com/digitalhand/uopengolf)"
_MODELS = "https://dl.polyhaven.org/file/ph-assets/Models/"
_TEXTURES = "https://dl.polyhaven.org/file/ph-assets/Textures/"
# (path inside the asset folder, url, md5, size), from https://api.polyhaven.com/files/<asset>.
ASSETS = {
    # Hunter Ranch's tree (ExportIslandTree.py in the course plugin): the .blend keeps the geometry-node leaves
    # and twigs; these are the textures it opens, including the trunk's EXR normal and roughness.
    "island_tree_02": [
        ("island_tree_02_2k.blend", _MODELS + "blend/2k/island_tree_02/island_tree_02_2k.blend",
         "a2c339169748f43a127de6e993909251", 38797376),
        ("textures/island_tree_02_branches_diff_2k.png", _MODELS + "png/2k/island_tree_02/island_tree_02_branches_diff_2k.png",
         "f288bf34ce29dde5e1675374edb9cd04", 19963299),
        ("textures/island_tree_02_branches_nor_gl_2k.png", _MODELS + "png/2k/island_tree_02/island_tree_02_branches_nor_gl_2k.png",
         "98af2803beca2055fde16a4ca8f2151a", 20594936),
        ("textures/island_tree_02_branches_rough_2k.png", _MODELS + "png/2k/island_tree_02/island_tree_02_branches_rough_2k.png",
         "f2c70d75834aa97f7ef173c119f92f8d", 4730461),
        ("textures/island_tree_02_diff_2k.jpg", _MODELS + "jpg/2k/island_tree_02/island_tree_02_diff_2k.jpg",
         "1593cf55910abff0a418b2799870471a", 2684467),
        ("textures/island_tree_02_leaves_alpha_2k.png", _MODELS + "png/2k/island_tree_02/island_tree_02_leaves_alpha_2k.png",
         "063774afef8fe1d35ce52d56bf41bf81", 139077),
        ("textures/island_tree_02_leaves_diff_2k.png", _MODELS + "png/2k/island_tree_02/island_tree_02_leaves_diff_2k.png",
         "d54fd06a5611278810df55d427cc4b1b", 6428036),
        ("textures/island_tree_02_leaves_nor_gl_2k.png", _MODELS + "png/2k/island_tree_02/island_tree_02_leaves_nor_gl_2k.png",
         "3d3d53270e1a5d6be297307c7ab8629c", 10109651),
        ("textures/island_tree_02_leaves_rough_2k.png", _MODELS + "png/2k/island_tree_02/island_tree_02_leaves_rough_2k.png",
         "a49ed311f1d7f504a17d917ffbc83bd1", 2723975),
        ("textures/island_tree_02_nor_gl_2k.exr", _MODELS + "exr/2k/island_tree_02/island_tree_02_nor_gl_2k.exr",
         "b5067ab2c01d1fef4244c6770da9e960", 8745504),
        ("textures/island_tree_02_rough_2k.exr", _MODELS + "exr/2k/island_tree_02/island_tree_02_rough_2k.exr",
         "643e4642606416145ba90d578ac423f2", 3207462),
    ],
    # Ground under the rough's blades (ExportLeafyGrass.py): a dense leafy turf seen from above, so gaps between
    # blades read as grass rather than bare ground.
    "leafy_grass": [
        ("maps/leafy_grass_diff_2k.png", _TEXTURES + "png/2k/leafy_grass/leafy_grass_diff_2k.png",
         "91c82271318a5bbe69182404c6dff730", 23606854),
        ("maps/leafy_grass_nor_gl_2k.png", _TEXTURES + "png/2k/leafy_grass/leafy_grass_nor_gl_2k.png",
         "99b68312712462595976eb2baef58c6b", 24430051),
    ],
    # Desert sand (licence roadmap row 3).
    # 8-bit JPGs: Unreal imports Poly Haven's 16-bit PNGs as linear data and washes the colour out.
    "red_sand": [
        ("maps/red_sand_diff_2k.jpg", _TEXTURES + "jpg/2k/red_sand/red_sand_diff_2k.jpg",
         "2b3c5fd8aaa0b1cc354ece7f7068cd72", 2284307),
        ("maps/red_sand_nor_gl_2k.jpg", _TEXTURES + "jpg/2k/red_sand/red_sand_nor_gl_2k.jpg",
         "9cfede9a012e8530c0034ba0d16543d1", 4550804),
        ("maps/red_sand_rough_2k.jpg", _TEXTURES + "jpg/2k/red_sand/red_sand_rough_2k.jpg",
         "054f39db62d74feaa767c86c707b61ae", 2271870),
    ],
    # The Training range's worn tee (PrepareTeeScans.py): bleached, thin turf and cloddy bare ground.
    "withered_grass": [
        ("maps/withered_grass_diff_2k.jpg", _TEXTURES + "jpg/2k/withered_grass/withered_grass_diff_2k.jpg",
         "503d5c7262c46351e5b0acdcc90dd30b", 4632786),
        ("maps/withered_grass_disp_2k.jpg", _TEXTURES + "jpg/2k/withered_grass/withered_grass_disp_2k.jpg",
         "79a099429fb43c8557d223ba4fed887b", 2432965),
    ],
    "farm_soil": [
        ("maps/farm_soil_diff_2k.jpg", _TEXTURES + "jpg/2k/farm_soil/farm_soil_diff_2k.jpg",
         "e3e04001c421396999827980615096b0", 2841569),
        ("maps/farm_soil_nor_dx_2k.jpg", _TEXTURES + "jpg/2k/farm_soil/farm_soil_nor_dx_2k.jpg",
         "2cefac9632de63ac62b317850eaa0af0", 5891348),
        ("maps/farm_soil_disp_2k.jpg", _TEXTURES + "jpg/2k/farm_soil/farm_soil_disp_2k.jpg",
         "fa76120863c176194f21c4f97ecb049d", 1570471),
    ],
}


def _digest(path, algorithm):
    hasher = hashlib.new(algorithm)
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            hasher.update(block)
    return hasher.hexdigest()


def matches(path, md5, size):
    path = Path(path)
    return path.is_file() and path.stat().st_size == size and _digest(path, "md5") == md5


def sha256sums(folder, paths):
    return "".join(f"{_digest(Path(folder) / path, 'sha256')}  {path}\n" for path in paths)


def download(url, target, md5, size):
    partial = target.with_name(target.name + ".part")
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=120) as response, open(partial, "wb") as handle:
        for block in iter(lambda: response.read(1 << 20), b""):
            handle.write(block)
    if not matches(partial, md5, size):
        partial.unlink()
        raise RuntimeError(f"{url} does not match its pinned size and MD5")
    partial.replace(target)


def fetch(name, root):
    folder = root / "PolyHaven" / name
    for path, url, md5, size in ASSETS[name]:
        target = folder / path
        target.parent.mkdir(parents=True, exist_ok=True)
        if matches(target, md5, size):
            print("Kept", target)
            continue
        print("Downloading", url)
        download(url, target, md5, size)
    (folder / "SHA256SUMS").write_text(sha256sums(folder, [path for path, *_ in ASSETS[name]]))
    print("POLYHAVEN_FETCHED", name, folder)
    return folder


def main(argv):
    names = [arg for index, arg in enumerate(argv) if not arg.startswith("--") and (index == 0 or argv[index - 1] != "--art-root")]
    unknown = sorted(set(names) - set(ASSETS))
    if unknown:
        raise SystemExit(f"Unknown assets: {', '.join(unknown)}; known: {', '.join(ASSETS)}")
    root = art_root(["--", *argv])
    for name in names or ASSETS:
        fetch(name, root)


if __name__ == "__main__":
    main(sys.argv[1:])
