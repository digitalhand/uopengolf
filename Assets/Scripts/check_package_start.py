# SPDX-License-Identifier: MIT
"""Fail closed unless a game start log shows the startup map loaded without a crash."""
import argparse
from pathlib import Path
import re
import sys

STARTUP_MAP = "/TrainingRange/Course/L_TrainingRange"
CRASH_MARKERS = ("Fatal error", "Assertion failed", "Unhandled Exception", "appError called")
# Content the game loads only by a C++ path, which the cook silently drops. The startup map has the sea and Training's
# golf bag, so each of these is loaded, and its warning logged, while the start check runs:
# - the wind HUD (AUOpenGolfHUD::RefreshTheme);
# - FXS_WaterSplash and the Water plugin's ripple simulation (UOpenGolfWaterEffects), including a cooked simulation
#   whose Blueprint fields no longer match the names the game sets;
# - the Training golf bag's mesh (ATrainingGolfBag::LoadMesh);
# - whatever UOpenGolfSharedAssets preloads as the game starts, the target rings' and green grid's materials among them.
MISSING_CONTENT_MARKERS = (
    "Wind indicator widget",
    "water entries will not splash",
    "water entries will splash without rings",
    "No golf bag mesh at",
    "LogOpenGolfSharedAssets: Warning: Shared asset",
)


def validate_start_log(path, map_path=STARTUP_MAP, *, require_dlss=False):
    """Raise ValueError unless the log shows a clean start with the required features."""
    log = Path(path)
    if not log.is_file():
        raise ValueError(f"Start log not found: {log}")
    text = log.read_text(encoding="utf-8", errors="replace")
    if not text.strip():
        raise ValueError(f"Start log is empty: {log}")
    # A crash after the map loaded still fails, so check the crash markers first.
    for marker in CRASH_MARKERS:
        if marker in text:
            raise ValueError(f"Start log contains '{marker}': {log}")
    for marker in MISSING_CONTENT_MARKERS:
        if marker in text:
            raise ValueError(f"Start log shows uncooked content ('{marker}'): {log}")
    if not re.search(r"Took [0-9.]+ seconds to LoadMap\(" + re.escape(map_path) + r"\)", text):
        raise ValueError(f"Start log never reached LoadMap({map_path}): {log}")
    if require_dlss and not re.search(r"LogPluginManager: Mounting Project plugin DLSS\s*$", text, re.MULTILINE):
        raise ValueError(f"Start log never mounted the NVIDIA DLSS plugin: {log}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_log", type=Path)
    parser.add_argument("--require-dlss", action="store_true")
    args = parser.parse_args()
    try:
        validate_start_log(args.game_log, require_dlss=args.require_dlss)
    except ValueError as error:
        print(error, file=sys.stderr)
        sys.exit(1)
    print(f"Package start check passed: {args.game_log}")
