# SPDX-License-Identifier: MIT
"""Export the Poly Haven (CC0) Leafy Grass maps: the ground under every course's rough blades.

    python3 Plugins/OpenGolfSavanna/Scripts/FetchPolyHaven.py leafy_grass
    blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportLeafyGrass.py -- [--art-root DIR]

Outputs go to Saved/AssetImport/OpenGolfSavanna/Grass: 8-bit copies of the 2K colour and normal maps, and
export.json for ImportSavannaAssets.py. The savanna ground (BuildSavannaGround.py) samples them.
"""
from pathlib import Path
import json
import os
import sys

import bpy

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[3]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / "Plugins/OpenGolfCourse/Scripts"))
import export_rules as rules
import png8
from art_root import art_root

ASSET = "leafy_grass"
OUT = PROJECT / "Saved/AssetImport/OpenGolfSavanna/Grass"


def export_texture(source, role):
    if not source.exists():
        raise RuntimeError(f"Texture missing: {source}; run FetchPolyHaven.py {ASSET}")
    colour = rules.is_colour(role)
    image = png8.load(str(source), colour)
    if colour:
        png8.premultiply(image)
    size = rules.export_size(*image.size, rules.EXPORT_LIMITS[role])
    if tuple(image.size) != size:
        image.scale(*size)
    target = OUT / "textures" / (source.stem + ".png")
    target.parent.mkdir(parents=True, exist_ok=True)
    png8.save(image, target, colour)
    bpy.data.images.remove(image)
    return str(target)


def export():
    maps = art_root() / f"PolyHaven/{ASSET}/maps"
    sources = {"albedo": maps / f"{ASSET}_diff_2k.png", "normal": maps / f"{ASSET}_nor_gl_2k.png"}
    layer = {role: export_texture(path, role) for role, path in sources.items()}
    manifest = {"licence": "CC0 1.0 (Poly Haven)", "normal_convention": "OpenGL", "category": "Ground/LeafyGrass", "meshes": [],
                "materials": {ASSET: {"kind": "textures", "category": "Ground/LeafyGrass", "layers": [layer],
                                      "sources": {role: str(path) for role, path in sources.items()}}}}
    (OUT / "export.json").write_text(json.dumps(manifest, indent=2))
    print("LEAFY_GRASS_EXPORT_COMPLETE", layer)


if __name__ == "__main__":
    try:
        export()
    except Exception:
        import traceback
        traceback.print_exc()
        sys.stdout.flush()
        os._exit(1)
    sys.stdout.flush()
    os._exit(0)
