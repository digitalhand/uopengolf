# SPDX-License-Identifier: MIT
import io
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from urllib.parse import parse_qs, urlparse

try:
    from osgeo import gdal
except ImportError:
    gdal = None

if gdal:
    import numpy as np
    from prepare_course_site import aerial_request, feature_kind, join_tiles, layout, load_recipe, map_data, recipe_record

OSM = """<osm>
  <node id="1" lon="0" lat="0"/><node id="2" lon="1" lat="0"/><node id="3" lon="1" lat="1"/><node id="4" lon="0" lat="1"/>
  <node id="5" lon="0.2" lat="0.2"/><node id="6" lon="0.4" lat="0.2"/><node id="7" lon="0.4" lat="0.4"/>
  <way id="10"><nd ref="1"/><nd ref="2"/><nd ref="3"/></way>
  <way id="11"><nd ref="1"/><nd ref="4"/><nd ref="3"/></way>
  <way id="12"><nd ref="5"/><nd ref="6"/><nd ref="7"/><nd ref="5"/><tag k="golf" v="green"/></way>
  <way id="13"><nd ref="5"/><nd ref="6"/><nd ref="7"/><nd ref="5"/><tag k="natural" v="water"/><tag k="water" v="pond"/></way>
  <way id="14"><nd ref="1"/><nd ref="5"/><tag k="golf" v="hole"/><tag k="ref" v="1"/></way>
  <way id="15"><nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="4"/><nd ref="1"/><tag k="leisure" v="golf_course"/></way>
  <relation id="20"><member type="way" ref="10" role="outer"/><member type="way" ref="11" role="outer"/>
    <member type="way" ref="12" role="inner"/><tag k="type" v="multipolygon"/><tag k="golf" v="fairway"/></relation>
  <relation id="21"><member type="way" ref="99" role="outer"/><tag k="type" v="route"/></relation>
</osm>"""
CONFIG = {"boundary_way": "15", "hole_count": 2}


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class LayoutTests(unittest.TestCase):
    def setUp(self):
        self.collection, self.review = layout(io.StringIO(OSM), CONFIG)
        self.by_id = {f["id"]: f for f in self.collection["features"]}

    def test_multipolygon_fairways_come_from_their_outer_ways(self):
        fairway = self.by_id["relation/20"]
        self.assertEqual(fairway["properties"]["kind"], "fairway")
        ring = fairway["geometry"]["coordinates"][0]
        self.assertEqual(ring[0], ring[-1])
        self.assertEqual(len(ring), 5)

    def test_inner_ways_are_kept_as_holes_of_the_outer_ring_they_lie_in(self):
        rings = self.by_id["relation/20"]["geometry"]["coordinates"]
        self.assertEqual(rings[1:], [[[0.2, 0.2], [0.4, 0.2], [0.4, 0.4], [0.2, 0.2]]])
        # Two outer rings: the island belongs to the one round it.
        apart = OSM.replace('<way id="10">', """<node id="8" lon="2" lat="0"/><node id="9" lon="3" lat="0"/><node id="16" lon="3" lat="1"/>
  <way id="16"><nd ref="8"/><nd ref="9"/><nd ref="16"/><nd ref="8"/></way><way id="10">""").replace('<member type="way" ref="10" role="outer"/>',
                            '<member type="way" ref="16" role="outer"/><member type="way" ref="10" role="outer"/>')
        collection, _ = layout(io.StringIO(apart), CONFIG)
        holes = {f["id"]: len(f["geometry"]["coordinates"]) - 1 for f in collection["features"] if f["id"].startswith("relation/20")}
        self.assertEqual(holes, {"relation/20": 0, "relation/20#2": 1})

    def test_ponds_are_water_and_the_boundary_is_marked(self):
        self.assertEqual(self.by_id["way/13"]["properties"]["kind"], "water")
        self.assertEqual(self.by_id["way/15"]["properties"]["kind"], "course_boundary")
        self.assertEqual(self.by_id["way/14"]["geometry"]["type"], "LineString")

    def test_untagged_member_ways_and_other_relations_are_not_features(self):
        self.assertNotIn("way/10", self.by_id)
        self.assertNotIn("relation/21", self.by_id)

    def test_holes_without_exactly_one_route_are_listed(self):
        self.assertEqual(self.review, {"2": []})

    def test_an_author_route_replaces_the_maps_route_of_its_hole(self):
        routes = {"1": [[0, 0], [0.3, 0.3]], "2": [[1, 1], [0.5, 0.5]]}
        collection, review = layout(io.StringIO(OSM), {**CONFIG, "author_routes_lonlat": routes})
        holes = {f["id"]: f for f in collection["features"] if f["properties"]["kind"] == "hole"}
        self.assertEqual(sorted(holes), ["author/hole/1", "author/hole/2"])
        self.assertEqual(holes["author/hole/1"]["geometry"]["coordinates"], routes["1"])
        self.assertEqual(review, {})

    def test_feature_kinds(self):
        self.assertEqual(feature_kind({"golf": "bunker", "natural": "sand"}), "bunker")
        self.assertEqual(feature_kind({"golf": "water_hazard"}), "water")
        self.assertEqual(feature_kind({"landuse": "grass"}), None)


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class AerialTests(unittest.TestCase):
    CONFIG = {"sample_bounds_m": [1000, 2000, 3400, 4400], "spacing_m": 1, "crs": "EPSG:26910",
              "aerial": {"service": "https://example.org/ImageServer/exportImage", "pixel_m": 0.6,
                         "source": "NAIP", "license": "public domain"}}

    def test_the_request_covers_the_sample_cells_at_native_resolution(self):
        url, georeference = aerial_request(self.CONFIG)
        query = parse_qs(urlparse(url).query)
        self.assertEqual(query["bbox"], ["999.5,1999.5,3400.5,4400.5"])
        self.assertEqual(query["size"], ["4000,4000"])
        self.assertEqual(query["bboxSR"], ["26910"])
        self.assertEqual(georeference["bounds_m"], [999.5, 1999.5, 3400.5, 4400.5])

    def test_the_recipe_record_resolves_corrections_next_to_the_recipe(self):
        sites = Path("/data/sites").resolve()
        record = recipe_record(sites / "Course.json", {"corrections": "Course/corrections.json"})
        self.assertEqual(Path(record["corrections"]), sites / "Course/corrections.json")


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class MapDataTests(unittest.TestCase):
    """A recipe's osm_edits folder of iD exports, applied over the cached extract."""
    EDIT = """<osmChange version="0.6"><modify>
      <way id="12"><nd ref="5"/><nd ref="6"/><nd ref="7"/><nd ref="5"/><tag k="golf" v="bunker"/></way>
    </modify></osmChange>"""

    def test_without_edits_the_extract_is_read_as_fetched(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            (folder / "source.osm").write_text(OSM, encoding="utf-8")
            xml, applied = map_data(folder / "Course.json", {"osm_url": "unused"}, folder)
            self.assertEqual(xml, folder / "source.osm")
            self.assertEqual(applied, [])

    def test_edits_are_applied_beside_the_extract_in_name_order(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            (folder / "source.osm").write_text(OSM, encoding="utf-8")
            edits = folder / "Course" / "mapping" / "edits"
            edits.mkdir(parents=True)
            (edits / "hole_02.osc").write_text(self.EDIT, encoding="utf-8")
            (edits / "hole_01.osc").write_text('<osmChange version="0.6"/>', encoding="utf-8")
            config = {"osm_url": "unused", "osm_edits": "Course/mapping/edits", **CONFIG}
            xml, applied = map_data(folder / "Course.json", config, folder)
            self.assertEqual(xml, folder / "source-edited.osm")
            self.assertEqual(applied, ["hole_01.osc", "hole_02.osc"])
            self.assertEqual(OSM, (folder / "source.osm").read_text(encoding="utf-8"))
            collection, _ = layout(xml, config)
        kinds = {f["id"]: f["properties"].get("kind") for f in collection["features"]}
        self.assertEqual(kinds.get("way/12"), "bunker")

    def test_a_list_of_edit_folders_is_applied_in_its_order(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            (folder / "source.osm").write_text(OSM, encoding="utf-8")
            for name, kind in (("Z_first", "bunker"), ("A_second", "tee")):
                (folder / name).mkdir()
                (folder / name / "edit.osc").write_text(self.EDIT.replace("bunker", kind), encoding="utf-8")
            config = {"osm_url": "unused", "osm_edits": ["Z_first", "A_second"], **CONFIG}
            xml, applied = map_data(folder / "Course.json", config, folder)
            self.assertEqual(applied, ["edit.osc", "edit.osc"])
            collection, _ = layout(xml, config)
        kinds = {f["id"]: f["properties"].get("kind") for f in collection["features"]}
        self.assertEqual(kinds.get("way/12"), "tee")

    def test_an_empty_edits_folder_is_refused(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            (folder / "source.osm").write_text(OSM, encoding="utf-8")
            (folder / "edits").mkdir()
            with self.assertRaises(ValueError):
                map_data(folder / "Course.json", {"osm_url": "unused", "osm_edits": "edits"}, folder)


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class RecipeTests(unittest.TestCase):
    """A recipe that extends another one, as the Training range extends the course it stands on."""

    def recipes(self, scratch, child):
        folder = Path(scratch)
        (folder / "Course.json").write_text(json.dumps({"name": "Course", "par": [4, 3], "corrections": "Course/c.json"}),
                                            encoding="utf-8")
        (folder / "Range.json").write_text(json.dumps(child), encoding="utf-8")
        return folder / "Range.json"

    def test_it_takes_the_other_recipes_settings_where_it_has_none(self):
        with TemporaryDirectory() as scratch:
            recipe = load_recipe(self.recipes(scratch, {"extends": "Course.json", "name": "Range"}))
        self.assertEqual(recipe, {"name": "Range", "par": [4, 3], "corrections": "Course/c.json"})

    def test_null_drops_a_setting_of_the_other_recipe(self):
        with TemporaryDirectory() as scratch:
            recipe = load_recipe(self.recipes(scratch, {"extends": "Course.json", "corrections": None}))
        self.assertNotIn("corrections", recipe)

    def test_a_recipe_on_its_own_is_read_as_written(self):
        with TemporaryDirectory() as scratch:
            self.assertEqual(load_recipe(self.recipes(scratch, {"name": "Alone"})), {"name": "Alone"})


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class JoinTilesTests(unittest.TestCase):
    """Two tiles that overlap along a chart edge, each with a bad last sample there, as Campestre's survey tiles do."""
    NODATA = -9999.0

    def tile(self, folder, name, west, valid_from, valid_to, bad_col):
        cols, rows = 40, 10
        x = west + (np.arange(cols) + 0.5)
        heights = np.tile(0.1 * x, (rows, 1)).astype(np.float32)  # A plane rising 0.1 m per metre east.
        heights[:, bad_col] += 0.8
        heights[:, :valid_from] = self.NODATA
        heights[:, valid_to:] = self.NODATA
        path = folder / name
        raster = gdal.GetDriverByName("GTiff").Create(str(path), cols, rows, 1, gdal.GDT_Float32)
        raster.SetGeoTransform((west, 1.0, 0.0, 10.0, 0.0, -1.0))
        raster.SetProjection("EPSG:32612")
        band = raster.GetRasterBand(1)
        band.SetNoDataValue(self.NODATA)
        band.WriteArray(heights)
        raster = None
        return str(path)

    def test_joined_tiles_have_no_ridge_where_they_meet(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            # West tile covers x 0..40 with data on 0..30 (bad last sample at x 29.5); east tile covers x 10..50 with
            # data on 20..50 (bad first sample at x 20.5). Both bad samples sit next to missing data, as on a chart edge.
            west = self.tile(folder, "west.tif", 0.0, 0, 30, 29)
            east = self.tile(folder, "east.tif", 10.0, 10, 40, 10)
            joined = join_tiles([west, east], folder)
            raster = gdal.Warp(str(folder / "ground.tif"), joined, dstSRS="EPSG:32612", outputBounds=(2, 1, 48, 9),
                               xRes=1, yRes=1, resampleAlg="bilinear", dstNodata=-999999)
            samples = raster.GetRasterBand(1).ReadAsArray().astype(float)
            raster = None
        x = 2 + np.arange(samples.shape[1]) + 0.5
        self.assertLess(float(np.abs(samples - 0.1 * x).max()), 0.02)

    def test_one_tile_is_used_as_it_is(self):
        self.assertEqual(join_tiles(["only.tif"], Path(".")), "only.tif")


if __name__ == "__main__":
    unittest.main()
