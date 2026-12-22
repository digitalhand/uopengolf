# SPDX-License-Identifier: MIT
import unittest

from course_recipe_turf import blades, mowing_collection, native_sand, surface_presets

KIT = {"rough": "/OpenGolfCourse/Surfaces/DA_Rough", "green": "/OpenGolfCourse/Surfaces/DA_Green"}


class RecipeTurfTests(unittest.TestCase):
    def test_a_recipe_without_turf_keeps_the_kit_and_the_default_sand(self):
        self.assertEqual(surface_presets({}, KIT), KIT)
        self.assertIsNone(mowing_collection({}))
        self.assertIsNone(native_sand({}))

    def test_the_native_sand_is_named_by_the_recipe(self):
        self.assertEqual(native_sand({"turf": {"bake_from_layout": True, "native_sand": "Ground079L"}}), "Ground079L")

    def test_a_native_sand_that_is_not_a_name_is_refused(self):
        for value in ("", "Ground 079", "/OpenGolfSavanna/Ground/Textures/Ground079L", 79, ["Ground079L"]):
            with self.subTest(value=value), self.assertRaisesRegex(ValueError, "native sand"):
                native_sand({"turf": {"native_sand": value}})

    def test_blades_are_baked_unless_the_recipe_places_them_while_playing(self):
        self.assertEqual(blades({}), "baked")
        self.assertEqual(blades({"turf": {"bake_from_layout": True}}), "baked")
        self.assertEqual(blades({"turf": {"blades": "baked"}}), "baked")
        self.assertEqual(blades({"turf": {"blades": "runtime"}}), "runtime")

    def test_an_unknown_blade_mode_is_refused(self):
        for value in ("", "Runtime", "streamed", True, None, ["runtime"]):
            with self.subTest(value=value), self.assertRaisesRegex(ValueError, "blades"):
                blades({"turf": {"blades": value}})

    def test_presets_for_unknown_surfaces_are_refused(self):
        with self.assertRaisesRegex(ValueError, "unknown surfaces"):
            surface_presets({"turf": {"surface_presets": {"lava": "/Course/Turf/DA_Lava"}}}, KIT)


if __name__ == "__main__":
    unittest.main()
