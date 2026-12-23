# SPDX-License-Identifier: MIT
"""Engine-free checks for accepting and rejecting a packaged game's start log."""
from pathlib import Path
import tempfile
import unittest

from Assets.Scripts.check_package_start import validate_start_log


INIT = "LogInit: Display: Starting Game.\n"
LOADED = "[2026.10.17-12.00.00:000][  0]LogLoad: Took 0.41 seconds to LoadMap(/TrainingRange/Course/L_TrainingRange)\n"


class PackageStartLogTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.path = Path(self.directory.name) / "Game.log"

    def write(self, text):
        self.path.write_text(text, encoding="utf-8")

    def test_accepts_clean_start(self):
        self.write(INIT + LOADED)
        validate_start_log(self.path)

    def test_requires_dlss_when_requested(self):
        self.write(INIT + "LogPluginManager: Mounting Project plugin StreamlineNGXCommon\n" + LOADED)
        with self.assertRaisesRegex(ValueError, "DLSS plugin"):
            validate_start_log(self.path, require_dlss=True)
        self.write(INIT + "LogPluginManager: Mounting Project plugin DLSS\n" + LOADED)
        validate_start_log(self.path, require_dlss=True)

    def test_rejects_missing_map_marker(self):
        self.write(INIT)
        with self.assertRaisesRegex(ValueError, "LoadMap"):
            validate_start_log(self.path)

    def test_rejects_crash_markers(self):
        for marker in ("Fatal error", "Assertion failed", "Unhandled Exception", "appError called"):
            with self.subTest(marker=marker):
                self.write(INIT + LOADED + f"LogCore: Error: {marker}: something broke\n")
                with self.assertRaisesRegex(ValueError, marker):
                    validate_start_log(self.path)

    def test_rejects_uncooked_wind_widget(self):
        self.write(INIT + LOADED + "LogUOpenGolfHUD: Error: Wind indicator widget /Game/UOpenGolf/UI/WBP_WindIndicator."
                   "WBP_WindIndicator_C did not load; the wind HUD is hidden.\n")
        with self.assertRaisesRegex(ValueError, "uncooked content"):
            validate_start_log(self.path)

    def test_rejects_uncooked_water_and_bag(self):
        lines = {
            "splash": "LogOpenGolfWater: Warning: /OpenGolfCourse/Water/FXS_WaterSplash.FXS_WaterSplash is missing: water "
                      "entries will not splash. Build it with course_water.splash().",
            "ripple sim": "LogOpenGolfWater: Warning: /Water/FluidSimulation/Blueprints/BP_FluidSim_01.BP_FluidSim_01_C is "
                          "missing: water entries will splash without rings.",
            "ripple fields": "LogOpenGolfWater: Warning: The ripple simulation is missing fields this sets "
                             "(FluidForceImpulse.ForceRadius): water entries will splash without rings.",
            "golf bag": "LogTrainingGolfBag: Warning: No golf bag mesh at /OpenGolfCourse/GolfBag/SM_GolfBag.SM_GolfBag; "
                        "TrainingGolfBag shows none.",
        }
        for name, line in lines.items():
            with self.subTest(name):
                self.write(INIT + LOADED + line + "\n")
                with self.assertRaisesRegex(ValueError, "uncooked content"):
                    validate_start_log(self.path)

    def test_rejects_an_uncooked_shared_asset(self):
        """UOpenGolfSharedAssets preloads the target rings' and green grid's materials, which warn nowhere else."""
        self.write(INIT + LOADED + "LogOpenGolfSharedAssets: Warning: Shared asset /Game/UOpenGolf/Effects/M_TargetRingLine."
                   "M_TargetRingLine did not load: it is missing, or the cook left it out.\n")
        with self.assertRaisesRegex(ValueError, "uncooked content"):
            validate_start_log(self.path)

    def test_rejects_other_map(self):
        self.write(INIT + "LogLoad: Took 0.41 seconds to LoadMap(/Game/Other)\n")
        with self.assertRaises(ValueError):
            validate_start_log(self.path)

    def test_rejects_missing_or_empty_file(self):
        with self.assertRaises(ValueError):
            validate_start_log(self.path)
        self.write("")
        with self.assertRaises(ValueError):
            validate_start_log(self.path)


if __name__ == "__main__":
    unittest.main()
