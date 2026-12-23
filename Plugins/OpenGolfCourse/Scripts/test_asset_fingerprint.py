# SPDX-License-Identifier: MIT
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import asset_fingerprint as fp


class Asset:
    """An Unreal object as the builders see it: a path and editor properties."""

    def __init__(self, path, **properties):
        self.path, self.properties = path, properties

    def get_path_name(self):
        return self.path

    def get_editor_property(self, name):
        if name not in self.properties:
            raise Exception(f"no property {name}")
        return self.properties[name]


class Struct:
    """An Unreal struct: to_tuple gives its fields at full precision; its text carries the address."""

    def __init__(self, *fields):
        self.fields = fields

    def to_tuple(self):
        return self.fields

    def __str__(self):
        return f"<Struct 'Value' (0x{id(self):016X}) {{rounded}}>"


def instance(value=0.3, texture="/Game/T_Field.T_Field", parent="/Game/M_Turf.M_Turf"):
    return Asset("/Game/MI_Tee.MI_Tee", parent=Asset(parent),
                 scalar_parameter_values=[Struct(Struct("Height", 0, -1), value)],
                 vector_parameter_values=[Struct(Struct("Tint", 0, -1), Struct(1.0, 0.5, 0.25, 1.0))],
                 texture_parameter_values=[Struct(Struct("Field", 0, -1), Asset(texture))],
                 base_property_overrides=Struct(False, 0.3333))


class InstanceTest(unittest.TestCase):
    def key(self, mi, switches=(("UseMowing", True),)):
        return fp.fingerprint(fp.instance_state(mi, switches))

    def test_the_same_settings_give_the_same_key_whatever_the_addresses(self):
        self.assertEqual(self.key(instance()), self.key(instance()))

    def test_a_key_is_40_hex_digits(self):
        self.assertRegex(self.key(instance()), r"^[0-9a-f]{40}$")

    def test_a_value_changed_below_display_precision_changes_the_key(self):
        self.assertNotEqual(self.key(instance(0.3)), self.key(instance(0.3000001)))

    def test_a_new_texture_parent_or_switch_changes_the_key(self):
        base = self.key(instance())
        self.assertNotEqual(self.key(instance(texture="/Game/T_Other.T_Other")), base)
        self.assertNotEqual(self.key(instance(parent="/Game/M_Other.M_Other")), base)
        self.assertNotEqual(self.key(instance(), (("UseMowing", False),)), base)

    def test_a_property_the_engine_lacks_is_left_out(self):
        self.assertEqual([name for name, _ in fp.instance_state(Asset("/Game/MI.MI"), ())], ["static_switches"])


class TextureTest(unittest.TestCase):
    def test_the_source_and_each_setting_count(self):
        texture = Asset("/Game/T.T", srgb=False, compression_settings="TC_MASKS", address_x="TA_CLAMP")
        base = fp.fingerprint(fp.texture_state(texture, "abc"))
        self.assertEqual(fp.fingerprint(fp.texture_state(texture, "abc")), base)
        self.assertNotEqual(fp.fingerprint(fp.texture_state(texture, "abd")), base)
        texture.properties["srgb"] = True
        self.assertNotEqual(fp.fingerprint(fp.texture_state(texture, "abc")), base)


class SourceKeyTest(unittest.TestCase):
    def test_the_file_content_and_the_import_options_count_not_its_time(self):
        with TemporaryDirectory() as folder:
            path = Path(folder) / "mask.tga"
            path.write_bytes(b"texels")
            key = fp.source_key(path)
            path.write_bytes(b"texels")
            self.assertEqual(fp.source_key(path), key)
            self.assertNotEqual(fp.source_key(path, "mesh"), key)
            path.write_bytes(b"texelz")
            self.assertNotEqual(fp.source_key(path), key)


class UnchangedTest(unittest.TestCase):
    def test_only_a_saved_asset_with_the_same_key_is_unchanged(self):
        self.assertTrue(fp.unchanged("k", "k", on_disk=True))
        self.assertFalse(fp.unchanged("k", "j", on_disk=True))
        self.assertFalse(fp.unchanged("k", "k", on_disk=False))
        self.assertFalse(fp.unchanged(None, None, on_disk=True))
        self.assertFalse(fp.unchanged("k", "", on_disk=True))


if __name__ == "__main__":
    unittest.main()
