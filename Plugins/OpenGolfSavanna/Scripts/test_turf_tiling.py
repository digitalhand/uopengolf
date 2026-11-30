# SPDX-License-Identifier: MIT
"""Hex tiling breaks the turf textures' 50 cm repeat without changing their grain."""
import math
from pathlib import Path
import unittest

import numpy as np

import turf_tiling as tiling

BAKE = Path(__file__).resolve().parents[3] / 'Saved/AssetImport/OpenGolfSavanna/CutTurf/T_TurfFairway_Color.png'
TEXELS = 32
# Samples per texel, off the texel grid, so a single sample and the hex tiling both interpolate between texels.
RATE = 1.37
REPEATS = 40


def periodic_grain(texels=TEXELS, seed=3):
    """Streaky grain that wraps, like a top-down bake of leaning blades."""
    noise = np.random.default_rng(seed).random((texels, texels))
    streak = np.zeros((texels, texels))
    streak[0, :4] = .25
    grain = np.real(np.fft.ifft2(np.fft.fft2(noise) * np.fft.fft2(streak)))
    return .3 + .05 * (grain - grain.mean()) / grain.std()


def fairway_bake():
    """The fairway colour bake's luminance at TEXELS, or periodic grain on a machine without the bake."""
    if not BAKE.exists():
        return periodic_grain()
    from PIL import Image
    rgb = np.asarray(Image.open(BAKE).convert('RGB'), np.float32) / 255
    luma = rgb @ np.array([.2126, .7152, .0722], np.float32)
    return np.asarray(Image.fromarray(luma).resize((TEXELS, TEXELS), Image.BOX), np.float64)


def ground(sampler, texture):
    """REPEATS texture repeats square, sampled RATE times per texel."""
    coordinates = np.arange(int(REPEATS * TEXELS * RATE)) / (TEXELS * RATE) + .123
    u, v = np.meshgrid(coordinates, coordinates)
    return sampler(texture, u, v)


def line_patterns(image):
    """How strongly the image shows lines along each axis and diagonal: the spread of its averages along them."""
    size = image.shape[0]
    rows, columns = np.arange(size)[:, None], np.arange(size)[None, :]
    return np.array([image.mean(axis=0).std(), image.mean(axis=1).std(),
                     image[rows, (columns + rows) % size].mean(axis=0).std(),
                     image[rows, (columns - rows) % size].mean(axis=0).std()])


class RepeatLinesTest(unittest.TestCase):
    def check_lines_vanish(self, texture):
        single = line_patterns(ground(tiling.bilinear, texture))
        hexed = line_patterns(ground(tiling.hex_sample, texture))
        for direction, ratio in zip(('(1,0)', '(0,1)', '(1,1)', '(1,-1)'), single / hexed):
            with self.subTest(direction=direction):
                self.assertGreaterEqual(ratio, 4)

    def test_the_fairway_bake_shows_no_lines(self):
        self.check_lines_vanish(fairway_bake())

    def test_periodic_grain_shows_no_lines(self):
        self.check_lines_vanish(periodic_grain())

    def test_the_grain_keeps_its_contrast_and_mean(self):
        texture = fairway_bake()
        single = ground(tiling.bilinear, texture)
        hexed = ground(tiling.hex_sample, texture)
        self.assertAlmostEqual(hexed.std() / single.std(), 1, delta=.03)
        self.assertAlmostEqual(hexed.mean() / single.mean(), 1, delta=.005)

    def test_colour_channels_blend_around_their_own_mean(self):
        texture = np.stack([periodic_grain(seed=seed) * scale for seed, scale in ((1, .6), (2, 1), (3, .4))], -1)
        hexed = ground(tiling.hex_sample, texture)
        single = ground(tiling.bilinear, texture)
        np.testing.assert_allclose(hexed.mean(axis=(0, 1)), single.mean(axis=(0, 1)), rtol=.005)


class SeamTest(unittest.TestCase):
    def test_no_step_where_cells_meet(self):
        """A smooth texture stays smooth: the vertices' weights fade to zero at every cell edge."""
        x = np.arange(64) / 64
        texture = .5 + .2 * np.sin(2 * math.pi * x)[None, :] + .2 * np.cos(4 * math.pi * x)[:, None]
        line = np.linspace(0, 12, 20000)
        for u, v in ((line, line * .3), (line * .7, line), (line, np.full_like(line, 3.3))):
            single = tiling.bilinear(texture, u, v)
            hexed = tiling.hex_sample(texture, u, v)
            self.assertLess(np.abs(np.diff(hexed)).max(), max(4 * np.abs(np.diff(single)).max(), .01))

    def test_weights_cover_every_point_once(self):
        rng = np.random.default_rng(5)
        u, v = rng.uniform(-500, 500, 10000), rng.uniform(-500, 500, 10000)
        vertices, weights = tiling.hex_grid(u, v)
        np.testing.assert_allclose(sum(weights), 1, atol=1e-9)
        self.assertGreaterEqual(min(w.min() for w in weights), -1e-9)
        self.assertGreater(len(set(zip(*vertices[0]))), 100)

    def test_offsets_differ_between_neighbouring_vertices(self):
        vx, vy = np.meshgrid(np.arange(-20, 20), np.arange(-20, 20))
        ox, oy = tiling.vertex_offsets(vx, vy)
        self.assertGreater(min(ox.std(), oy.std()), .25)
        self.assertTrue(((ox >= 0) & (ox < 1) & (oy >= 0) & (oy < 1)).all())
        self.assertGreater(np.abs(np.diff(ox, axis=1)).mean(), .2)


class ShaderTest(unittest.TestCase):
    def test_the_grid_is_off_the_course_axes(self):
        """A grid direction along a fairway or its diagonal would line up its own blend zones."""
        for direction in (tiling.HEX_ANGLE_DEG + turn for turn in (0, 60, 120)):
            remainder = direction % 45
            with self.subTest(direction=direction):
                self.assertGreaterEqual(min(remainder, 45 - remainder), 7.5)

    def test_the_shader_uses_the_reference_constants(self):
        angle = math.radians(tiling.HEX_ANGLE_DEG)
        for code in (tiling.color_hlsl(), tiling.color_hlsl(True), tiling.relief_hlsl()):
            for constant in (f'{math.cos(angle):.8f}', f'{math.sin(angle):.8f}', f'{tiling.HEX_CELL:.8f}',
                             f'{tiling.PCG_MULTIPLIER}u', f'{tiling.PCG_INCREMENT}u',
                             f'>>{32 - tiling.OFFSET_BITS}u', f'{float(1 << tiling.OFFSET_BITS):.1f}'):
                self.assertIn(constant, code)
            self.assertEqual(code.count('('), code.count(')'))
            self.assertEqual(code.count('{'), code.count('}'))
            self.assertIn('Texture2DSampleGrad(Tex,s,UV+o,dx,dy)', code)
            self.assertIn('View.MaterialTextureDerivativeMultiply', code)

    def test_only_a_shared_sampler_family_uses_the_shared_wrap_sampler(self):
        self.assertIn('View.MaterialTextureBilinearWrapedSampler', tiling.color_hlsl(True))
        self.assertNotIn('View.MaterialTextureBilinearWrapedSampler', tiling.color_hlsl(False))

    def test_the_relief_unpacks_its_normal_map(self):
        self.assertIn('UnpackNormalMap(', tiling.relief_hlsl())

    def test_fairway_and_rough_are_hex_tiled(self):
        self.assertEqual(tiling.HEX_TILED_FAMILIES, ('Fairway', 'Rough'))


if __name__ == '__main__':
    unittest.main()
