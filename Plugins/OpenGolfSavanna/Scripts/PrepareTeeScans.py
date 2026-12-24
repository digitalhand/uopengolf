#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Prepare the worn tee's ground scans (tee_wear.SCANS) for Unreal. Needs NumPy and Pillow; run outside the editor:

    python3 Plugins/OpenGolfSavanna/Scripts/FetchPolyHaven.py withered_grass farm_soil
    python3 Plugins/OpenGolfSavanna/Scripts/FetchAmbientCG.py Grass004
    python3 Plugins/OpenGolfSavanna/Scripts/PrepareTeeScans.py

Each scan's colour becomes its ratio to its own mean, so the material can lay any tone over the scan's grain: a linear
value of tee_wear.SCAN_MEAN is the mean. Blotches broader than a patch are evened out, or their repeats would show.
Alpha holds the height, spread evenly over 0..1 (its rank), so a height blend covers the share its weight asks for.
ApplyCourseTurf.py --look imports the results from Saved/AssetImport/TeeWear.
"""
from pathlib import Path
import sys

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parents[1] / 'OpenGolfCourse/Scripts'))
import tee_wear as wear  # noqa: E402
from art_root import art_root  # noqa: E402

DESTINATION = HERE.parents[2] / wear.SCAN_FOLDER
LUMA = np.array([.2126, .7152, .0722])


def linear(srgb):
    return np.where(srgb <= .04045, srgb / 12.92, ((srgb + .055) / 1.055) ** 2.4)


def srgb(value):
    return np.where(value <= .0031308, value * 12.92, 1.055 * np.maximum(value, 1e-9) ** (1 / 2.4) - .055)


def blur(image, sigma):
    """Gaussian blur of a tiling (H, W) image, sigma in pixels."""
    fy, fx = np.fft.fftfreq(image.shape[0])[:, None], np.fft.rfftfreq(image.shape[1])[None]
    return np.fft.irfft2(np.fft.rfft2(image) * np.exp(-2 * (np.pi * sigma) ** 2 * (fx * fx + fy * fy)), image.shape)


def ratio(color, sigma, even, chroma):
    """Linear colour over its mean, with the brightness of blotches broader than sigma pixels evened out by even (0..1)
    and its colour differences kept by chroma (0..1)."""
    light = color @ LUMA
    broad = blur(light, sigma) / light.mean()
    grain = light / light.mean() / broad ** even
    tint = color / color.mean(axis=(0, 1)) / (light / light.mean())[..., None]
    result = grain[..., None] * (1 + (tint - 1) * chroma)
    return result / result.mean(axis=(0, 1))


def rank(height):
    """Height spread evenly over 0..1."""
    order = np.empty(height.size)
    order[np.argsort(height, axis=None, kind='stable')] = np.linspace(0, 1, height.size)
    return order.reshape(height.shape)


def sources(scan):
    """The scan's colour, DirectX normal and height files, where the fetch scripts put them."""
    if scan['source'] == 'Poly Haven':
        folder, asset = art_root(['--']) / 'PolyHaven' / scan['asset'] / 'maps', scan['asset']
        return [folder / f'{asset}_{role}_2k.jpg' for role in ('diff', 'nor_dx', 'disp')]
    folder = HERE.parents[2] / 'Saved/AssetImport' / scan['asset']
    return [folder / f"{scan['asset']}_2K-JPG_{role}.jpg" for role in ('Color', 'NormalDX', 'Displacement')]


def prepare(name, scan, destination=DESTINATION):
    color_file, normal_file, height_file = sources(scan)
    color = linear(np.asarray(Image.open(color_file).convert('RGB'), np.float64) / 255)
    height = np.asarray(Image.open(height_file).convert('F'), np.float64)
    if height.shape != color.shape[:2]:
        raise ValueError(f'{name}: height {height.shape} and colour {color.shape} differ in size')
    grain = ratio(color, .12 / scan['size_m'] * color.shape[1], scan['even'], scan['chroma'])
    # Heights are judged against their surroundings too, or a scan's slope would sink half of it.
    height = rank(height - blur(height, .12 / scan['size_m'] * color.shape[1]))
    pixels = np.dstack([srgb(np.clip(grain * wear.SCAN_MEAN, 0, 1)), height])
    destination.mkdir(parents=True, exist_ok=True)
    Image.fromarray((pixels * 255 + .5).astype(np.uint8), 'RGBA').save(destination / f'{name}_D.png')
    if name in wear.RELIEF_SCANS:
        Image.open(normal_file).convert('RGB').save(destination / f'{name}_N.png')
    lost = (grain * wear.SCAN_MEAN > 1).any(axis=2).mean()
    print(f'TEE_SCAN {name}: spread {(grain @ LUMA).std():.3f}, clipped {lost:.4%}')


if __name__ == '__main__':
    for scan_name, settings in wear.SCANS.items():
        prepare(scan_name, settings)
