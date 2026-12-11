# SPDX-License-Identifier: MIT
import math
import struct
import unittest

from training_shore import (FACE_FOOT_M, LEVEL_RANGE_M, MAX_TEXELS, NATURAL_BANK, RANGE_M, TGA_HEADER, decode,
                            decode_level, encode, encode_level, far_tga, field_grid, tga)


class FieldGridTest(unittest.TestCase):
    def test_grows_by_the_margin_at_a_tenth_of_a_metre(self):
        low, high, width, height = field_grid((0, 0), (20, 10), texel_m=0.1, margin_m=2)
        self.assertEqual((low, high), ((-2, -2), (22, 12)))
        self.assertEqual((width, height), (240, 140))

    def test_never_more_texels_than_the_cap(self):
        *_, width, height = field_grid((0, 0), (500, 50))
        self.assertEqual(width, MAX_TEXELS)
        self.assertLessEqual(height, MAX_TEXELS)

    def test_empty_bounds_are_refused(self):
        with self.assertRaises(ValueError):
            field_grid((5, 5), (0, 0))


class EncodingTest(unittest.TestCase):
    def test_the_edge_is_mid_grey(self):
        self.assertIn(encode(0.0), (127, 128))

    def test_clamped_to_the_range(self):
        self.assertEqual(encode(-RANGE_M * 3), 0)
        self.assertEqual(encode(RANGE_M * 3), 255)

    def test_round_trip_within_a_step(self):
        step = 2 * RANGE_M / 255
        for distance in (-3.9, -1.0, -0.25, 0.0, 0.3, 1.7, 3.9):
            self.assertAlmostEqual(decode(encode(distance)), distance, delta=step)

    def test_far_field_decodes_beyond_the_range(self):
        data = far_tga()
        self.assertEqual(len(data), TGA_HEADER + 4 * 4 * 4)
        pixels = data[TGA_HEADER:]
        self.assertTrue(all(decode(pixels[i + c]) >= RANGE_M for i in range(0, len(pixels), 4) for c in (1, 2)))
        self.assertAlmostEqual(decode_level(pixels[0], pixels[3]), 0.0, delta=0.002)


class LevelTest(unittest.TestCase):
    def test_round_trip_within_three_millimetres(self):
        for level in (-12.345, -0.037, 0.0, 0.2, 57.9):
            self.assertAlmostEqual(decode_level(*encode_level(level)), level, delta=2 * LEVEL_RANGE_M / 65535)

    def test_clamped_to_the_range(self):
        self.assertEqual(encode_level(-LEVEL_RANGE_M * 2), (0, 0))
        self.assertEqual(encode_level(LEVEL_RANGE_M * 2), (255, 255))


class TgaTest(unittest.TestCase):
    def test_shore_in_red_water_in_green_level_in_blue_and_alpha_row_zero_first(self):
        # Two texels across, one up: (shore, water, level) per texel.
        data = tga([-1.0, -2.0, -0.037, 2.0, 0.5, 1.25], 2, 1)
        width, height, bits, descriptor = struct.unpack('<HHBB', data[12:TGA_HEADER])
        self.assertEqual((width, height, bits, descriptor), (2, 1, 32, 0x28))
        first, second = data[TGA_HEADER:TGA_HEADER + 4], data[TGA_HEADER + 4:TGA_HEADER + 8]
        # TGA stores blue, green, red, alpha.
        self.assertEqual((first[2], first[1]), (encode(-1.0), encode(-2.0)))
        self.assertEqual((first[0], first[3]), encode_level(-0.037))
        self.assertEqual((second[2], second[1]), (encode(2.0), encode(0.5)))
        self.assertAlmostEqual(decode_level(second[0], second[3]), 1.25, delta=0.003)

    def test_value_count_must_match(self):
        with self.assertRaises(ValueError):
            tga([0.0] * 4, 2, 1)


class NaturalBankTest(unittest.TestCase):
    def test_a_face_curving_inward_from_the_turf_to_the_water(self):
        self.assertTrue(NATURAL_BANK['natural_bank'])
        # The face replaces the cut.
        self.assertEqual(NATURAL_BANK['lip_width_cm'], 0)
        freeboard = NATURAL_BANK['freeboard_cm'] / 100
        run = NATURAL_BANK['bank_slope_width_cm'] / 100
        # As AOpenGolfWaterBody::MakeBed and FOpenGolfWaterBed::BankCurvature: a parabola, level at its foot
        # FACE_FOOT_M under the water, running the slope width from the waterline to the top of a bank the freeboard
        # tall. Its slope is 2 sqrt(k h) at h over its foot.
        k = ((math.sqrt(freeboard + FACE_FOOT_M) - math.sqrt(FACE_FOOT_M)) / run) ** 2
        def angle(height):
            return math.degrees(math.atan(2 * math.sqrt(k * (height + FACE_FOOT_M))))
        # A bank as tall as the reference's where the ground is lowest; easing out to the water, steep under the lip
        # and short of a wall where the ground stands 25 cm higher.
        self.assertGreaterEqual(freeboard, 0.15)
        self.assertLess(angle(0.0), 35)
        self.assertGreater(angle(freeboard), 50)
        self.assertLess(angle(freeboard + 0.25), 70)
        # The edge wanders from nearly flush to a short step over the water at the outline, under the bank's top.
        low, high = NATURAL_BANK['bank_face_min_cm'], NATURAL_BANK['bank_face_max_cm']
        self.assertLessEqual(low, 6)
        self.assertGreaterEqual(high, low + 5)
        self.assertLess(high / 100, freeboard / 2)
        # Deep enough to read as a pond, not a puddle.
        self.assertGreaterEqual(NATURAL_BANK['bed_depth_cm'], 150)
        # A ragged edge where the soil meets the turf's roll.
        self.assertLessEqual(NATURAL_BANK['shore_max_width_cm'], 5)


if __name__ == '__main__':
    unittest.main()
