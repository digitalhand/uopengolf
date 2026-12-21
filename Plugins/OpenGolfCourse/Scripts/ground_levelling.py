# SPDX-License-Identifier: MIT
"""Level a surface in a course's survey, such as a practice green the survey shows on a bank too steep to putt on.

The relief inside the outline is scaled down about its mean height until its median slope is the one asked for, so the
surface keeps its own fall and contours, only gentler. apron_m round it is levelled with it (a green's fringe), and
the ground meets the survey again blend_m farther out. Pure NumPy except ground_levelled, which changes a GeoTIFF.
"""
import numpy as np

from prepare_course_backdrop import inside_outlines


def _distance(x, y, outline):
    """Metres from each point (arrays of course metres) to the outline's edge; 0 inside it."""
    nearest = np.full(x.shape, np.inf)
    for (x0, y0), (x1, y1) in zip(outline, outline[1:] + outline[:1]):
        dx, dy = x1 - x0, y1 - y0
        length = dx * dx + dy * dy
        along = np.clip(((x - x0) * dx + (y - y0) * dy) / length, 0, 1) if length else 0.0
        nearest = np.minimum(nearest, np.hypot(x - x0 - along * dx, y - y0 - along * dy))
    return np.where(inside_outlines(x, y, [outline]), 0.0, nearest)


def _places(samples, first_x, first_y, spacing):
    rows, cols = samples.shape
    return np.meshgrid(first_x + np.arange(cols) * spacing, first_y - np.arange(rows) * spacing)


def median_slope(samples, spacing, inside):
    """The median rise over run of the samples under the mask."""
    toward_south, toward_east = np.gradient(samples, spacing)
    return float(np.median(np.hypot(toward_east, toward_south)[inside]))


def level(samples, first_x, first_y, spacing, outline, slope, apron_m, blend_m):
    """samples (rows north to south, first_x, first_y the north-west one, as GroundGrid) with outline levelled."""
    x, y = _places(samples, first_x, first_y, spacing)
    inside = inside_outlines(x, y, [outline])
    if not inside.any() or not np.isfinite(samples[inside]).all():
        raise ValueError("The surface to level lies outside the survey")
    natural = median_slope(samples, spacing, inside)
    if natural <= slope:
        return samples.copy()
    mean = samples[inside].mean()
    part = np.clip(1 - (_distance(x, y, outline) - apron_m) / blend_m, 0, 1)
    weight = part * part * (3 - 2 * part)  # Smooth at both ends: no crease where the blend starts or stops.
    return np.where(weight > 0, samples + weight * (slope / natural - 1) * (samples - mean), samples)


def ground_levelled(ground_tif, origin, surfaces):
    """Level surfaces ({"id", "outline_m", "slope", "apron_m", "blend_m"}) in a prepared survey GeoTIFF, in place and
    in order. Returns what changed: each one's median slope before and after and the most its ground moved."""
    from osgeo import gdal
    raster = gdal.Open(str(ground_tif), gdal.GA_Update)
    west, spacing, _, north, _, _ = raster.GetGeoTransform()
    band = raster.GetRasterBand(1)
    samples = band.ReadAsArray().astype(np.float64)
    nodata = band.GetNoDataValue()
    if nodata is not None:
        samples[samples == nodata] = np.nan
    first = west + spacing / 2 - origin[0], north - spacing / 2 - origin[1]
    report = []
    for surface in surfaces:
        levelled = level(samples, *first, spacing, surface["outline_m"], surface["slope"], surface["apron_m"], surface["blend_m"])
        inside = inside_outlines(*_places(samples, *first, spacing), [surface["outline_m"]])
        report.append({"id": surface["id"], "slope_before": round(median_slope(samples, spacing, inside), 4),
                       "slope_after": round(median_slope(levelled, spacing, inside), 4),
                       "most_moved_m": round(float(np.nanmax(np.abs(levelled - samples))), 2)})
        samples = levelled
    band.WriteArray(np.where(np.isnan(samples), -999999.0 if nodata is None else nodata, samples).astype(np.float32))
    band.FlushCache()
    return report
