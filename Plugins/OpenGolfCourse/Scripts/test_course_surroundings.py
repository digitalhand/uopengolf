# SPDX-License-Identifier: MIT
import unittest
from unittest.mock import Mock

from course_surroundings import MARGIN_TILES, TILE_M, apply_ocean_look, ocean_placement, tile_range


class TileRangeTests(unittest.TestCase):
    def test_the_squares_cover_the_boundary_and_a_margin(self):
        low, high = tile_range([(-300.0, 10.0), (-100.0, 130.0), (-120.0, 200.0)])
        self.assertEqual(low, [-5 - MARGIN_TILES, 0 - MARGIN_TILES])
        self.assertEqual(high, [-1 + MARGIN_TILES, 4 + MARGIN_TILES])

    def test_a_boundary_on_a_square_edge(self):
        low, high = tile_range([(0.0, 0.0), (TILE_M, TILE_M), (0.0, TILE_M)])
        self.assertEqual(low, [-MARGIN_TILES, -MARGIN_TILES])
        self.assertEqual(high, [1 + MARGIN_TILES, 1 + MARGIN_TILES])


class OceanPlacementTests(unittest.TestCase):
    def test_ocean_without_overrides_keeps_its_look(self):
        ocean = Mock()
        apply_ocean_look(ocean, {}, None)
        self.assertFalse(ocean.mock_calls)

    def test_material_and_swell_overrides(self):
        ocean = Mock()
        swell = ocean.get_editor_property.return_value
        material = object()
        apply_ocean_look(ocean, {"materials": {"far_material": "/Sea/Far"}, "swell": {"spread_deg": 16}},
                         {"/Sea/Far": material}.get)
        ocean.set_editor_property.assert_any_call("far_material", material)
        swell.set_editor_property.assert_called_once_with("spread_deg", 16)
        ocean.set_editor_property.assert_any_call("swell", swell)

    def test_missing_material_is_reported(self):
        with self.assertRaisesRegex(ValueError, "/Sea/Missing"):
            apply_ocean_look(Mock(), {"materials": {"water_material": "/Sea/Missing"}}, {}.get)

    def test_metres_east_and_south_become_world_centimetres(self):
        shore = {"sea_level_m": -50.0, "zone_min_m": [-1000.0, 300.0], "zone_max_m": [3000.0, 4400.0],
                 "land_m": [[-998.0, 302.0], [200.5, 1380.25], [-998.0, 4398.0]], "swell_toward_deg": -128.6}
        placement = ocean_placement(shore)
        self.assertEqual(placement["level_cm"], -5000.0)
        self.assertEqual(placement["zone_min_cm"], [-100000.0, 30000.0])
        self.assertEqual(placement["land_cm"][1], [20050.0, 138025.0])
        self.assertEqual(placement["toward_deg"], -128.6)


if __name__ == "__main__":
    unittest.main()
