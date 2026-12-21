# SPDX-License-Identifier: MIT
"""Install the pinned NVIDIA UE plugin into the project's ignored plugin directory."""

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
from zipfile import ZipFile


SHA256 = "adeeb59b9635794e05252438bf01307bf8a629769e8f0517237363f690bb380c"
PLUGINS = {"DLSS", "StreamlineNGXCommon"}

# UE 5.9 requires format arguments to match the integer width and rejects scoped enums.
FORMAT_FIXES = {
    "Plugins/DLSS/Source/DLSSBlueprint/Private/DLSSLibrary.cpp": (
        (b"invalid DLSSMode enum value (%d)", b"invalid DLSSMode enum value (%lld)"),
        (b'code"), InDLSSQualityMode);', b'code"), int32(InDLSSQualityMode));'),
        (b'%u "), DLSSModule->QueryDLSSSRSupport());', b'%u "), uint32(DLSSModule->QueryDLSSSRSupport()));'),
    ),
    "Plugins/DLSS/Source/DLSS/Private/DLSSUpscaler.cpp": (
        (b"%u is not a valid Quality mode", b"%d is not a valid Quality mode"),
        (b'Quality mode"), DLSSQualityMode);', b'Quality mode"), int32(DLSSQualityMode));'),
        (b"GetMaxUpsampleResolutionFraction(), DLSSQualityMode);",
         b"GetMaxUpsampleResolutionFraction(), int32(DLSSQualityMode));"),
        (b'Quality mode"), Quality);', b'Quality mode"), int32(Quality));'),
    ),
}


def install(archive: Path, destination: Path) -> None:
    with archive.open("rb") as source:
        if hashlib.file_digest(source, "sha256").hexdigest() != SHA256:
            raise ValueError("Expected the pinned NVIDIA DLSS 8.9.0 archive.")

    with ZipFile(archive) as package:
        members = set(package.namelist())
        for plugin in PLUGINS:
            if f"Plugins/{plugin}/{plugin}.uplugin" not in members:
                raise ValueError(f"The NVIDIA archive is missing {plugin}.")

        for member in package.infolist():
            parts = PurePosixPath(member.filename).parts
            if member.is_dir() or len(parts) < 3 or parts[0] != "Plugins" or parts[1] not in PLUGINS:
                continue
            if parts[2] == "Intermediate" or parts[2:4] == ("Binaries", "Win64"):
                continue
            output = destination.joinpath(*parts[1:])
            if not output.resolve().is_relative_to(destination.resolve()):
                raise ValueError(f"Invalid path in NVIDIA archive: {member.filename}")
            output.parent.mkdir(parents=True, exist_ok=True)
            with package.open(member) as source:
                if parts[2:] == (f"{parts[1]}.uplugin",):
                    descriptor = json.load(source)
                    # UnrealBuildTool rebuilds the modules for the current engine.
                    descriptor.pop("EngineVersion", None)
                    # Discover the installed project plugin without a packaged optional reference.
                    descriptor["EnabledByDefault"] = True
                    descriptor["SupportedTargetPlatforms"] = ["Win64"]
                    output.write_text(json.dumps(descriptor, indent=4) + "\n", encoding="utf-8")
                elif member.filename in FORMAT_FIXES:
                    contents = source.read()
                    for original, replacement in FORMAT_FIXES[member.filename]:
                        contents = contents.replace(original, replacement)
                    output.write_bytes(contents)
                else:
                    with output.open("wb") as target:
                        shutil.copyfileobj(source, target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    install(args.archive, Path(__file__).resolve().parents[2] / "Plugins" / "NVIDIA")
