# SPDX-License-Identifier: MIT
"""Build an offline terrain grid, aerial reference and geographic layout from public sources.

    python3 prepare_course_site.py <site recipe.json> <source folder>

Downloads are cached in the source folder, so a second run works offline. The recipe names the
elevation tile, the OpenStreetMap extract, the course boundary way, the scorecard and optionally an
aerial image service, an author corrections file and a folder of local map edits (osm_edits: iD osmChange files,
hole_01.osc, ..., applied in name order over the cached extract; a list of folders is applied in its order), both
relative to the recipe. A recipe that "extends" another one beside it takes every setting it does not have itself, and
drops one it sets to null. One with a "practice_ground" block has a mapped practice range, whose green and tee are
levelled; a "practice_range" block makes a map of that range, not of a course (practice_range.py).
"""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory
from urllib.parse import urlencode
from urllib.request import urlopen
import xml.etree.ElementTree as ET
from zipfile import ZipFile

import numpy as np
from osgeo import gdal

import apply_osm_changes
from course_coordinates import GRID_FILE
from course_bounds import contains
import course_corrections
import course_validate
from prepare_course_elevation import prepare
import prepare_course_backdrop as backdrop
from course_layout import WATER_KINDS, make_layout, rings_from_ways
from ground_grid import GroundGrid
from ground_levelling import ground_levelled
import practice_range

WATER_TAGS = {"natural": ("water",), "water": ("pond", "lake", "reservoir"), "golf": WATER_KINDS}
AERIAL_MAX_PIXELS = 4000
# Survey tiles cut along a chart edge carry unreliable outermost samples there: Campestre's two tiles agree exactly
# where they overlap, except for the last valid sample of each, which is up to a metre off and drew a ridge between
# them. That many samples next to missing data are dropped before tiles are joined; overlapping tiles still cover them.
EDGE_TRIM_SAMPLES = 2


def cache(url, path):
    if path.is_file():
        return
    with TemporaryDirectory(dir=path.parent) as scratch:
        temp = Path(scratch) / "download"
        with urlopen(url, timeout=180) as source, temp.open("wb") as target:
            shutil.copyfileobj(source, target)
        temp.replace(path)


def feature_kind(tags):
    """The layout kind for a map feature's tags, or None to ignore it."""
    if tags.get("golf") and tags["golf"] not in WATER_KINDS:
        return tags["golf"]
    if any(tags.get(key) in values for key, values in WATER_TAGS.items()):
        return "water"
    return None


def _feature(fid, kind, tags, coords, closed, holes=()):
    rings = [ring + ring[:1] for ring in (coords, *holes)]
    return {"type": "Feature", "id": fid, "properties": {"kind": kind, **tags},
            "geometry": {"type": "Polygon" if closed else "LineString", "coordinates": rings if closed else coords}}


def layout(xml, config):
    """GeoJSON features for golf ways, golf multipolygons and water, plus hole numbers needing route review."""
    root = ET.parse(xml)
    nodes = {n.get("id"): [float(n.get("lon")), float(n.get("lat"))] for n in root.iter("node")}
    ways = {w.get("id"): w for w in root.iter("way")}
    features = []
    routes = defaultdict(list)
    for way in ways.values():
        tags = {t.get("k"): t.get("v") for t in way.findall("tag")}
        kind = "course_boundary" if way.get("id") == config["boundary_way"] else feature_kind(tags)
        if not kind:
            continue
        coords = [nodes[n.get("ref")] for n in way.findall("nd")]
        closed = len(coords) >= 4 and coords[0] == coords[-1] and kind not in ("hole", "cartpath")
        features.append(_feature("way/" + way.get("id"), kind, tags, coords[:-1] if closed else coords, closed))
        if kind == "hole":
            routes[tags.get("ref")].append("way/" + way.get("id"))
    for relation in root.iter("relation"):
        tags = {t.get("k"): t.get("v") for t in relation.findall("tag")}
        kind = feature_kind(tags)
        if tags.get("type") != "multipolygon" or not kind:
            continue
        outer, inner = (rings_from_ways([[nodes[n.get("ref")] for n in ways[m.get("ref")].findall("nd") if n.get("ref") in nodes]
                                         for m in relation.findall("member")
                                         if m.get("type") == "way" and m.get("role") == role and m.get("ref") in ways])
                        for role in ("outer", "inner"))
        for index, ring in enumerate(outer):
            suffix = "" if index == 0 else f"#{index + 1}"
            # An inner ring may touch the outer one, so most of its points decide where it lies.
            holes = [hole for hole in inner if sum(contains(ring, p) for p in hole) * 2 > len(hole)]
            features.append(_feature(f"relation/{relation.get('id')}{suffix}", kind, tags, ring, True, holes))
    # An author's route is the whole route of its hole: the map's ways for that hole would be joined to it.
    authored = config.get("author_routes_lonlat", {})
    features = [feature for feature in features if feature["properties"]["kind"] != "hole"
                or feature["properties"].get("ref") not in authored]
    for number, coords in authored.items():
        features.append(_feature(f"author/hole/{number}", "hole", {"ref": number}, coords, False))
        routes[number] = [f"author/hole/{number}"]
    if config.get("trial_feature_ids"):
        allowed = set(config["trial_feature_ids"])
        features = [feature for feature in features if feature["id"] in allowed or
                    feature["properties"]["kind"] in ("course_boundary", "hole")]
    review = {str(i): routes[str(i)] for i in config.get("source_holes", range(1, config["hole_count"] + 1))
              if len(routes[str(i)]) != 1}
    return {"type": "FeatureCollection", "attribution": "© OpenStreetMap contributors, ODbL 1.0",
            "license": "https://www.openstreetmap.org/copyright", "features": features}, review


def aerial_request(config):
    """The aerial image URL and its georeference: north-up, covering the site's sample bounds."""
    aerial = config["aerial"]
    west, south, east, north = config["sample_bounds_m"]
    half = config["spacing_m"] / 2
    bounds = [west - half, south - half, east + half, north + half]
    pixels = min(AERIAL_MAX_PIXELS, math.ceil((bounds[2] - bounds[0]) / aerial["pixel_m"]))
    epsg = config["crs"].split(":")[-1]
    query = urlencode({"bbox": ",".join(f"{v:.1f}" for v in bounds), "bboxSR": epsg, "imageSR": epsg,
                       "size": f"{pixels},{pixels}", "format": "jpg", "f": "image"})
    return f"{aerial['service']}?{query}", {"bounds_m": bounds, "size": [pixels, pixels], "crs": config["crs"],
                                           "source": aerial["source"], "license": aerial["license"]}


def erode(valid, samples):
    """valid with every cell within samples (4-neighbour steps) of an invalid one cleared; the array's own border is
    not an edge."""
    valid = valid.copy()
    for _ in range(samples):
        inner = valid.copy()
        inner[1:, :] &= valid[:-1, :]
        inner[:-1, :] &= valid[1:, :]
        inner[:, 1:] &= valid[:, :-1]
        inner[:, :-1] &= valid[:, 1:]
        valid = inner
    return valid


def join_tiles(sources, stage):
    """One raster of several elevation tiles: each without its samples next to missing data, joined in a VRT so the
    later bilinear warp reads across the joins. A single tile is used as it is."""
    if len(sources) == 1:
        return sources[0]
    trimmed = []
    for index, source in enumerate(sources):
        raster = gdal.Open(source)
        band = raster.GetRasterBand(1)
        nodata = band.GetNoDataValue()
        if nodata is None:
            nodata = -999999.0
        samples = band.ReadAsArray().astype(np.float32)
        kept = erode(band.GetMaskBand().ReadAsArray() > 0, EDGE_TRIM_SAMPLES)
        path = stage / f"tile_{index}.tif"
        target = gdal.GetDriverByName("GTiff").Create(str(path), raster.RasterXSize, raster.RasterYSize, 1, gdal.GDT_Float32,
                                                      ["COMPRESS=DEFLATE", "TILED=YES"])
        target.SetGeoTransform(raster.GetGeoTransform())
        target.SetProjection(raster.GetProjection())
        out = target.GetRasterBand(1)
        out.SetNoDataValue(nodata)
        if band.GetScale() not in (None, 1.0) or band.GetOffset() not in (None, 0.0):
            out.SetScale(band.GetScale() or 1.0)
            out.SetOffset(band.GetOffset() or 0.0)
        out.WriteArray(np.where(kept, samples, np.float32(nodata)))
        target.FlushCache()
        target = None
        trimmed.append(str(path))
    joined = stage / "tiles.vrt"
    gdal.BuildVRT(str(joined), trimmed).FlushCache()
    return str(joined)


def hole_heights(layout, ground, origin):
    """Ground above sea level at each hole's tees and cup, from the prepared survey."""
    def above_sea(point):
        height = ground.height(*point)
        return None if height is None else round(height + origin[2], 2)
    return [{"number": h["number"], "tees_m": {name: above_sea(p) for name, p in h["tees_m"].items()},
             "cup_m": above_sea(h["cup_m"])} for h in layout["holes"] if "cup_m" in h]


def load_recipe(site_path):
    """The site recipe, with the settings of the one it extends where it has none; null drops one."""
    recipe = course_corrections.load_json(site_path)
    base = recipe.pop("extends", None)
    if base:
        recipe = {**load_recipe(site_path.parent / base), **recipe}
    return {key: value for key, value in recipe.items() if value is not None}


def recipe_record(site_path, config):
    """The recipe as used, with the corrections file resolved, for tools that only see the source folder."""
    record = dict(config)
    if config.get("corrections"):
        record["corrections"] = str((site_path.parent / config["corrections"]).resolve())
    return record


def edit_files(site_path, config):
    """The recipe's local map edits (osm_edits, one folder or a list), in the order they are applied."""
    folders = config.get("osm_edits") or []
    edits = []
    for edits_folder in (site_path.parent / name for name in ([folders] if isinstance(folders, str) else folders)):
        found = sorted(edits_folder.glob("*.osc"))
        if not found:
            raise ValueError(f"The recipe's osm_edits folder {edits_folder} holds no .osc files.")
        edits += found
    return edits


def map_data(site_path, config, folder):
    """The cached map extract, with the recipe's local edits applied over it when it names any.

    The edits are written to source-edited.osm beside the extract, which stays as fetched: move source.osm aside to
    fetch the map again (after the edits are uploaded, drop osm_edits from the recipe)."""
    xml = folder / "source.osm"
    cache(config["osm_url"], xml)
    edits = edit_files(site_path, config)
    if not edits:
        return xml, []
    edited = folder / "source-edited.osm"
    apply_osm_changes.write(xml, edits, edited)
    return edited, [path.name for path in edits]


def build(site_path, config, folder):
    course_validate.require_valid(course_validate.recipe_problems(config),
                                  course_validate.edit_problems(edit_files(site_path, config)))
    folder.mkdir(parents=True, exist_ok=True)
    dem_urls = config.get("elevation_urls") or [config["elevation_url"]]
    terrain_sources = []
    for url in dem_urls:
        dem = folder / url.rsplit("/", 1)[-1]
        cache(url, dem)
        if dem.suffix.lower() == ".zip":
            with ZipFile(dem) as archive:
                tiffs = [name for name in archive.namelist() if name.lower().endswith((".tif", ".tiff"))]
            if len(tiffs) != 1:
                raise ValueError(f"{dem.name} must contain exactly one terrain GeoTIFF.")
            terrain_sources.append(f"/vsizip/{dem.resolve().as_posix()}/{tiffs[0]}")
        else:
            terrain_sources.append(str(dem))
    xml, edits = map_data(site_path, config, folder)
    if config.get("aerial"):
        url, georeference = aerial_request(config)
        sidecar = folder / "aerial.json"
        # A cached image taken for other bounds or size would be placed wrongly; fetch it again.
        if not sidecar.is_file() or course_corrections.load_json(sidecar) != georeference:
            (folder / "aerial.jpg").unlink(missing_ok=True)
        cache(url, folder / "aerial.jpg")
        (folder / "aerial.json").write_text(json.dumps(georeference, indent=2), encoding="utf-8")
    features, review = layout(xml, config)
    course_validate.require_valid(course_validate.map_problems(features))
    # The joined tiles get their own scratch folder: everything left in stage moves into the source folder.
    with TemporaryDirectory(dir=folder) as workspace, TemporaryDirectory(dir=folder) as scratch:
        stage = Path(workspace)
        west, south, east, north = config["sample_bounds_m"]
        spacing = config["spacing_m"]
        half = spacing / 2
        raster = gdal.Warp(str(stage / "ground.tif"), join_tiles(terrain_sources, Path(scratch)), dstSRS=config["crs"],
                           outputBounds=(west-half, south-half, east+half, north+half),
                           xRes=spacing, yRes=spacing, resampleAlg="bilinear", dstNodata=-999999)
        raster.FlushCache()
        raster = None
        surroundings = config.get("backdrop") or config.get("ocean")
        if config.get("ocean") and not config.get("backdrop"):
            raise ValueError("An ocean needs a backdrop block: its coast is traced over the backdrop grid.")
        checks = {}
        if surroundings:
            checks["survey"] = backdrop.column_steps(GroundGrid.open(stage / "ground.tif", config["origin_m"]).samples)
        if config.get("ocean"):
            # The sea's bed, before anything reads the survey: the grid, the layout's slopes and the backdrop.
            checks["survey"]["sea"] = backdrop.carve_survey(stage / "ground.tif", config["ocean"])
        if config.get("practice_ground"):
            # The practice green and tee, levelled before anything reads their heights or slopes.
            levelled = ground_levelled(stage / "ground.tif", config["origin_m"], practice_range.levelled_ground(config, features))
            (stage / "levelled.json").write_text(json.dumps(levelled, indent=2), encoding="utf-8")
        prepare(stage / "ground.tif", stage / GRID_FILE, config["origin_m"])
        ground = GroundGrid.open(stage / "ground.tif", config["origin_m"])
        recipe = recipe_record(site_path, config)
        result = (practice_range.make_layout(config, features, ground.slope) if config.get("practice_range") else
                  make_layout(config, features, ground.slope, course_corrections.read(recipe)))
        # Information for the round setup's Course information: the median ground inside the boundary.
        result["elevation_m"] = ground.elevation_inside(result["boundary_m"], config["origin_m"]) if result["boundary_m"] else None
        if surroundings:
            checks["holes"] = hole_heights(result, ground, config["origin_m"])
            backdrop.prepare_backdrop(config, folder, stage, result, cache, checks)
        (stage / "source.geojson").write_text(json.dumps(features), encoding="utf-8")
        (stage / "source_layout.json").write_text(json.dumps(result), encoding="utf-8")
        (stage / "route_review.json").write_text(json.dumps(review, indent=2), encoding="utf-8")
        (stage / "recipe.json").write_text(json.dumps(recipe, indent=2), encoding="utf-8")
        for path in stage.iterdir():
            path.replace(folder / path.name)
    flagged = [h["number"] for h in result["holes"] if h["review"]]
    print(f'{len(features["features"])} features, {len(result["regions"])} surfaces, {len(result["water"])} lakes. '
          f'Holes with review notes: {flagged}. Joined split routes: {list(review)}')
    if edits:
        print(f"Local map edits applied: {', '.join(edits)}")
    for estimate, mapped in result.get("mapped_estimates", {}).items():
        print(f"{estimate} is now mapped as {mapped} and was left out: delete it from the corrections' features.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("site", type=Path)
    parser.add_argument("cache", type=Path, help="Dedicated source folder for this site")
    args = parser.parse_args()
    gdal.UseExceptions()
    site = args.site.resolve()
    build(site, load_recipe(site), args.cache)
