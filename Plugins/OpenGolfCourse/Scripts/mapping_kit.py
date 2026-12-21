# SPDX-License-Identifier: MIT
"""Write a course's OpenStreetMap mapping kit: a helper layer for iD and, on request, a per-hole checklist.

    python mapping_kit.py <prepared source folder> <out folder> [--checklist]

The source folder is the prepared site (Saved/CourseDesign/<Course>): its recipe.json, source_layout.json,
review/checks.json when present, and the corrections the recipe names. The out folder is the course's committed
mapping folder, Assets/Data/CourseDesign/<Course>/mapping. Run it with the GIS Python (it needs GDAL's osr).

- helpers.geojson: each hole's line of play, its tees and cup where the game puts them now, and the author's estimated
  surfaces (corrections features), for iD's Custom Map Data panel. It is a guide for finding each hole, never traced
  or uploaded. Written every run.
- mapping_checklist.md: what to draw and how to tag it, and one section per hole with iD links over Esri World Imagery
  and its review notes. Written only with --checklist, because authors add their own per-hole notes to it.

Each mapping session in iD is saved as an osmChange file into <out folder>/edits (hole_01.osc, ...), which
prepare_course_site.py applies through the recipe's osm_edits (Docs/CourseDesign/course_designer.md,
Map holes in iD as local edits).
"""
import argparse
import json
from pathlib import Path

import course_corrections

PROJECT = Path(__file__).resolve().parents[3]
HELPERS = "helpers.geojson"
CHECKLIST = "mapping_checklist.md"


def helpers(layout, corrections, lonlat):
    """The helper layer as a GeoJSON FeatureCollection; lonlat turns a local [x, y] in metres into [lon, lat]."""
    features = []

    def add(name, kind, coordinates):
        features.append({"type": "Feature", "properties": {"name": name}, "geometry": {"type": kind, "coordinates": coordinates}})

    for hole in layout["holes"]:
        n = hole["number"]
        route = hole.get("routing_m") or []
        if len(route) >= 2:
            add(f"H{n} line of play", "LineString", [lonlat(p) for p in route])
        for name, tee in hole.get("tees_m", {}).items():
            add(f"H{n} {name} (now)", "Point", lonlat(tee))
        if "cup_m" in hole:
            add(f"H{n} cup", "Point", lonlat(hole["cup_m"]))
    for fid, feature in ((corrections or {}).get("features") or {}).items():
        ring = [lonlat(p) for p in feature["outline_m"]]
        add(f"estimate, do not trace: {fid}", "Polygon", [ring + ring[:1]])
    return {"type": "FeatureCollection", "features": features}


def shown_path(path):
    """path relative to the project when it lies inside it, so a committed checklist names no one's home folder."""
    path = Path(path).resolve()
    try:
        return path.relative_to(PROJECT).as_posix()
    except ValueError:
        return path.as_posix()


def id_link(lonlat_point, zoom):
    lon, lat = lonlat_point
    return f"https://www.openstreetmap.org/edit?editor=id#map={zoom}.00/{lat}/{lon}&background=EsriWorldImagery"


def checklist(title, layout, checks, helper_path, lonlat):
    rows = []
    for hole in layout["holes"]:
        n = hole["number"]
        route = hole["routing_m"]
        middle = [(route[0][0] + route[-1][0]) / 2, (route[0][1] + route[-1][1]) / 2]
        zoom = 19 if hole["par"] == 3 else 18
        yards = max(hole["published_yards"].values()) if hole.get("published_yards") else None
        notes = "; ".join((checks or {}).get(str(n), [])) or "none"
        links = [f"[whole hole]({id_link(lonlat(middle), zoom)})", f"[tees]({id_link(lonlat(route[0]), 20)})"]
        if "cup_m" in hole:
            links.append(f"[green]({id_link(lonlat(hole['cup_m']), 20)})")
        rows.append(f"### Hole {n} · par {hole['par']}" + (f" · {yards} yd" if yards else "") + "\n\n"
                    f"- [ ] Green, bunkers, tee boxes and the hole's rough outline.\n"
                    f"- Open in iD: {' · '.join(links)}\n"
                    f"- Review notes now: {notes}\n")
    return f"""# {title}: OpenStreetMap mapping checklist

Made from the prepared layout by `Plugins/OpenGolfCourse/Scripts/mapping_kit.py`. Map a hole, save it as a local edit
(below), then prepare the site again: the next build uses it.

## Before you start

1. Sign in at openstreetmap.org. Each link below opens the iD editor on that spot over **Esri World Imagery**. If a
   spot is blurry or cloudy, switch to **Bing** in the Background panel (keyboard `B`).
2. Load the helper layer: open the **Map Data** panel (the stacked-layers button on the right), find
   **Custom Map Data**, click its `…` button and choose `{shown_path(helper_path)}` in your checkout.
   It shows each hole's line of play, the tees where the game puts them now (`H8 White (now)`), the cups, and any
   estimated surfaces (outlined; marked "do not trace"). It only helps you find each hole and is never uploaded.
3. **Trace from the Esri or Bing imagery only.** Never trace from Google Maps or screenshots: their licence does
   not allow it.

## What to draw

Draw each shape as an area (keyboard `3`), click around its edge, and finish on the first point. Then pick the preset:

| Shape | iD preset | Tags it sets |
| --- | --- | --- |
| Green | Putting Green | `golf=green` (add `landuse=grass` if iD doesn't) |
| Bunker | Sand Trap | `golf=bunker` + `surface=sand`, plus `bunker_type=fairway_bunker` or `greenside_bunker` (the game reads `golf=bunker`) |
| Tee box | Tee Box | `golf=tee`, plus `tee=<colour>` |
| Fairway | Fairway | `golf=fairway` |
| Rough | Rough | `golf=rough` |
| Lake fix | (drag the existing lake's points) | keep `golf=water_hazard` + `natural=water` |

- **Tee boxes:** draw each separate box (each mown pad) as its own area. Tag it with the game's tee colours, back to
  front: `tee=black`, `tee=blue`, `tee=white`, `tee=red`, or `tee=blue;white` for a box two sets share. Use these
  colours even where the club's card has other names. A tagged box holds its sets even off the line of play; an
  untagged box gets the set whose yardage it fits.
- **Rough (every hole):** draw one area round each hole's grass, along the line where the grass meets the native
  ground. The game makes it the hole's grass, with bare native ground right outside it and a crisp edge between them.
  A hole without one keeps the automatic 12 m band of rough, which fades out and looks soft; the review flags it. Take
  in the fairway and green. Tee boxes outside it become grass islands. Where the native ground meets a bunker, end the
  rough at the bunker or draw it across it: a bunker within 3 m of the rough's edge gets grass up to the sand on the
  hole's side and native ground right behind it. Grass you draw behind a bunker is kept when it is at least 0.5 m wide.
- **Rough or grass inside a bunker:** leave it out. The game builds anything inside a bunker as sand.
- **A fairway of several rings** (a multipolygon) keeps its tags on the relation, never on the outer way.
- **Bunkers:** one area per bunker. A bunker with lobes is one area; two bunkers separated by grass are two.
- **Don't draw** hole lines (`golf=hole`). The game uses its own lines of play.

## Save the edits locally

Don't upload. In iD, click **Save**, then **Download osmChange file** at the bottom of the upload panel. Name it after
the hole, `hole_NN.osc` (`hole_04.osc`), and put it in the `edits` folder beside this checklist. Then
prepare the site again: the recipe's `osm_edits` applies every file there in name order. Keep each file: it is the
only copy of that work. Before the next hole, undo that hole's edits (or reload iD and decline to restore them), so
each file holds one hole.

## Holes

""" + "\n".join(rows)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", type=Path, help="Prepared source folder (Saved/CourseDesign/<Course>)")
    parser.add_argument("out", type=Path, help="Course mapping folder (Assets/Data/CourseDesign/<Course>/mapping)")
    parser.add_argument("--checklist", action="store_true", help="Also write mapping_checklist.md (replaces it)")
    args = parser.parse_args()
    from osgeo import osr
    osr.UseExceptions()

    recipe = course_corrections.load_json(args.source / "recipe.json")
    layout = course_corrections.load_json(args.source / "source_layout.json")
    checks_path = args.source / "review" / "checks.json"
    checks = course_corrections.load_json(checks_path) if checks_path.is_file() else {}
    utm, wgs = osr.SpatialReference(), osr.SpatialReference()
    utm.SetFromUserInput(recipe["crs"])
    wgs.ImportFromEPSG(4326)
    for ref in (utm, wgs):
        ref.SetAxisMappingStrategy(osr.OAMS_TRADITIONAL_GIS_ORDER)
    to_wgs = osr.CoordinateTransformation(utm, wgs)
    east, north, _ = recipe["origin_m"]

    def lonlat(point):
        lon, lat, _ = to_wgs.TransformPoint(east + point[0], north + point[1])
        return [round(lon, 7), round(lat, 7)]

    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "edits").mkdir(exist_ok=True)
    layer = helpers(layout, course_corrections.read(recipe), lonlat)
    (args.out / HELPERS).write_text(json.dumps(layer), encoding="utf-8")
    print(f"{len(layer['features'])} helper features in {args.out / HELPERS}")
    if args.checklist:
        title = recipe.get("display_name") or recipe["name"]
        (args.out / CHECKLIST).write_text(checklist(title, layout, checks, args.out / HELPERS, lonlat), encoding="utf-8")
        print(f"Checklist with {len(layout['holes'])} holes in {args.out / CHECKLIST}")


if __name__ == "__main__":
    main()
