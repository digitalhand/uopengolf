# SPDX-License-Identifier: MIT
"""The land and sea around a course: a coarse elevation grid out to the horizon, a carved seabed and the coastline.

prepare_course_site.py calls this when the site recipe has a "backdrop" or an "ocean" block:

    "ocean": {"sea_level_m": 0.0, "shore_slope": 0.0667, "max_depth_m": 40.0, "zone_m": 4096, "inland_m": 800}
    "backdrop": {"elevation_urls": [...], "half_size_m": 20000, "spacing_m": 30, "feather_m": 300}

- The course survey's sea, and the coarse grid's, are carved into a seabed: open sea (ground at most SEA_TOLERANCE_M
  above sea level and joined to the grid's edge) falls shore_slope metres per metre from the nearest land, down to
  max_depth_m. Survey grids record the sea surface, not its bed, so the bed is an estimate.
- The coarse grid (backdrop_east_south.oge, OGE1 like the survey's grid, heights from the course origin) takes the
  survey's heights where the survey reaches, and is corrected toward them for feather_m beyond it, so the far ground
  meets the survey without a step.
- shore_east_south.json holds the water zone the ocean is drawn in, the land inside it as one outline (the ocean's
  "island"), sea level and the direction the swell runs ashore. Points are course metres east and south, as
  ground_east_south.oge's.
- elevation_check.json compares the survey with the coarse grid over open ground, an independent check of its heights.
"""
import json
import math
import struct
from pathlib import Path

import numpy as np
from osgeo import gdal, ogr, osr

SEA_TOLERANCE_M = 0.25   # Ground this close above sea level and joined to open sea is sea: survey sea reads 0.0.
SHORE_DEPTH_MIN_M = 0.05  # The shallowest carved sea, so no sea cell sits at the water's surface.
ZONE_INSET_M = 2.0       # The ocean's island stays this far inside its water zone (the plugin's mesh needs it inside).
LAND_SIMPLIFY_M = 3.0    # The coastline's tolerance: about two survey samples.
LAND_SPACING_M = 3.0     # Spacing of the raster the coastline is traced from.
CHECK_MIN_ABOVE_SEA_M = 2.0  # The elevation check leaves out the shore, where the grids carve differently.


def write_grid(path, samples, first_x, first_y, spacing):
    """An OGE1 grid: rows run north to south; first_x, first_y is the north-west sample in course metres east, south."""
    rows, cols = samples.shape
    with open(path, "wb") as stream:
        stream.write(struct.pack("<4siiddd", b"OGE1", cols, rows, first_x, first_y, spacing))
        stream.write(np.ascontiguousarray(samples, dtype="<f4").tobytes())


def read_grid(path):
    """(samples, first_x, first_y, spacing) of an OGE1 grid."""
    data = Path(path).read_bytes()
    magic, cols, rows, first_x, first_y, spacing = struct.unpack_from("<4siiddd", data)
    if magic != b"OGE1":
        raise ValueError(f"{path} is not an OGE1 grid")
    samples = np.frombuffer(data, dtype="<f4", offset=struct.calcsize("<4siiddd")).reshape(rows, cols)
    return samples.astype(np.float64), first_x, first_y, spacing


def _spread(found, low, axis):
    """Every run of low cells along axis that holds a found cell, found entirely."""
    moved = np.moveaxis(low, axis, -1)
    hit = np.moveaxis(found, axis, -1)
    lines, length = moved.shape
    run = np.cumsum(~moved, axis=1) + np.arange(lines)[:, None] * (length + 1)
    reached = np.zeros(run.max() + 1, dtype=bool)
    reached[run[hit & moved]] = True
    return np.moveaxis(moved & reached[run], -1, axis)


def open_sea(heights, sea_level, tolerance=SEA_TOLERANCE_M):
    """Cells at most tolerance above sea level that join the grid's edge through such cells: inland hollows stay land."""
    low = np.nan_to_num(heights, nan=np.inf) <= sea_level + tolerance
    sea = np.zeros_like(low)
    sea[0, :], sea[-1, :], sea[:, 0], sea[:, -1] = low[0, :], low[-1, :], low[:, 0], low[:, -1]
    while True:
        grown = _spread(_spread(sea, low, 1), low, 0)
        if np.array_equal(grown, sea):
            return sea
        sea = grown


def distance_to(mask, spacing):
    """Metres from each cell's centre to the nearest True cell's centre (0 on them); infinite when there is none."""
    if not mask.any():
        return np.full(mask.shape, np.inf)
    rows, cols = mask.shape
    driver = gdal.GetDriverByName("MEM")
    source = driver.Create("", cols, rows, 1, gdal.GDT_Byte)
    source.SetGeoTransform((0, spacing, 0, 0, 0, -spacing))
    source.GetRasterBand(1).WriteArray(mask.astype(np.uint8))
    target = driver.Create("", cols, rows, 1, gdal.GDT_Float32)
    target.SetGeoTransform((0, spacing, 0, 0, 0, -spacing))
    gdal.ComputeProximity(source.GetRasterBand(1), target.GetRasterBand(1), ["VALUES=1", "DISTUNITS=GEO"])
    return target.GetRasterBand(1).ReadAsArray().astype(np.float64)


def carve(heights, spacing, sea_level, slope, max_depth):
    """heights (absolute metres) with open sea carved into a seabed, and the sea mask."""
    sea = open_sea(heights, sea_level)
    if not sea.any():
        return heights.copy(), sea
    depth = np.clip(slope * distance_to(~sea, spacing), SHORE_DEPTH_MIN_M, max_depth)
    return np.where(sea, sea_level - depth, heights), sea


def feather(coarse, survey, spacing, feather_m):
    """The coarse grid with the survey's heights where the survey has them (survey NaN elsewhere), and outside it
    corrected by the nearest difference at the survey's edge, fading to none feather_m away."""
    inside = ~np.isnan(survey)
    if not inside.any():
        return coarse.copy()
    difference = np.where(inside, survey - coarse, np.nan)
    rows, cols = coarse.shape
    driver = gdal.GetDriverByName("MEM")
    raster = driver.Create("", cols, rows, 1, gdal.GDT_Float32)
    band = raster.GetRasterBand(1)
    band.SetNoDataValue(-1e30)
    band.WriteArray(np.where(inside, difference, -1e30).astype(np.float32))
    gdal.FillNodata(band, None, max(2.0, feather_m / spacing + 2.0), 0)
    extended = band.ReadAsArray().astype(np.float64)
    extended[extended < -1e29] = 0.0
    weight = np.clip(1.0 - distance_to(inside, spacing) / feather_m, 0.0, 1.0)
    return np.where(inside, survey, coarse + extended * weight)


def inside_outlines(x, y, outlines):
    """Mask of the points (arrays of course metres east, north) inside any outline (even-odd)."""
    result = np.zeros(np.shape(x), dtype=bool)
    for outline in outlines:
        inside = np.zeros(np.shape(x), dtype=bool)
        for (x0, y0), (x1, y1) in zip(outline, outline[1:] + outline[:1]):
            if y0 == y1:
                continue
            crosses = (y0 > y) != (y1 > y)
            inside ^= crosses & (x < x0 + (y - y0) * (x1 - x0) / (y1 - y0))
        result |= inside
    return result


def compare(survey, coarse, land, open_ground=None):
    """Coarse minus survey over land (and over open ground when given): count, median, NMAD and RMSE in metres."""
    def stats(mask):
        difference = (coarse - survey)[mask & ~np.isnan(survey) & ~np.isnan(coarse)]
        if difference.size == 0:
            return {"cells": 0}
        median = float(np.median(difference))
        return {"cells": int(difference.size), "median_m": round(median, 2),
                "nmad_m": round(float(1.4826 * np.median(np.abs(difference - median))), 2),
                "rmse_m": round(float(np.sqrt(np.mean(difference ** 2))), 2)}
    result = {"land": stats(land)}
    if open_ground is not None:
        result["open_ground"] = stats(land & open_ground)
    return result


def shore_point(heights, sea, first_x, first_y, spacing, toward):
    """The land cell beside open sea nearest toward (course metres east, south), and the unit vector to the sea from
    toward."""
    beside = np.zeros_like(sea)
    beside[1:, :] |= sea[:-1, :]
    beside[:-1, :] |= sea[1:, :]
    beside[:, 1:] |= sea[:, :-1]
    beside[:, :-1] |= sea[:, 1:]
    shore = beside & ~sea & ~np.isnan(heights)
    if not shore.any():
        return None, None
    rows, cols = np.nonzero(shore)
    x = first_x + cols * spacing
    y = first_y + rows * spacing
    nearest = int(np.argmin((x - toward[0]) ** 2 + (y - toward[1]) ** 2))
    point = np.array([x[nearest], y[nearest]])
    direction = point - np.asarray(toward, dtype=float)
    return point, direction / max(np.linalg.norm(direction), 1e-9)


def ocean_zone(point, seaward, size_m, inland_m):
    """An axis-aligned square of side size_m reaching inland_m inland of point along -seaward, the rest out to sea."""
    centre = np.asarray(point, dtype=float) + np.asarray(seaward, dtype=float) * (size_m / 2.0 - inland_m)
    return centre - size_m / 2.0, centre + size_m / 2.0


def land_outline(heights, first_x, first_y, spacing, sea_level, zone_min, zone_max, simplify_m=LAND_SIMPLIFY_M):
    """The largest piece of land (above sea level) inside the zone, inset ZONE_INSET_M from its sides, as one simple
    outline of course metres east, south without a repeated last point; None when the zone holds no land."""
    rows, cols = heights.shape
    driver = gdal.GetDriverByName("MEM")
    raster = driver.Create("", cols, rows, 1, gdal.GDT_Byte)
    # East-south rows run south, so a north-up raster with y flipped keeps the geometry's orientation consistent.
    raster.SetGeoTransform((first_x - spacing / 2, spacing, 0, -(first_y - spacing / 2), 0, -spacing))
    land = (np.nan_to_num(heights, nan=-np.inf) > sea_level).astype(np.uint8)
    band = raster.GetRasterBand(1)
    band.WriteArray(land)
    # GDAL 3.11 folded the vector "Memory" driver into "MEM"; the data source must outlive the layer.
    vectors = (ogr.GetDriverByName("MEM") or ogr.GetDriverByName("Memory")).CreateDataSource("")
    layer = vectors.CreateLayer("land", srs=None, geom_type=ogr.wkbPolygon)
    layer.CreateField(ogr.FieldDefn("land", ogr.OFTInteger))
    gdal.Polygonize(band, band, layer, 0, ["8CONNECTED=8"])
    box = ogr.CreateGeometryFromWkt(
        "POLYGON(({0} {1},{2} {1},{2} {3},{0} {3},{0} {1}))".format(
            zone_min[0] + ZONE_INSET_M, -(zone_max[1] - ZONE_INSET_M), zone_max[0] - ZONE_INSET_M,
            -(zone_min[1] + ZONE_INSET_M)))
    best = None
    for feature in layer:
        if feature.GetField("land") != 1:
            continue
        piece = feature.GetGeometryRef().Intersection(box)
        if piece is None or piece.IsEmpty():
            continue
        parts = [piece.GetGeometryRef(i) for i in range(piece.GetGeometryCount())] \
            if piece.GetGeometryType() in (ogr.wkbMultiPolygon, ogr.wkbGeometryCollection) else [piece]
        for part in parts:
            if part.GetGeometryType() == ogr.wkbPolygon and (best is None or part.GetArea() > best.GetArea()):
                best = part.Clone()
    if best is None:
        return None
    ring = best.SimplifyPreserveTopology(simplify_m).GetGeometryRef(0)
    points = [(round(ring.GetX(i), 2), round(-ring.GetY(i), 2)) for i in range(ring.GetPointCount())]
    if len(points) > 1 and points[0] == points[-1]:
        points.pop()
    return points


def warp_to(source, crs, bounds, spacing, resample, nodata=-999999.0):
    """source warped onto a north-up grid of spacing over bounds (west, south, east, north), NaN where it has no data."""
    raster = gdal.Warp("", source, format="MEM", dstSRS=crs, outputBounds=bounds, xRes=spacing, yRes=spacing,
                       resampleAlg=resample, dstNodata=nodata)
    samples = raster.GetRasterBand(1).ReadAsArray().astype(np.float64)
    samples[samples == nodata] = np.nan
    return samples


def column_steps(samples):
    """The grid's typical step between neighbouring columns and its worst column: a join between survey tiles shows as
    one column far above the typical step."""
    steps = np.nanmean(np.abs(np.diff(samples, axis=1)), axis=0)
    median = float(np.nanmedian(steps))
    worst = int(np.nanargmax(steps))
    return {"median_step_m": round(median, 3), "worst_step_m": round(float(steps[worst]), 3),
            "worst_column": worst, "worst_ratio": round(float(steps[worst]) / max(median, 1e-9), 2)}


def carve_survey(ground_tif, ocean):
    """Carve the open sea of a prepared survey GeoTIFF in place. Returns the sea's cell count and the median height
    the survey recorded there (its sea surface: 0 when its datum is sea level)."""
    raster = gdal.Open(str(ground_tif), gdal.GA_Update)
    band = raster.GetRasterBand(1)
    nodata = band.GetNoDataValue()
    samples = band.ReadAsArray().astype(np.float64)
    if nodata is not None:
        samples[samples == nodata] = np.nan
    spacing = raster.GetGeoTransform()[1]
    carved, sea = carve(samples, spacing, ocean.get("sea_level_m", 0.0), ocean.get("shore_slope", 1 / 15),
                        ocean.get("max_depth_m", 40.0))
    band.WriteArray(np.where(np.isnan(carved), nodata if nodata is not None else -999999.0, carved).astype(np.float32))
    band.FlushCache()
    raster = None
    return {"sea_cells": int(sea.sum()),
            "sea_surface_median_m": round(float(np.median(samples[sea])), 3) if sea.any() else None}


def footprint_inside(east, north, spacing, raster_path):
    """Mask of the cells (centres east x north) whose whole footprint lies inside the raster's extent."""
    raster = gdal.Open(str(raster_path))
    west, size, _, top, _, step = raster.GetGeoTransform()
    east_edge, bottom = west + size * raster.RasterXSize, top + step * raster.RasterYSize
    columns = (east - spacing / 2 >= west) & (east + spacing / 2 <= east_edge)
    rows = (north - spacing / 2 >= bottom) & (north + spacing / 2 <= top)
    return rows[:, None] & columns[None, :]


def prepare_backdrop(config, folder, stage, layout, fetch, checks=None):
    """Write backdrop_east_south.oge, shore_east_south.json and elevation_check.json into stage.

    folder caches the coarse tiles (fetch(url, path) downloads one); stage holds the carved survey, ground.tif; layout
    is the prepared course layout (local metres east, north), for the course's centre and open ground. checks holds
    what the survey's preparation measured, recorded with the rest.
    """
    origin = config["origin_m"]
    ocean = config.get("ocean") or {}
    backdrop = config.get("backdrop") or {}
    sea_level = ocean.get("sea_level_m", 0.0)
    crs = config["crs"]
    spacing = backdrop.get("spacing_m", 30.0)
    half = backdrop.get("half_size_m", 20000.0)
    count = math.ceil(half / spacing)
    bounds = (origin[0] - (count + 0.5) * spacing, origin[1] - (count + 0.5) * spacing,
              origin[0] + (count + 0.5) * spacing, origin[1] + (count + 0.5) * spacing)
    sources = []
    for url in backdrop["elevation_urls"]:
        path = folder / url.rsplit("/", 1)[-1]
        fetch(url, path)
        sources.append(str(path))
    coarse = warp_to(gdal.BuildVRT("", sources), crs, bounds, spacing, "bilinear")
    coarse = np.nan_to_num(coarse, nan=sea_level)  # Tiles a provider leaves out are open ocean.
    if ocean:
        coarse, coarse_sea = carve(coarse, spacing, sea_level, ocean.get("shore_slope", 1 / 15), ocean.get("max_depth_m", 40.0))
    else:
        coarse_sea = np.zeros(coarse.shape, dtype=bool)
    survey_tif = stage / "ground.tif"
    survey = warp_to(str(survey_tif), crs, bounds, spacing, "average")
    first_x, first_y = bounds[0] + spacing / 2 - origin[0], -(bounds[3] - spacing / 2 - origin[1])
    rows, cols = coarse.shape
    east = origin[0] + first_x + np.arange(cols) * spacing
    north = origin[1] - first_y - np.arange(rows) * spacing
    # Cells the survey only partly covers take the coarse grid's height; the feather joins them.
    survey[~footprint_inside(east, north, spacing, survey_tif)] = np.nan
    grid_x, grid_y = np.meshgrid(east - origin[0], north - origin[1])
    open_ground = inside_outlines(grid_x, grid_y, [r["outline_m"] for r in layout["regions"]
                                                   if r["surface"] in ("fairway", "green", "tee", "fringe")])
    check = dict(checks or {})
    check["coarse_minus_survey"] = compare(
        survey, coarse, (coarse > sea_level + CHECK_MIN_ABOVE_SEA_M) & (survey > sea_level + CHECK_MIN_ABOVE_SEA_M), open_ground)
    ground = feather(coarse, survey, spacing, backdrop.get("feather_m", 300.0))
    if ocean:
        # The feather must not lift carved sea to the surface, nor sink land under it.
        ground = np.where(coarse_sea & np.isnan(survey), np.minimum(ground, sea_level - SHORE_DEPTH_MIN_M), ground)
    write_grid(stage / "backdrop_east_south.oge", ground - origin[2], first_x, first_y, spacing)
    check["coarse_grid"] = {"spacing_m": spacing, "half_size_m": round((count + 0.5) * spacing, 1),
                            "highest_m": round(float(np.nanmax(ground)), 1)}
    if ocean:
        shore = shore_record(config, stage, ground, first_x, first_y, spacing, layout)
        (stage / "shore_east_south.json").write_text(json.dumps(shore, indent=2), encoding="utf-8")
        check["shore"] = {"nearest_m": shore["shore_point_m"], "distance_from_course_m": shore["distance_from_course_m"],
                          "outline_points": len(shore["land_m"])}
    (stage / "elevation_check.json").write_text(json.dumps(check, indent=2), encoding="utf-8")
    return check


def course_centre(layout):
    """Middle of the course boundary (or of every region) in course metres east, south."""
    points = layout.get("boundary_m") or [p for r in layout["regions"] for p in r["outline_m"]]
    xs, ys = zip(*points)
    return np.array([(min(xs) + max(xs)) / 2, -(min(ys) + max(ys)) / 2])


def shore_record(config, stage, ground, first_x, first_y, spacing, layout):
    """The ocean's zone and island, traced from the carved survey where it reaches and the coarse grid elsewhere."""
    origin = config["origin_m"]
    ocean = config["ocean"]
    sea_level = ocean.get("sea_level_m", 0.0)
    sea = ground < sea_level - SHORE_DEPTH_MIN_M / 2
    centre = course_centre(layout)
    point, seaward = shore_point(ground, sea, first_x, first_y, spacing, centre)
    if point is None:
        raise ValueError("The ocean block needs open sea inside the backdrop grid")
    size = float(ocean.get("zone_m", 4096.0))
    zone_min, zone_max = ocean_zone(point, seaward, size, float(ocean.get("inland_m", 800.0)))
    # Heights on a fine raster over the zone: the carved survey where it reaches, the coarse grid elsewhere.
    west, east = origin[0] + zone_min[0], origin[0] + zone_max[0]
    south, north = origin[1] - zone_max[1], origin[1] - zone_min[1]
    fine_bounds = (west, south, east, north)
    coarse_raster = gdal.GetDriverByName("MEM").Create("", ground.shape[1], ground.shape[0], 1, gdal.GDT_Float32)
    coarse_raster.SetGeoTransform((origin[0] + first_x - spacing / 2, spacing, 0, origin[1] - first_y + spacing / 2, 0, -spacing))
    reference = osr.SpatialReference()
    reference.SetFromUserInput(config["crs"])
    coarse_raster.SetProjection(reference.ExportToWkt())
    coarse_raster.GetRasterBand(1).WriteArray(ground.astype(np.float32))
    fine = warp_to(coarse_raster, config["crs"], fine_bounds, LAND_SPACING_M, "bilinear")
    survey = warp_to(str(stage / "ground.tif"), config["crs"], fine_bounds, LAND_SPACING_M, "bilinear")
    fine = np.where(np.isnan(survey), fine, survey)
    fine_first = (zone_min[0] + LAND_SPACING_M / 2, zone_min[1] + LAND_SPACING_M / 2)
    land = land_outline(fine, fine_first[0], fine_first[1], LAND_SPACING_M, sea_level, zone_min, zone_max)
    if not land:
        raise ValueError("The ocean's zone holds no land; check the shore and the zone size")
    toward = -seaward
    return {"sea_level_m": sea_level - origin[2], "zone_min_m": [round(v, 2) for v in zone_min],
            "zone_max_m": [round(v, 2) for v in zone_max], "land_m": land,
            "shore_point_m": [round(float(v), 1) for v in point],
            "distance_from_course_m": round(float(np.linalg.norm(point - centre)), 1),
            "swell_toward_deg": round(math.degrees(math.atan2(toward[1], toward[0])), 1)}
