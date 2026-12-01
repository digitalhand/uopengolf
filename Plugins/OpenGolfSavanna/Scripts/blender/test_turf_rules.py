# SPDX-License-Identifier: MIT
import hashlib
import json
import math
from pathlib import Path
import statistics
import sys
import unittest
from PIL import Image, ImageDraw
from turf_rules import (CIRCLE_SINK, CIRCLES, FOOTPRINTS, PATCH_FEATHER, PATCH_LOBE, ROOTED_FAMILIES,
                        ROOTED_SURFACES, ROUGH_TUFTS, ROUGHS, SURFACES, TUFT_SINK, TUFTS, blades, circle_blades,
                        circle_mesh_name, mesh_data, mesh_roots, root_offsets, tuft_layout)

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'OpenGolfCourse/Scripts'))
import asset_naming  # noqa: E402

# Fingerprints of the maintained families, recorded from the generator before the Rough family was added
# (2026-11-20). A change here means existing meshes, bakes and placements would drift on the next rebuild.
MAINTAINED_FINGERPRINTS = {
    'Fairway': '8ea42a20179b0da9a2aef9efb3c0f4238126f0c27c8bb93dce03fca3f8caa075',
    'FirstCut': '06f82f80157e5d6e09531d93b7e13f7b6f191e967861ee906010c3b1a99ed807',
    'Collar': 'a0e990f7eace3f268a35ca4542171f265a188618a34eb87a264d49fcafcdc2b9',
    'Green': '6d67a60c0ab59a3a1994a3a0650ebf53c5d14aab7f55c729464977c51f6f36b3',
}


def fingerprint(family):
    # Rounded to a micrometre so platform floating-point differences cannot flip the hash.
    data = []
    for size in ((.0625, .0625), (.5, .05)):
        for seed in (1731, 1732):
            vertices, faces, uvs, colors = mesh_data(family, size, seed)
            data.append([[round(x, 6) for p in vertices for x in p], faces,
                         [round(x, 6) for p in uvs for x in p], [round(x, 6) for p in colors for x in p]])
    return hashlib.sha256(json.dumps(data, separators=(',', ':')).encode()).hexdigest()


# The deep rough the owner saved on 2026-11-30 (then RoughTraining and RoughTuftTraining): every tile and tuft variant,
# roots included. A change here means the saved rough would no longer regenerate as approved.
DEEP_ROUGH_FINGERPRINTS = {
    'RoughDeep': 'b842fcae82462d59c2ff49ab391fd0fe9039993211c9e0482bc51e87ce60a3d7',
    'RoughDeepTuft': '00ca41ea14b350e1b2434cb7f1d1f2e88d9715b6f560706e8220c46562cd43b6',
}


def rooted_fingerprint(family):
    shape = 'tuft' if family in TUFTS else 'square'
    items = FOOTPRINTS[family] if shape == 'square' else [((d, d), label) for d, label in TUFTS[family]]
    data = []
    for size, _ in items:
        for seed in range(1731, 1735):
            vertices, faces, uvs, colors = mesh_data(family, size, seed, shape=shape)
            roots = mesh_roots(family, size, seed, shape=shape)
            data.append([[round(x, 6) for p in vertices for x in p], faces, [round(x, 6) for p in uvs for x in p],
                         [round(x, 6) for p in colors for x in p], [round(x, 6) for p in roots for x in p]])
    return hashlib.sha256(json.dumps(data, separators=(',', ':')).encode()).hexdigest()


def blade_heights(family):
    ribbons = [r for seed in range(1731, 1735) for r in blades(family, (.5, .5), seed)]
    return ribbons, sorted(max(v[2] for v in r) for r in ribbons)


def centreline(ribbon):
    return [tuple((ribbon[i][k] + ribbon[i + 1][k]) / 2 for k in range(3)) for i in range(0, len(ribbon), 2)]


class TurfRulesTest(unittest.TestCase):
    def test_the_saved_deep_rough_regenerates_unchanged(self):
        for family, expected in DEEP_ROUGH_FINGERPRINTS.items():
            with self.subTest(family=family):
                self.assertEqual(rooted_fingerprint(family), expected)

    def test_deep_rough_is_tufted_tall_and_upright(self):
        # The saved deep rough (2026-11-30): about 7,000 blades per square metre, 3.5-7.5 mm wide, 8-15 cm tall, about
        # half in tufts with gaps between, upright with the bend near the tip.
        ribbons, heights = blade_heights('RoughDeep')
        density = len(ribbons) / (4 * .25)
        self.assertTrue(5500 <= density <= 8500, density)
        self.assertGreaterEqual(heights[0], .075)
        self.assertLessEqual(heights[-1], .15)
        self.assertTrue(.10 <= heights[len(heights) // 2] <= .125, heights[len(heights) // 2])
        widths = [math.dist(r[0], r[1]) / .8 for r in ribbons]  # a curved blade's root row spans 0.8 of its width
        self.assertGreaterEqual(min(widths), .0034)
        self.assertLessEqual(max(widths), .0076)
        for r in ribbons[:400]:
            line = centreline(r)
            reach = math.dist(line[0][:2], line[-1][:2])
            self.assertLess(reach, .75 * line[-1][2], 'a rough blade lies down instead of standing')

    def test_primary_rough_is_pga_height_with_the_deep_roughs_structure(self):
        # PGA Tour primary rough is mown to about 3-4 inches: 65-100 mm here, median about 82 mm (3.25 in).
        ribbons, heights = blade_heights('RoughPrimary')
        deep, _ = blade_heights('RoughDeep')
        self.assertGreaterEqual(heights[0], .064)
        self.assertLessEqual(heights[-1], .101)
        self.assertTrue(.078 <= heights[len(heights) // 2] <= .088, heights[len(heights) // 2])
        self.assertTrue(.9 <= len(ribbons) / len(deep) <= 1.1, 'the primary rough keeps the deep rough\'s density')
        widths = [math.dist(r[0], r[1]) / .8 for r in ribbons]
        self.assertGreaterEqual(min(widths), .003)
        self.assertLessEqual(max(widths), .0072)
        for r in ribbons[:400]:
            line = centreline(r)
            self.assertLess(math.dist(line[0][:2], line[-1][:2]), .75 * line[-1][2])

    def test_roughs_are_bunched_into_tufts(self):
        # Blade counts in 4 cm cells vary far more than evenly scattered roots would (Poisson): dense tufts with
        # thinner grass between them, not an even carpet.
        for family in ROUGHS:
            roots = [root(r) for r in blades(family, (.5, .5), 1731)]
            counts = [0] * 144
            for x, y in roots:
                counts[min(11, int((x + .25) / (.5 / 12))) * 12 + min(11, int((y + .25) / (.5 / 12)))] += 1
            mean = statistics.mean(counts)
            with self.subTest(family=family):
                self.assertGreater(statistics.pstdev(counts) / mean, 1.4 / math.sqrt(mean))

    def test_tufts_lean_outwards_at_their_roughs_height(self):
        self.assertEqual(TUFTS, {family: ((.18, 'Tuft'),) for family in ROUGH_TUFTS})
        bands = {'RoughDeepTuft': (.11, .22), 'RoughPrimaryTuft': (.07, .105)}
        for family, (low, high) in bands.items():
            for seed in range(1731, 1735):
                ribbons = [b.vertices for b in tuft_layout(family, .18, seed)]
                self.assertTrue(45 <= len(ribbons) <= 80)
                heights = [max(v[2] for v in r) for r in ribbons]
                self.assertGreaterEqual(min(heights), low, family)
                self.assertLessEqual(max(heights), high, family)
                outward = sum(math.hypot(*centreline(r)[-1][:2]) > math.hypot(*root(r)) for r in ribbons)
                self.assertGreater(outward / len(ribbons), .8)
            vertices = mesh_data(family, (.18, .18), 1731, shape='tuft')[0]
            self.assertAlmostEqual(min(v[2] for v in vertices), -TUFT_SINK)

    def test_rooted_meshes_record_each_blades_root(self):
        self.assertEqual(set(ROOTED_FAMILIES), set(ROOTED_SURFACES))
        self.assertEqual(set(ROOTED_FAMILIES), {*ROUGHS, *ROUGH_TUFTS, 'FirstCutTraining'})
        cases = [('RoughPrimary', (.125, .125), 'square'), ('RoughDeep', (.125, .125), 'square'),
                 ('FirstCutTraining', (.0625, .0625), 'square'), ('RoughPrimaryTuft', (.18, .18), 'tuft'),
                 ('RoughDeepTuft', (.18, .18), 'tuft')]
        for family, size, shape in cases:
            vertices, faces = mesh_data(family, size, 1731, shape=shape)[:2]
            roots = mesh_roots(family, size, 1731, shape=shape)
            self.assertEqual(len(roots), len(vertices))
            for face in faces:
                self.assertEqual(len({roots[i] for i in face}), 1, f'{family}: a face spans two blades')
            # Each blade's root is the midpoint of its two lowest vertices, at the sunk root height.
            for i in range(0, len(vertices), 2):
                if vertices[i][2] == min(v[2] for v in vertices[i:i + 2]) and roots[i] != roots[i - 1 if i else 1]:
                    mid = tuple((vertices[i][k] + vertices[i + 1][k]) / 2 for k in range(3))
                    self.assertLess(math.dist(mid, roots[i]), 1e-9)
            offsets = root_offsets(vertices, roots)
            for (x, y, z), (dx, dy, dz), (rx, ry, rz) in zip(vertices, offsets, roots):
                # Unreal flips Blender's Y on import: the offset is stored for Unreal's axes, in centimetres.
                self.assertAlmostEqual(x + dx / 100, rx)
                self.assertAlmostEqual(-y + dy / 100, -ry)
                self.assertAlmostEqual(z - dz / 100, rz)
                self.assertGreaterEqual(dz, -1e-9)

    def test_roots_stay_in_the_tile_and_tips_overlap_without_flattening(self):
        for family, spec in SURFACES.items():
            size=(.0625,.0625)
            overhanging=0
            for ribbon in blades(family,size,1731):
                self.assertEqual([v[2] for v in ribbon[:2]],[0,0])
                root=[(ribbon[0][i]+ribbon[1][i])/2 for i in range(2)]
                self.assertTrue(all(abs(p)<=s/2 for p,s in zip(root,size)))
                peak=max(v[2] for v in ribbon)
                self.assertTrue(.7*spec.height<=peak<=1.3*spec.height)
                self.assertGreaterEqual(ribbon[-1][2],.6*spec.height)
                for x,y,z in ribbon:
                    self.assertTrue(all(math.isfinite(v) for v in (x,y,z)))
                    self.assertLessEqual(abs(x),size[0]/2+spec.height*1.3+spec.width)
                    self.assertLessEqual(abs(y),size[1]/2+spec.height*1.3+spec.width)
                overhanging+=any(abs(v[i])>size[i]/2 for v in ribbon[2:] for i in range(2))
            self.assertGreater(overhanging,0)

    def test_variants_are_repeatable_and_distinct(self):
        first=list(blades('Fairway',(.0625,.0625),1731))
        self.assertEqual(first,list(blades('Fairway',(.0625,.0625),1731)))
        self.assertNotEqual(first,list(blades('Fairway',(.0625,.0625),1732)))

    def test_maintained_families_are_unchanged(self):
        for family, expected in MAINTAINED_FINGERPRINTS.items():
            with self.subTest(family=family):
                self.assertEqual(fingerprint(family), expected)

    def test_cut_turf_has_full_projected_coverage(self):
        # Rough blades stand nearly upright like the reference lawn, so less of the tile is covered from straight
        # above; the gaps show the rough ground, which the turf field gives the same colour, and grazing views fill in.
        for family,minimum in (('Fairway',.65),('FirstCut',.80),('Collar',.75),('Rough',.58)):
            for seed in (1731,1732,1733,1734):
                with self.subTest(family=family,seed=seed):
                    vertices,faces,uvs,colors=mesh_data(family,(.125,.125),seed)
                    image=Image.new('1',(512,512))
                    draw=ImageDraw.Draw(image)
                    for face in faces:
                        draw.polygon([((vertices[i][0]/.125+.5)*512,(vertices[i][1]/.125+.5)*512) for i in face],fill=1)
                    coverage=image.convert('L').histogram()[255]/512**2
                    self.assertGreaterEqual(coverage,minimum)
                    self.assertGreater(max(c[1] for c in colors)-min(c[1] for c in colors),.7)

    def test_triangle_budget_keeps_the_turf_full_but_light(self):
        # Blades this short read as texture beyond a few metres; geometry is spent only where it shows.
        for family,(fewest,most) in (('Fairway',(25000,90000)),('Collar',(25000,90000)),('FirstCut',(20000,140000)),
                                     ('Rough',(15000,140000))):
            with self.subTest(family=family):
                vertices,faces,uvs,colors=mesh_data(family,(.25,.25),1731)
                ribbons=list(blades(family,(.25,.25),1731))
                self.assertGreaterEqual(len(ribbons)/.25**2,fewest)
                self.assertLessEqual(2*len(faces)/.25**2,most)

    def test_blades_are_wide_enough_to_resolve(self):
        for family in ('Fairway','Collar','FirstCut','Rough'):
            with self.subTest(family=family):
                widths=[max(math.dist(r[i][:2],r[i+1][:2]) for i in range(0,len(r),2)) for r in blades(family,(.125,.125),1731)]
                self.assertGreaterEqual(sum(widths)/len(widths),.0028)

    def test_short_cuts_use_one_segment_and_first_cut_bends(self):
        for family,count in (('Fairway',4),('Collar',4),('FirstCut',6),('Rough',8)):
            with self.subTest(family=family):
                self.assertTrue(all(len(r)==count for r in blades(family,(.0625,.0625),1731)))

    def test_rough_is_even_and_leans_over_near_the_tip(self):
        # Like a tutorial hair-particle lawn: even height, nearly upright roots, tips pushed over, never folded flat.
        spec=SURFACES['Rough']
        ribbons=list(blades('Rough',(.25,.25),1731))
        peaks=[max(v[2] for v in r) for r in ribbons]
        self.assertLess(statistics.pstdev(peaks)/statistics.mean(peaks),.10)
        self.assertTrue(all(.7*spec.height<=p<=1.3*spec.height for p in peaks))
        bends,reaches,tips=[],[],[]
        for ribbon,peak in zip(ribbons,peaks):
            line=centreline(ribbon)
            def tilt(a,b):
                return math.degrees(math.atan2(math.dist(a[:2],b[:2]),b[2]-a[2]))
            bends.append(tilt(line[-2],line[-1])-tilt(line[0],line[1]))
            reaches.append(math.dist(line[0][:2],line[-1][:2])/peak)
            tips.append(line[-1][2]/peak)
        self.assertGreaterEqual(statistics.median(bends),20)
        self.assertTrue(.25<=statistics.mean(reaches)<=.7,f'reach {statistics.mean(reaches):.2f}')
        self.assertGreaterEqual(sorted(tips)[len(tips)//10],.85)

    def test_footprints_halve_for_tiled_placement(self):
        self.assertEqual(set(FOOTPRINTS) - set(SURFACES), {*ROUGHS, 'FirstCutTraining'})
        for family in ROUGHS:
            self.assertEqual(FOOTPRINTS[family], FOOTPRINTS['Rough'])
        self.assertNotIn('Green',FOOTPRINTS)
        for family,footprints in FOOTPRINTS.items():
            squares=[size[0] for size,label in footprints if size[0]==size[1]]
            with self.subTest(family=family):
                self.assertTrue(all(math.isclose(b,a/2) for a,b in zip(squares,squares[1:])))
        self.assertEqual([size[0] for size,_ in FOOTPRINTS['Rough']],[1,.5,.25,.125])
        self.assertNotIn('Edge',[label for _,label in FOOTPRINTS['Rough']])
        for family in ('Fairway','FirstCut','Collar'):
            self.assertEqual([label for _,label in FOOTPRINTS[family]],['50cm','25cm','125mm','625mm','Edge'])

    def test_training_collar_blades_stay_between_fairway_and_tapered_rough(self):
        heights = [max(v[2] for v in blade) for seed in range(1731, 1735)
                   for blade in blades('FirstCutTraining', (.25, .25), seed)]
        self.assertTrue(all(.032 <= height <= .036 for height in heights))
        self.assertAlmostEqual(sum(heights) / len(heights), .034, places=3)


def root(ribbon):
    return tuple((ribbon[0][i] + ribbon[1][i]) / 2 for i in range(2))


def coverage(vertices, faces, extent, inside):
    """Share of the pixels for which inside(x, y) holds that blades cover from straight above."""
    image = Image.new('1', (512, 512))
    draw = ImageDraw.Draw(image)
    for face in faces:
        draw.polygon([((vertices[i][0] / extent + .5) * 512, (vertices[i][1] / extent + .5) * 512) for i in face], fill=1)
    pixels = image.load()
    cells = [(x, y) for y in range(512) for x in range(512) if inside((x / 512 - .5) * extent, (y / 512 - .5) * extent)]
    return sum(1 for x, y in cells if pixels[x, y]) / len(cells)


def ring_density(family, diameter, low, high, seeds=(1731, 1732, 1733, 1734)):
    """Blades per m² whose roots lie between low and high times the radius, over the given variants."""
    radius = diameter / 2
    count = sum(low <= math.hypot(*root(r)) / radius < high for seed in seeds for r in circle_blades(family, diameter, seed))
    return count / (len(seeds) * math.pi * radius ** 2 * (high ** 2 - low ** 2))


def tile_density(family, seeds=(1731, 1732, 1733, 1734)):
    return statistics.mean(len(list(blades(family, (.25, .25), seed))) / .25 ** 2 for seed in seeds)


def sector_edges(family, diameter, seed, sectors=16):
    """The 90th-percentile root radius in each angular sector, as a share of the radius."""
    radius = diameter / 2
    by_sector = [[] for _ in range(sectors)]
    for ribbon in circle_blades(family, diameter, seed):
        x, y = root(ribbon)
        by_sector[int((math.atan2(y, x) + math.pi) / math.tau * sectors) % sectors].append(math.hypot(x, y) / radius)
    return [sorted(values)[int(len(values) * .9)] for values in by_sector]


class RoundClumpTest(unittest.TestCase):
    """Feathered round patches for Foliage Mode painting (2026-11-26): an irregular, lobed outline whose edge breaks
    up into clusters, over a middle as dense and even as a tile."""

    def test_round_clumps_are_listed_apart_from_the_tiles(self):
        # Kept out of FOOTPRINTS: tiled placement needs halving squares, and a circle there would break it.
        self.assertEqual({family: [d for d, _ in sizes] for family, sizes in CIRCLES.items()},
                         {'Fairway': [.40, .20, .10], 'Rough': [.60, .30, .15]})
        for family, sizes in CIRCLES.items():
            tile_labels = {label for _, label in FOOTPRINTS[family]}
            for diameter, label in sizes:
                self.assertEqual(label, f'Circle{round(diameter * 100)}cm')
                self.assertNotIn(label, tile_labels)
        self.assertEqual(set(CIRCLE_SINK), set(CIRCLES))

    def test_names_follow_the_content_rules(self):
        for family, sizes in CIRCLES.items():
            for _, label in sizes:
                for number in range(1, 5):
                    name = circle_mesh_name(family, label, number)
                    self.assertEqual(asset_naming.problems(name), [], name)
        self.assertEqual(circle_mesh_name('Fairway', 'Circle40cm', 1), 'SM_TurfFairway_Circle40cm_01')

    def test_roots_stay_inside_the_circle_and_tips_may_lean_past_it(self):
        for family, sizes in CIRCLES.items():
            spec = SURFACES[family]
            for diameter, _ in sizes:
                with self.subTest(family=family, diameter=diameter):
                    radius = diameter / 2
                    leaning = 0
                    for ribbon in circle_blades(family, diameter, 1731):
                        self.assertLessEqual(math.hypot(*root(ribbon)), radius + 1e-9)
                        for x, y, z in ribbon:
                            self.assertTrue(all(math.isfinite(v) for v in (x, y, z)))
                            self.assertLessEqual(math.hypot(x, y), radius + spec.height * 1.3 + spec.width)
                        leaning += any(math.hypot(v[0], v[1]) > radius for v in ribbon[2:])
                    self.assertGreater(leaning, 0)

    def test_the_middle_is_even_with_no_raised_tuft(self):
        # A radial falloff made the dense middle read as a taller tuft (owner, 2026-11-26). The middle is now as dense
        # as a tile right out to where the feathered edge begins.
        core = (1 - PATCH_LOBE) * (1 - PATCH_FEATHER)
        self.assertGreater(core, .5)
        for family, sizes in CIRCLES.items():
            tile = tile_density(family)
            diameter = sizes[0][0]
            for low, high in ((0, .3), (.3, .5)):
                with self.subTest(family=family, ring=(low, high)):
                    density = ring_density(family, diameter, low, high)
                    self.assertTrue(.88 * tile <= density <= 1.12 * tile, f'{density:.0f} against {tile:.0f} blades per m²')

    def test_heights_stay_even_across_the_patch(self):
        for family, sizes in CIRCLES.items():
            diameter = sizes[0][0]
            radius = diameter / 2
            middle, edge = [], []
            for ribbon in circle_blades(family, diameter, 1731):
                (middle if math.hypot(*root(ribbon)) < .5 * radius else edge).append(max(v[2] for v in ribbon))
            with self.subTest(family=family):
                self.assertLess(abs(statistics.mean(edge) / statistics.mean(middle) - 1), .03)

    def test_outline_is_irregular_and_differs_between_variants(self):
        # Lobed outlines at random yaw leave no recognisable edge where painted patches overlap.
        for family, sizes in CIRCLES.items():
            for diameter, _ in sizes:
                outlines = [sector_edges(family, diameter, seed) for seed in (1731, 1732, 1733, 1734)]
                with self.subTest(family=family, diameter=diameter):
                    for outline in outlines:
                        self.assertGreaterEqual(max(outline) - min(outline), .12)
                        self.assertLessEqual(max(outline), 1)
                    for first, second in zip(outlines, outlines[1:]):
                        self.assertGreaterEqual(max(abs(a - b) for a, b in zip(first, second)), .06)

    def test_the_edge_feathers_out(self):
        # Fewer blades towards the outside, but some reach it: the edge thins out in clusters, not at a hard line.
        for family, sizes in CIRCLES.items():
            diameter = sizes[0][0]
            with self.subTest(family=family):
                outer = ring_density(family, diameter, .9, 1.0)
                middle = ring_density(family, diameter, 0, .5)
                self.assertLess(outer, .5 * middle)
                self.assertGreater(outer, 0)

    def test_the_middle_is_as_full_as_the_tiles(self):
        # The middle of the smallest patches is only a few centimetres across, where a handful of clumps decides one
        # variant's figure, so the four variants' mean meets the tiles' minimum and each stays within 3 points of it.
        for family, minimum in (('Fairway', .65), ('Rough', .58)):
            for diameter, _ in CIRCLES[family]:
                radius = diameter / 2
                values = []
                for seed in (1731, 1732, 1733, 1734):
                    vertices, faces, _, colors = mesh_data(family, (diameter, diameter), seed, shape='circle')
                    values.append(coverage(vertices, faces, diameter * 1.3, lambda x, y: math.hypot(x, y) <= .5 * radius))
                    self.assertGreater(max(c[1] for c in colors) - min(c[1] for c in colors), .7)
                with self.subTest(family=family, diameter=diameter):
                    self.assertGreaterEqual(statistics.mean(values), minimum)
                    self.assertGreaterEqual(min(values), minimum - .03)

    def test_blade_and_triangle_density_match_the_tiles(self):
        for family in CIRCLES:
            spec_tile = list(blades(family, (.25, .25), 1731))
            tile_density = len(spec_tile) / .25 ** 2
            diameter = CIRCLES[family][0][0]
            radius = diameter / 2
            ribbons = list(circle_blades(family, diameter, 1731))
            middle = sum(math.hypot(*root(r)) <= .5 * radius for r in ribbons) / (math.pi * (.5 * radius) ** 2)
            with self.subTest(family=family):
                self.assertTrue(.75 * tile_density <= middle <= 1.25 * tile_density,
                                f'{middle:.0f} against {tile_density:.0f} blades per m²')
                _, faces, _, _ = mesh_data(family, (diameter, diameter), 1731, shape='circle')
                self.assertLessEqual(2 * len(faces) / (math.pi * radius ** 2), 140000)

    def test_clumps_sink_like_the_tiles_and_keep_their_vertex_colours(self):
        for family, sizes in CIRCLES.items():
            diameter = sizes[-1][0]
            with self.subTest(family=family):
                vertices, faces, uvs, colors = mesh_data(family, (diameter, diameter), 1731, shape='circle')
                self.assertAlmostEqual(min(v[2] for v in vertices), -CIRCLE_SINK[family])
                self.assertAlmostEqual(min(c[0] for c in colors), 0)
                self.assertAlmostEqual(max(c[0] for c in colors), 1)
                self.assertAlmostEqual(min(uv[1] for uv in uvs), 0)
                self.assertAlmostEqual(max(uv[1] for uv in uvs), 1)
                self.assertEqual(len(vertices), len(uvs))
                self.assertEqual(len(vertices), len(colors))

    def test_round_variants_are_repeatable_and_distinct(self):
        first = list(circle_blades('Rough', .15, 1731))
        self.assertEqual(first, list(circle_blades('Rough', .15, 1731)))
        self.assertNotEqual(first, list(circle_blades('Rough', .15, 1732)))

    def test_only_fairway_and_rough_have_round_clumps(self):
        with self.assertRaises(ValueError):
            mesh_data('Collar', (.2, .2), 1731, shape='circle')
        with self.assertRaises(ValueError):
            mesh_data('Fairway', (.2, .1), 1731, shape='circle')
        with self.assertRaises(ValueError):
            mesh_data('Fairway', (.2, .2), 1731, shape='hexagon')


if __name__ == '__main__':
    unittest.main()
