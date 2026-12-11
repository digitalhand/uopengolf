# SPDX-License-Identifier: MIT
import colorsys
import re
import unittest

from turf_palette import (BRIGHT_HLSL, FAMILY_COLOR_HLSL, GRASS_COLOR_HLSL, HUE_AMOUNT, HUE_CELLS_CM, HUE_HLSL, MACRO_STRENGTH,
                          FAIRWAY_LIGHTNESS, GREEN_MOTTLE, GREEN_MOTTLE_AMOUNTS, GREEN_MOTTLE_HLSL, GREEN_MOTTLE_SEEDS,
                          GREEN_MOTTLE_TINTS, GREEN_PATCH_CELLS_CM, GREEN_PATCH_STRETCH, GREEN_PATCH_WEIGHTS,
                          GREEN_SPECKLE_CELLS_CM, GREEN_SPECKLE_EDGES, GREEN_SPECKLE_WEIGHTS, PALETTE, ROUGH_BLADE,
                          ROUGH_GRASS, ROUGH_STYLE, ROUGH_UNDERLAY, blade_tints, green_mottle, green_mottle_parameter, hls,
                          linear)

MAINTAINED = ('Fairway', 'FirstCut', 'Collar', 'Green', 'Tee')


def luma(rgb):
    return .2126 * rgb[0] + .7152 * rgb[1] + .0722 * rgb[2]


class PaletteTest(unittest.TestCase):
    def test_every_family_has_three_tones(self):
        self.assertEqual(set(PALETTE), {'Fairway', 'FirstCut', 'Collar', 'Green', 'Tee', 'Rough'})
        for family, tones in PALETTE.items():
            self.assertEqual(set(tones), {'Mid', 'Dry', 'Lush'}, family)

    def test_tones_are_muted_olive_greens(self):
        # The owner's reference screenshots (2026-11-20) render maintained turf at 72-75 degrees hue and 0.35-0.41
        # saturation. The range's sun renders authored tones a few degrees yellower and more saturated, so the
        # authored tones sit a little above that in hue and below it in saturation.
        for family in MAINTAINED:
            tones = PALETTE[family]
            for tone, color in tones.items():
                hue, _, saturation = hls(color)
                self.assertTrue(60 <= hue <= 92, f'{family} {tone} hue {hue:.0f}')
                self.assertTrue(.25 <= saturation <= .45, f'{family} {tone} saturation {saturation:.2f}')
            self.assertTrue(72 <= hls(tones['Mid'])[0] <= 85, family)

    def test_dry_is_lighter_and_yellower_lush_darker_and_bluer(self):
        for family, tones in PALETTE.items():
            mid, dry, lush = (hls(tones[t]) for t in ('Mid', 'Dry', 'Lush'))
            self.assertLess(dry[0], mid[0], family)
            self.assertGreater(dry[1], mid[1], family)
            self.assertGreater(lush[0], mid[0], family)
            self.assertLess(lush[1], mid[1], family)

    def test_maintained_palettes_match_the_reference_calibration(self):
        # Calibrated against Play captures and the owner's reference screenshots (2026-11-20). A change here moves
        # every cut-turf surface on the range; recalibrate against captures first.
        # On November 26 the fairway took the rough's tones at the approved authored lightness
        # (test_fairway_is_the_rough_style_but_lighter).
        self.assertEqual({f: PALETTE[f] for f in MAINTAINED}, {
            'Fairway': {'Mid': '50612E', 'Dry': '646E35', 'Lush': '425429'},
            'FirstCut': {'Mid': '5F6F37', 'Dry': '717837', 'Lush': '4D612E'},
            'Collar': {'Mid': '5F6F37', 'Dry': '717837', 'Lush': '4D612E'},
            'Green': {'Mid': '607140', 'Dry': '69753F', 'Lush': '556A39'},
            'Tee': {'Mid': '667843', 'Dry': '707C42', 'Lush': '576E3A'}})
        self.assertEqual({f: HUE_AMOUNT[f] for f in MAINTAINED},
                         {'Fairway': .30, 'FirstCut': .25, 'Collar': .25, 'Green': .12, 'Tee': .15})
        self.assertEqual({f: MACRO_STRENGTH[f] for f in MAINTAINED},
                         {'Fairway': .20, 'FirstCut': .20, 'Collar': .20, 'Green': .035, 'Tee': .05})

    def test_green_fringe_takes_the_former_first_cut_colour(self):
        # The owner (2026-11-23) asked for the fringe around the green to look like the fairway's first cut, which was
        # then removed. The collar keeps its own blades and texture grain; only its colour follows the first cut.
        self.assertEqual(PALETTE['Collar'], PALETTE['FirstCut'])
        self.assertEqual(HUE_AMOUNT['Collar'], HUE_AMOUNT['FirstCut'])
        self.assertEqual(MACRO_STRENGTH['Collar'], MACRO_STRENGTH['FirstCut'])

    def test_fairway_is_the_rough_style_but_lighter(self):
        # The owner (2026-11-26) found the fairway too bright a green beside the 50 mm rough and asked for the rough's
        # colours and style at the fairway's own height, then for the fairway 20% lighter than the rough. The fairway
        # keeps its 15 mm blades, texture grain and mowing stripes; its tones have the rough's hue and saturation, its
        # patches and root-to-tip blade gradient follow the rough. The green is unchanged. FAIRWAY_LIGHTNESS is the
        # authored factor the owner approved on the training map (renders about 1.34x the rough's lightness).
        self.assertEqual(FAIRWAY_LIGHTNESS, 1.2)
        for tone in ('Mid', 'Dry', 'Lush'):
            fairway, rough = hls(PALETTE['Fairway'][tone]), hls(PALETTE['Rough'][tone])
            with self.subTest(tone=tone):
                self.assertLess(abs(fairway[0] - rough[0]), 1)
                self.assertLess(abs(fairway[2] - rough[2]), .01)
                self.assertAlmostEqual(fairway[1] / rough[1], FAIRWAY_LIGHTNESS, delta=.01)
        self.assertEqual(HUE_AMOUNT['Fairway'], HUE_AMOUNT['Rough'])
        self.assertEqual(MACRO_STRENGTH['Fairway'], MACRO_STRENGTH['Rough'])
        self.assertEqual(set(ROUGH_STYLE), {'Rough', 'Fairway'})
        self.assertEqual(blade_tints('Fairway'), blade_tints('Rough'))
        with self.assertRaises(ValueError):
            blade_tints('Green')

    def test_every_family_has_patch_settings(self):
        self.assertEqual(set(HUE_AMOUNT), set(PALETTE))
        self.assertEqual(set(MACRO_STRENGTH), set(PALETTE))

    def test_rough_is_dark_olive_like_the_reference(self):
        # The reference rough renders at about 73 degrees hue, 0.15 lightness and 0.53 saturation, far darker than
        # its first cut, with near-black gaps between olive blades.
        hue, light, saturation = hls(PALETTE['Rough']['Mid'])
        first_cut = hls(PALETTE['FirstCut']['Mid'])
        self.assertTrue(74 <= hue <= 86, f'hue {hue:.0f}')
        self.assertTrue(.30 <= saturation <= .45, f'saturation {saturation:.2f}')
        # Authored tones: the tone curve renders dark tones darker still, so the rendered gap (about 0.2) is larger.
        self.assertLessEqual(light, first_cut[1] - .08)
        tip, thatch = hls(ROUGH_BLADE['Tip']), hls(ROUGH_BLADE['Thatch'])
        self.assertTrue(60 <= tip[0] <= 80, f'tip hue {tip[0]:.0f}')
        self.assertGreater(tip[1], light)
        self.assertLess(thatch[1], hls(PALETTE['Rough']['Lush'])[1])
        self.assertTrue(0 < ROUGH_BLADE['BaseEnd'] < ROUGH_BLADE['TipStart'] < 1)
        self.assertTrue(0 < ROUGH_BLADE['TipAmount'] <= 1)

    def test_rough_tips_change_hue_not_brightness(self):
        # From above a blade shows mostly its tip; a brighter tip would make the blades lighter than the ground under them.
        thatch, tip = blade_tints('Rough')
        mid = linear(PALETTE['Rough']['Mid'])
        self.assertAlmostEqual(luma([t * m for t, m in zip(tip, mid)]), luma(mid), places=6)
        self.assertGreater(tip[0], tip[2])
        self.assertTrue(all(0 < v < 1 for v in thatch))

    def test_rough_underlay_follows_the_rough_palette(self):
        self.assertEqual(ROUGH_UNDERLAY['RoughLow'], linear(PALETTE['Rough']['Lush']))
        self.assertEqual(ROUGH_UNDERLAY['RoughHigh'], linear(PALETTE['Rough']['Dry']))

    def test_green_varies_less_than_fairway(self):
        def spread(family):
            return hls(PALETTE[family]['Dry'])[1] - hls(PALETTE[family]['Lush'])[1]
        self.assertLess(spread('Green'), spread('Fairway'))

    def test_mowing_heights_order_lightness(self):
        def light(family):
            return hls(PALETTE[family]['Mid'])[1]
        # Since 2026-11-26 the fairway is 20% lighter than the rough; the fringe (first-cut tones), tee and green stay
        # lighter still.
        self.assertGreater(light('Fairway'), light('Rough'))
        self.assertLess(light('Fairway'), light('FirstCut'))
        self.assertLessEqual(light('Rough'), light('FirstCut') - .08)
        self.assertLessEqual(light('Collar'), light('Tee'))

    def test_tones_follow_the_reference_screenshots(self):
        # In the owner's reference screenshots (2026-11-20) the first cut renders about 0.36 light and the green a
        # little lighter; mottled brightness patches stay strong on the fairway and first cut. The fairway's own
        # reference was replaced by the rough's on 2026-11-26.
        def light(family):
            return hls(PALETTE[family]['Mid'])[1]
        self.assertTrue(.31 <= light('FirstCut') <= .40, f"first cut {light('FirstCut'):.3f}")
        # The green is a flat, bladeless surface and renders lighter than the cuts at the same authored tone, so its
        # calibrated tone sits close to the first cut's.
        self.assertLessEqual(abs(light('Green') - light('FirstCut')), .05)
        for family in ('Fairway', 'FirstCut'):
            self.assertGreaterEqual(MACRO_STRENGTH[family], .18, family)
        self.assertLess(MACRO_STRENGTH['Green'], MACRO_STRENGTH['Fairway'])

    def test_rough_grass_is_muted_olive(self):
        self.assertLessEqual(ROUGH_GRASS['Saturation'], 1.0)
        hue, _, _ = hls(ROUGH_GRASS['Tint'])
        self.assertTrue(60 <= hue <= 90, f'tint hue {hue:.0f}')
        self.assertTrue(0 < ROUGH_GRASS['DryJitter'] <= 1)

    def test_linear_conversion(self):
        self.assertEqual(linear('000000'), (0.0, 0.0, 0.0))
        self.assertAlmostEqual(linear('FFFFFF')[1], 1.0)
        self.assertAlmostEqual(linear('808080')[0], .2158605, places=5)
        r, g, b = (int('6B7C39'[i:i + 2], 16) / 255 for i in (0, 2, 4))
        self.assertAlmostEqual(hls('6B7C39')[0], colorsys.rgb_to_hls(r, g, b)[0] * 360)


class GreenMottleTest(unittest.TestCase):
    """Mixed-tone greens (2026-12-10): soft few-metre patches and small flecks over the green's unchanged mean."""

    @staticmethod
    def octaves(count=200000, seed=1):
        """Value noise like BuildTerrainAssets.value_noise (smoothly interpolated random lattice) at each octave's cell
        size, sampled at random points."""
        import numpy as np
        rng = np.random.default_rng(seed)
        x, y = rng.random(count) * 50000, rng.random(count) * 50000
        result = []
        for cell, lattice_seed in zip(GREEN_PATCH_CELLS_CM + GREEN_SPECKLE_CELLS_CM, GREEN_MOTTLE_SEEDS):
            lattice = np.random.default_rng(lattice_seed).random((4097, 4097))
            q = np.stack([x / cell, y / cell])
            i = np.floor(q).astype(int) % 4096
            f = q - np.floor(q)
            f = f * f * (3 - 2 * f)
            result.append((lattice[i[0], i[1]] * (1 - f[0]) + lattice[i[0] + 1, i[1]] * f[0]) * (1 - f[1])
                          + (lattice[i[0], i[1] + 1] * (1 - f[0]) + lattice[i[0] + 1, i[1] + 1] * f[0]) * f[1])
        return result

    def test_settings_are_sane(self):
        self.assertEqual(set(GREEN_MOTTLE), set(GREEN_MOTTLE_AMOUNTS) | set(GREEN_MOTTLE_TINTS))
        for key in GREEN_MOTTLE_AMOUNTS:
            self.assertTrue(0 <= GREEN_MOTTLE[key] <= 1, key)
        # Patches span metres; flecks span centimetres.
        self.assertGreater(min(GREEN_PATCH_CELLS_CM), 20 * max(GREEN_SPECKLE_CELLS_CM))
        self.assertEqual(len(GREEN_MOTTLE_SEEDS), len(set(GREEN_MOTTLE_SEEDS)))
        self.assertEqual(len(GREEN_MOTTLE_SEEDS), len(GREEN_PATCH_CELLS_CM) + len(GREEN_SPECKLE_CELLS_CM))
        self.assertAlmostEqual(sum(GREEN_PATCH_WEIGHTS), 1.0)
        self.assertAlmostEqual(sum(GREEN_SPECKLE_WEIGHTS), 1.0)
        self.assertTrue(0 < GREEN_SPECKLE_EDGES[0] < GREEN_SPECKLE_EDGES[1] < 1)

    def test_yellow_tint_is_yellower_and_blue_bluer(self):
        yellow, blue = GREEN_MOTTLE['Yellow'], GREEN_MOTTLE['Blue']
        self.assertGreater(yellow[0] / yellow[1], 1)
        self.assertLess(yellow[2] / yellow[1], 1)
        self.assertLess(blue[0] / blue[1], 1)
        self.assertGreater(blue[2] / blue[1], 1)

    def test_zero_amounts_draw_the_green_as_before(self):
        import numpy as np
        mottle = green_mottle(*self.octaves(20000), settings={key: 0 for key in GREEN_MOTTLE_AMOUNTS})
        np.testing.assert_array_equal(mottle, np.ones_like(mottle))

    def test_neutral_octaves_draw_the_green_as_before(self):
        # Every octave fades to 0.5 as its cell shrinks under a pixel: far away the green is its old self.
        import numpy as np
        half = np.full(1000, .5)
        np.testing.assert_allclose(green_mottle(half, half, half, half), np.ones((1000, 3)), atol=1e-12)

    def test_the_green_keeps_its_mean_colour(self):
        # The owner's close-up reference averages #788A47, the green's calibrated target: only variation is added.
        import numpy as np
        mottle = green_mottle(*self.octaves())
        np.testing.assert_allclose(mottle.mean(axis=0), 1.0, atol=.015)
        self.assertAlmostEqual(float((mottle @ np.array([.2126, .7152, .0722])).mean()), 1.0, delta=.005)

    def test_tones_vary_like_the_reference(self):
        # The close-up reference's luma spans about +-10% (p10..p90) around its mean; the mottle supplies most of that
        # before the green's own texture grain.
        import numpy as np
        octaves = self.octaves()
        luma = green_mottle(*octaves) @ np.array([.2126, .7152, .0722])
        low, high = np.percentile(luma, [10, 90])
        self.assertTrue(.88 <= low <= .95, low)
        self.assertTrue(1.05 <= high <= 1.12, high)
        # Lighter patches are yellower: the blue-to-green ratio falls as luma rises.
        mottle = green_mottle(*octaves)
        ratio = mottle[:, 2] / mottle[:, 1]
        self.assertLess(np.corrcoef(luma, ratio)[0, 1], -.5)
        # About a fifth of the surface is flecked.
        sp = (GREEN_SPECKLE_WEIGHTS[0] * octaves[2] + GREEN_SPECKLE_WEIGHTS[1] * octaves[3] - .5) * 2
        self.assertTrue(.1 <= float((np.abs(sp) > sum(GREEN_SPECKLE_EDGES) / 2).mean()) <= .35)

    def test_shader_uses_the_reference_constants(self):
        for value in (*GREEN_PATCH_WEIGHTS, GREEN_PATCH_STRETCH, *GREEN_SPECKLE_WEIGHTS, *GREEN_SPECKLE_EDGES):
            self.assertIn(f'{float(value):.6f}', GREEN_MOTTLE_HLSL)
        pins = set(re.findall(r'\b[A-Z][A-Za-z]*\b', GREEN_MOTTLE_HLSL))
        self.assertLessEqual({'Pa', 'Pb', 'Sa', 'Sb', *GREEN_MOTTLE}, pins)
        # It changes the green's base and texture alike, and returns nothing: the tone code after it does.
        self.assertIn('base*=mottle; tex*=mottle;', GREEN_MOTTLE_HLSL)
        self.assertNotIn('return', GREEN_MOTTLE_HLSL)

    def test_parameter_names(self):
        self.assertEqual(green_mottle_parameter('Speckle'), 'GreenMottleSpeckle')
        with self.assertRaises(KeyError):
            green_mottle_parameter('Stripes')


class ShaderTextTest(unittest.TestCase):
    def test_rough_grass_colour_has_no_per_instance_term(self):
        # A per-instance value is constant over each tiled square of tufts, so it shows the tile grid.
        pins = set(re.findall(r'\b[A-Z][A-Za-z]*\b', GRASS_COLOR_HLSL))
        self.assertIn('Noise', pins)
        self.assertNotIn('Rnd', pins)

    def test_family_colour_mixes_dry_and_lush_tones(self):
        for pin in ('Dry', 'Lush', 'Hue', 'Bright', 'HueAmount'):
            self.assertIn(pin, FAMILY_COLOR_HLSL)

    def test_patch_weights_sum_to_one(self):
        # Weights summing to one keep each patch weight in 0..1 around a 0.5 mean.
        self.assertEqual(len(HUE_CELLS_CM), 3)
        for code in (HUE_HLSL, BRIGHT_HLSL):
            weights = [float(w) for w in re.findall(r'(\d\.\d+)\*', code)]
            self.assertAlmostEqual(sum(weights), 1.0, msg=code)


if __name__ == '__main__':
    unittest.main()
