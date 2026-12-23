# Unreal Open Golf
Physics, Freedom, Golf! 

An open-source golf simulation game for Windows and Linux using Unreal Engine. We aim at being a fully open source, golf gaming simulation project. Contributors welcome, see [CONTRIBUTING.md](CONTRIBUTING.md) section. 

Supports the Square Home launch monitor over Bluetooth, and other launch monitors through Open Connect connector apps.

![Hole 17 at Club Campestre San José, by the sea](Assets/Images/campestre_san_jose.png)

## Contents

- [Get started](#get-started)
- [Publishing and updating courses](#publishing-and-updating-courses)
- [Guides](#guides)
- [Contributing](#contributing)
- [Licence](#licence)

## Get started

Install from [Releases](https://github.com/digitalhand/uopengolf/releases). Every install updates itself from the game.
- Native Ubuntu/Debian `.deb` package.
- Native Fedora/openSUSE `.rpm` package.
- Portable `.tar.gz` for any Linux distribution.
- Native .exe Windows 64 installation.

- For developers. All code and assets are fully open source, most using MIT license. See below [Build and editor setup](Docs/Development.md)

For toolchain and graphics requirements, see [Development](Docs/Development.md).

## Publishing and updating courses

Maintainers can publish a course for Windows and Linux against a compatible game release. Players open **Courses** to download or update it. To move installed courses to another drive, use **Settings → Data & system → Course data directory** and restart the game. See the [Course Designer publishing guide](Docs/CourseDesign/course_designer.md#7-package-and-publish) for registration, publishing and recovery.

## Guides

- [Playing, controls and recording](Docs/Playing.md)
- [Build and editor setup](Docs/Development.md)
- [Tests and validation](Docs/Testing.md)
- [CI and releases](Docs/Releases.md)
- [Architecture](Docs/Architecture.md) and [plugins](Plugins/README.md)
- [Shared accounts and online play](Docs/OnlineIntegration.md)
- [Course Designer](Docs/CourseDesign/course_designer.md) and [course design guides](Docs/CourseDesign/README.md)
- [Content naming and layout](Docs/ContentNaming.md)
- [Range assets](Docs/RangeAssets.md), [course turf recipe](Docs/CourseTurf.md), [turf boundaries](Docs/TurfBoundaries.md), [map building standard](Docs/CourseDesign/map_building_standard.md) and [Blender turf workflow](Docs/TurfWorkflow.md)
- Physics: [how it works](Plugins/OpenFairwayPhysics/Docs/Reference.md) and [accuracy against reference shots](Plugins/OpenFairwayPhysics/Docs/Accuracy.md)
- [Current status and remaining acceptance](Docs/PhasesStatus.md) and [asset licence roadmap](Docs/AssetLicenseRoadmap.md)

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md) for branches, code style, tests, asset rules and
the pull request checklist. In short: keep changes focused, run the checks for what you
changed, update the relevant guide, leave the physics pins (`UOpenGolf.Physics.GameplayPins`)
unchanged unless the physics is meant to change, and preserve existing asset licences.

## Licence

Original code, documentation and assets use the [MIT licence](LICENSE).
Unreal Engine and third-party assets retain their own licences. See
[Licensing](Docs/Licensing.md) and [third-party notices](THIRD_PARTY_NOTICES.md).
Only redistributable assets belong in this repository.
