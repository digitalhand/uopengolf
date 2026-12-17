# SPDX-License-Identifier: MIT
"""A course's turf from its site recipe, so a full build_course.py rebuild keeps it.

    "turf": {"surface_presets": {"rough": "/HunterRanch/Turf/Presets/DA_HunterRanch_TurfRough.DA_HunterRanch_TurfRough", ...},
             "mowing_collection": "/OpenGolfSavanna/CutTurf/Materials/MPC_TurfMowing",
             "native_sand": "Ground079L"}

A layout surface without an entry keeps the course kit's preset, which the base game always cooks
(/OpenGolfCourse in Config/DefaultGame.ini), so course packs can use it. native_sand picks the sand of a
bake_from_layout course's native ground from BuildSavannaGround.SANDS (Training's red sand when absent).
Pure Python, so it is tested without Unreal.
"""
import re

ASSET_PATH = re.compile(r"/[A-Za-z0-9_]+(?:/[A-Za-z0-9_]+)+(?:\.[A-Za-z0-9_]+)?")
SAND_NAME = re.compile(r"[A-Za-z][A-Za-z0-9_]*")


def _turf(recipe):
    turf = recipe.get("turf") or {}
    if not isinstance(turf, dict):
        raise ValueError('The recipe\'s "turf" must be an object')
    return turf


def _checked(path, what):
    if not isinstance(path, str) or not ASSET_PATH.fullmatch(path):
        raise ValueError(f"{what} must be a mounted content path such as /Course/Turf/Presets/DA_Name, not {path!r}")
    return path


def surface_presets(recipe, kit_paths):
    """{layout surface: preset path}: the recipe's turf presets over the course kit's."""
    overrides = _turf(recipe).get("surface_presets") or {}
    unknown = sorted(set(overrides) - set(kit_paths))
    if unknown:
        raise ValueError(f"Turf presets for unknown surfaces {unknown}; use {sorted(kit_paths)}")
    return {**kit_paths, **{surface: _checked(path, f"The {surface} preset") for surface, path in overrides.items()}}


def mowing_collection(recipe):
    """The material parameter collection the range writes the mowing direction into, or None."""
    path = _turf(recipe).get("mowing_collection")
    return _checked(path, "The mowing collection") if path is not None else None


def native_sand(recipe):
    """The sand the native ground uses (a BuildSavannaGround.SANDS name), or None for the default."""
    name = _turf(recipe).get("native_sand")
    if name is not None and not (isinstance(name, str) and SAND_NAME.fullmatch(name)):
        raise ValueError(f'The native sand must be a sand name such as "Ground079L", not {name!r}')
    return name
