# SPDX-License-Identifier: MIT
"""What a builder-made material instance or texture holds, as one key, so course_assets.save can leave an unchanged
asset alone.

Saving an asset whose content is the same still writes new bytes: every edit gives a material instance a new
LightingGuid and ParameterStateId, and every import gives a texture a new LightingGuid, which the instances that sample
it record (ReferencedTextureGuids). Each build of a course then wrote 15 turf assets again, new files for Git LFS each
time. The key covers what the builders set (parent, parameters, switches, overrides; a texture's source file and
settings) and none of those GUIDs; it is stored on the asset when it is saved, and a later save with the same key is
skipped. Other assets are saved as before: graph edits do not mark a package dirty, so only a full save is safe there.

No unreal import, so the rules run under plain Python tests.
"""
import hashlib
import re

# Properties a builder may set on a material instance besides its parameters; one the engine lacks is left out.
INSTANCE_PROPERTIES = ("parent", "base_property_overrides", "override_phys_material", "phys_material",
                       "override_subsurface_profile", "subsurface_profile")
PARAMETER_ARRAYS = ("scalar_parameter_values", "vector_parameter_values", "double_vector_parameter_values",
                    "texture_parameter_values", "texture_collection_parameter_values", "font_parameter_values",
                    "runtime_virtual_texture_parameter_values", "sparse_volume_texture_parameter_values")
TEXTURE_PROPERTIES = ("srgb", "compression_settings", "compression_no_alpha", "mip_gen_settings", "lod_group", "filter",
                      "address_x", "address_y", "max_texture_size", "flip_green_channel", "composite_texture",
                      "composite_texture_mode", "do_scale_mips_for_alpha_coverage", "alpha_coverage_thresholds")
ADDRESS = re.compile(r"\(0x[0-9A-Fa-f]+\)")


def plain(value):
    """value as plain data: an object by its path, a struct by its fields, a float at full precision."""
    if value is None or isinstance(value, (bool, int, float, str)):
        return value
    if isinstance(value, (list, tuple)):
        return [plain(item) for item in value]
    if hasattr(value, "get_path_name"):
        return value.get_path_name()
    if hasattr(value, "to_tuple"):
        return [plain(field) for field in value.to_tuple()]
    return ADDRESS.sub("", str(value))


def _properties(asset, names):
    state = []
    for name in names:
        try:
            value = asset.get_editor_property(name)
        except Exception:
            continue
        state.append((name, plain(value)))
    return state


def instance_state(instance, switches):
    """A material instance's settings; switches are its static switch values as (name, value) pairs."""
    return _properties(instance, INSTANCE_PROPERTIES + PARAMETER_ARRAYS) + [("static_switches", sorted(plain(list(switches))))]


def texture_state(texture, source):
    """A texture's settings and the key of the file it was imported from (source_key)."""
    return _properties(texture, TEXTURE_PROPERTIES) + [("source", source)]


def fingerprint(state):
    return hashlib.sha1(repr(state).encode("utf-8")).hexdigest()


def source_key(path, options=""):
    """The content of a file to import, with the options it is imported with; not its name or time."""
    digest = hashlib.sha1()
    with open(path, "rb") as handle:
        for block in iter(lambda: handle.read(1 << 20), b""):
            digest.update(block)
    digest.update(options.encode("utf-8"))
    return digest.hexdigest()


def unchanged(current, stored, on_disk):
    """True when a save would write nothing new: the asset is on disk and was saved with the key it has now."""
    return bool(current) and on_disk and current == stored
