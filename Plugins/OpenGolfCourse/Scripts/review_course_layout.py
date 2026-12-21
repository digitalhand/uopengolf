# SPDX-License-Identifier: MIT
"""Check a prepared course layout and draw each hole over the aerial image for review.

    python3 review_course_layout.py <source folder> [--holes 1 12]

Reads the source folder written by prepare_course_site.py, applies the author corrections named in its
recipe.json, and writes review/hole_NN.png and review/checks.json. A course without an aerial image (no "aerial"
block in its recipe) is drawn over shaded relief of its survey instead. A hole passes when every tee is on a tee
pad clear of the water, in bounds and nearly level, a pad made at a tee (not a mapped tee box) stands near the line of
play, the cup sits on its green away from the edge, and the mapped route is within five percent of the published
back-tee yardage.

A practice range (practice_range.py) has no holes: its images are range.png, the whole map, and range_tee.png, the tee
and the practice green. It passes when its tee stands on the range's tee and its cup on a practice green that a putt
stops on, away from the edge.
"""
import argparse
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import course_corrections
from course_layout import CUP_FALLBACK_EDGE_M, CUP_MAX_SLOPE, YARD_M, _line, _point, _polygon, route_length_m
from ground_grid import GroundGrid

TEE_MAX_SLOPE = 0.05
PAD_WATER_GAP_M = 1.0  # A tee pad closer than this to a lake reaches into its bank.
OFF_LINE_M = 20.0      # A tee pad made this far from the route stands off the line of play.
ROUTE_TOLERANCE = 0.05
MARGIN_M = 45
MAX_IMAGE_PX = 1100
LIGHT_AZIMUTH_DEG = 315  # Shaded relief is lit from the north-west, at 45 degrees, as maps usually are.
LIGHT_ALTITUDE_DEG = 45
RELIEF_MAX_SCALE = 4  # The survey's samples are metres apart: enlarge them so a hole's shapes can be read.
COLOURS = {"fairway": (120, 230, 120), "tee": (80, 220, 255), "fringe": (160, 245, 90), "green": (200, 255, 60),
           "bunker": (255, 225, 150), "rough": (70, 150, 70), "bare": (200, 120, 60), "native": (150, 110, 80),
           "water": (60, 140, 255), "boundary": (255, 255, 255), "route": (255, 230, 0), "cup": (255, 40, 40)}


def load(folder):
    recipe = json.loads((folder / "recipe.json").read_text(encoding="utf-8"))
    layout = json.loads((folder / "source_layout.json").read_text(encoding="utf-8"))
    return recipe, course_corrections.apply(layout, course_corrections.read(recipe))


def _inside(outline, point):
    return bool(outline) and _polygon(outline).Contains(_point(*point))


def surface_at(layout, point):
    """The surface the terrain draws at point: a later region is drawn over an earlier one."""
    return next((r["surface"] for r in reversed(layout["regions"]) if _inside(r["outline_m"], point)), "rough")


def hole_checks(layout, hole, ground):
    """Problems with one hole, in plain words; empty when it passes."""
    problems = list(n for n in hole.get("review", []) if n != course_corrections.AUTHOR_NOTE)
    if "cup_m" not in hole:
        return problems or ["hole has no cup"]
    water = [w["outline_m"] for w in layout["water"]]
    lakes = [_polygon(w) for w in water]
    play_line = _line(hole["routing_m"])
    authored = course_corrections.AUTHOR_NOTE in hole.get("review", [])
    for name, tee in hole["tees_m"].items():
        if (surface := surface_at(layout, tee)) != "tee":
            problems.append(f"{name} tee is on {surface}, not a tee pad")
        if layout["boundary_m"] and not _inside(layout["boundary_m"], tee):
            problems.append(f"{name} tee is out of bounds")
        if any(_inside(w, tee) for w in water):
            problems.append(f"{name} tee is in water")
        pad = next((r for r in layout["regions"] if r["surface"] == "tee" and _inside(r["outline_m"], tee)), None)
        if pad and any(_polygon(pad["outline_m"]).Distance(lake) < PAD_WATER_GAP_M for lake in lakes):
            problems.append(f"{name} tee pad reaches the water")
        # A pad made at the tee follows the route; one far from it is a guess. A mapped tee box is where the tee is,
        # and so is a tee on a hole the author corrected.
        if (pad and pad["id"].startswith("tee/") and not authored
                and (off := play_line.Distance(_point(*tee))) > OFF_LINE_M):
            problems.append(f"{name} tee {off:.0f} m off the line of play")
        slope = ground.slope(*tee)
        if slope >= TEE_MAX_SLOPE:
            problems.append(f"{name} tee slope {slope * 100:.1f} %")
    greens = [r["outline_m"] for r in layout["regions"] if r["surface"] == "green" and _inside(r["outline_m"], hole["cup_m"])]
    if not greens:
        problems.append("cup is not on a green")
    else:
        edge = _polygon(greens[0]).Boundary().Distance(_point(*hole["cup_m"]))
        slope = ground.slope(*hole["cup_m"])
        if edge < CUP_FALLBACK_EDGE_M or slope >= CUP_MAX_SLOPE * 1.5:
            problems.append(f"cup {edge:.1f} m from the green edge on {slope * 100:.1f} % slope")
    back = max(hole["published_yards"].values())
    measured = route_length_m(hole["routing_m"]) / YARD_M
    if abs(measured - back) > back * ROUTE_TOLERANCE:
        problems.append(f"mapped route {measured:.0f} yd against {back} yd published")
    return problems


def range_checks(layout, ground):
    """Problems with a practice range, in plain words; empty when it passes."""
    practice = layout["practice_range"]
    problems = list(practice.get("review", []))
    outlines = {part: next(r["outline_m"] for r in layout["regions"] if r["id"] == region_id)
                for part, region_id in practice["parts"].items()}
    if not _inside(outlines["tee"], practice["tee_m"]):
        problems.append(f"the tee is on {surface_at(layout, practice['tee_m'])}, not the range tee")
    cup, green = practice["cup_m"], _polygon(outlines["green"])
    if not _inside(outlines["green"], cup):
        problems.append("the cup is not on the practice green")
    elif (edge := green.Boundary().Distance(_point(*cup))) < CUP_FALLBACK_EDGE_M:
        problems.append(f"the cup is {edge:.1f} m from the green's edge")
    west, east, south, north = green.GetEnvelope()
    slopes = [ground.slope(x, y) for x in np.arange(west, east, 1.0) for y in np.arange(south, north, 1.0)
              if green.Contains(_point(x, y))]
    if slopes and (steep := float(np.median(slopes))) >= CUP_MAX_SLOPE:
        problems.append(f"the practice green slopes {steep * 100:.1f} %: a putt does not stop")
    return problems


def hillshade(ground, origin):
    """Shaded relief of the survey as an RGB image, with its georeference in the form of aerial.json: one pixel per
    sample, black where the survey has no ground."""
    rows, cols = ground.samples.shape
    toward_south, east = np.gradient(ground.samples, ground.spacing)
    azimuth, altitude = math.radians(LIGHT_AZIMUTH_DEG), math.radians(LIGHT_ALTITUDE_DEG)
    light = (math.sin(azimuth) * math.cos(altitude), math.cos(azimuth) * math.cos(altitude), math.sin(altitude))
    # The ground's normal is (-dz/dx east, -dz/dy north, 1); rows run north to south, so dz/dy north = -toward_south.
    shade = (-east * light[0] + toward_south * light[1] + light[2]) / np.sqrt(east ** 2 + toward_south ** 2 + 1)
    grey = np.where(np.isfinite(shade), 40 + 200 * np.clip(shade, 0, 1), 0).astype(np.uint8)
    west = origin[0] + ground.first_x - ground.spacing / 2
    north = origin[1] + ground.first_y + ground.spacing / 2
    bounds = [west, north - rows * ground.spacing, west + cols * ground.spacing, north]
    return Image.fromarray(grey).convert("RGB"), {"bounds_m": bounds, "size": [cols, rows]}


class Picture:
    """The aerial image cropped around one hole, drawing in local metres."""

    def __init__(self, aerial, georeference, origin, points, max_scale=1.0):
        self.aerial, self.origin = aerial, origin
        west, _south, east, north = georeference["bounds_m"]
        self.pixel_m = (east - west) / georeference["size"][0]
        self.west, self.north = west, north
        xs, ys = [p[0] for p in points], [p[1] for p in points]
        left, top = self.pixel(min(xs) - MARGIN_M, max(ys) + MARGIN_M)
        right, bottom = self.pixel(max(xs) + MARGIN_M, min(ys) - MARGIN_M)
        self.box = (int(left), int(top), int(right), int(bottom))
        self.scale = min(max_scale, MAX_IMAGE_PX / max(right - left, bottom - top))
        crop = aerial.crop(self.box)
        self.image = crop.resize((int(crop.width * self.scale), int(crop.height * self.scale)))
        self.draw = ImageDraw.Draw(self.image)
        self.font = ImageFont.load_default(15)

    def pixel(self, x, y):
        return ((x + self.origin[0] - self.west) / self.pixel_m, (self.north - (y + self.origin[1])) / self.pixel_m)

    def at(self, point):
        px, py = self.pixel(*point)
        return ((px - self.box[0]) * self.scale, (py - self.box[1]) * self.scale)

    def outline(self, points, colour, width=2):
        self.draw.line([self.at(p) for p in [*points, points[0]]], fill=colour, width=width)

    def mark(self, point, colour, label, radius=5):
        x, y = self.at(point)
        self.draw.ellipse((x - radius, y - radius, x + radius, y + radius), outline=(0, 0, 0), fill=colour, width=1)
        self.draw.text((x + radius + 2, y - 8), label, fill=colour, font=self.font, stroke_width=2, stroke_fill=(0, 0, 0))


def draw_hole(aerial, georeference, layout, hole, problems, path, max_scale=1.0):
    route = hole["routing_m"]
    points = route + list(hole.get("tees_m", {}).values()) + ([hole["cup_m"]] if "cup_m" in hole else [])
    picture = Picture(aerial, georeference, layout["origin_m"], points, max_scale)
    if layout["boundary_m"]:
        picture.outline(layout["boundary_m"], COLOURS["boundary"], 1)
    for region in layout["regions"]:
        picture.outline(region["outline_m"], COLOURS[region["surface"]])
    for water in layout["water"]:
        picture.outline(water["outline_m"], COLOURS["water"])
    picture.draw.line([picture.at(p) for p in route], fill=COLOURS["route"], width=2)
    for name, tee in hole.get("tees_m", {}).items():
        picture.mark(tee, COLOURS["tee"], name[0])
    if "cup_m" in hole:
        picture.mark(hole["cup_m"], COLOURS["cup"], "cup", 4)
    title = f"Hole {hole['number']} · par {hole['par']} · {max(hole['published_yards'].values())} yd"
    lines = [title] + (problems or ["no problems found"])
    for i, line in enumerate(lines):
        picture.draw.text((8, 8 + i * 19), line, fill=(255, 255, 255), font=picture.font, stroke_width=2, stroke_fill=(0, 0, 0))
    picture.image.save(path)


def draw_range(aerial, georeference, layout, problems, path, points, max_scale):
    practice = layout["practice_range"]
    picture = Picture(aerial, georeference, layout["origin_m"], points, max_scale)
    own = set(practice["own_regions"])
    for region in layout["regions"]:
        picture.outline(region["outline_m"], COLOURS[region["surface"]], 3 if region["id"] in own else 1)
    for water in layout["water"]:
        picture.outline(water["outline_m"], COLOURS["water"])
    picture.draw.line([picture.at(practice["tee_m"]), picture.at(practice["target_m"])], fill=COLOURS["route"], width=2)
    for yards in range(50, int(practice["length_m"] / YARD_M) + 1, 50):
        share = yards * YARD_M / practice["length_m"]
        picture.mark([a + (b - a) * share for a, b in zip(practice["tee_m"], practice["target_m"])], COLOURS["route"], f"{yards} yd", 3)
    picture.mark(practice["tee_m"], COLOURS["tee"], "ball")
    picture.mark(practice["cup_m"], COLOURS["cup"], "cup", 4)
    for i, line in enumerate([layout["name"]] + (problems or ["no problems found"])):
        picture.draw.text((8, 8 + i * 19), line, fill=(255, 255, 255), font=picture.font, stroke_width=2, stroke_fill=(0, 0, 0))
    picture.image.save(path)


def review_range(aerial, georeference, layout, ground, out, max_scale):
    practice = layout["practice_range"]
    problems = range_checks(layout, ground)
    outlines = {r["id"]: r["outline_m"] for r in layout["regions"]}
    near = [p for part in ("tee", "green") for p in outlines[practice["parts"][part]]]
    draw_range(aerial, georeference, layout, problems, out / "range.png", layout["boundary_m"], max_scale)
    draw_range(aerial, georeference, layout, problems, out / "range_tee.png", near, max_scale * 3)
    (out / "checks.json").write_text(json.dumps({"range": problems}, indent=2), encoding="utf-8")
    print(f"Reviewed the range; problems: {problems or 'none'}. Images in {out}")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path)
    parser.add_argument("--holes", type=int, nargs="*")
    args = parser.parse_args()
    recipe, layout = load(args.source)
    ground = GroundGrid.open(args.source / "ground.tif", recipe["origin_m"])
    if (args.source / "aerial.jpg").is_file():
        aerial = Image.open(args.source / "aerial.jpg").convert("RGB")
        georeference = json.loads((args.source / "aerial.json").read_text(encoding="utf-8"))
        max_scale = 1.0
    else:
        aerial, georeference = hillshade(ground, recipe["origin_m"])
        max_scale = RELIEF_MAX_SCALE
    out = args.source / "review"
    out.mkdir(exist_ok=True)
    if layout.get("practice_range"):
        review_range(aerial, georeference, layout, ground, out, max_scale)
        return
    report = {}
    for hole in layout["holes"]:
        if args.holes and hole["number"] not in args.holes:
            continue
        problems = hole_checks(layout, hole, ground)
        report[str(hole["number"])] = problems
        if len(hole["routing_m"]) >= 2:
            draw_hole(aerial, georeference, layout, hole, problems, out / f"hole_{hole['number']:02d}.png", max_scale)
    for set_name in layout["holes"][0]["published_yards"]:
        total = sum(h["published_yards"][set_name] for h in layout["holes"])
        report.setdefault("_totals", {})[set_name] = total
    (out / "checks.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    failing = [n for n, p in report.items() if not n.startswith("_") and p]
    print(f"Reviewed {len(report) - 1} holes; holes with problems: {failing or 'none'}. Images in {out}")


if __name__ == "__main__":
    main()
