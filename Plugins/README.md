# Plugins

- [`OpenLaunchMonitor/`](OpenLaunchMonitor/README.md): launch-monitor input (Square
  Home over Bluetooth LE on Windows and Linux, Open Connect connector apps over TCP, plus replay shots).
- [`OpenFairwayPhysics/`](OpenFairwayPhysics/README.md): native golf ball physics (fitted
  flight, impact, roll, greens and cups), with a ball actor that uses Chaos scene queries for contact.
- [`OpenGolfCourse/`](OpenGolfCourse/README.md): reusable course kit. Surface materials
  declare OpenFairway surfaces through physical materials; it also has a waving flagstick,
  a marked golf ball and turf grass, with editable Blender sources.
- [`OpenGolfSavanna/`](OpenGolfSavanna/README.md): the shared open-licence art every course uses: cut turf, desert
  ground, trees, tee markers and pond water.
- [`OpenGolfEnvironment/`](OpenGolfEnvironment/README.md): reusable sun, sky, clouds and morning mist.
- [`OpenGolfOnline/`](OpenGolfOnline/Docs/Integration.md): sign-in, secure sessions and the shared player API; see
  also [Shared accounts](../Docs/OnlineIntegration.md).
- [`OpenGameUpdate/`](OpenGameUpdate/README.md): in-game updates from GitHub Releases (check, verified
  download, installer start). No UI or game code; the game draws the update screen.
- `OpenHash/`: SHA-256 of memory and of files (`OpenHash/Sha256.h`), the engine having no portable one. The game
  updates check their installers with it, and course packs their files.
- `OpenGolfLinuxDLSS/`: the native Vulkan DLSS backend for Linux. It links NVIDIA's SDK only when
  `UOPENGOLF_DLSS_SDK` points at it; otherwise the Linux build offers TSR only (see
  [Runner setup](../Docs/Releases.md#runner-setup)).
- `TrainingRange/`: the Training map, built from the practice range at Club Campestre San José. It ships with the base
  game, so it uses nothing from a course pack (see [Training range](../Docs/CourseDesign/training_range.md) and
  [notices](TrainingRange/NOTICE.md)).
- `HunterRanch/` and `CampestreSanJose/`: the Hunter Ranch and Club Campestre San José courses, each shipped as a
  downloadable course pack (see [Course Designer](../Docs/CourseDesign/course_designer.md),
  [Club Campestre San José](../Docs/CourseDesign/campestre_san_jose.md), and the notices of
  [Hunter Ranch](HunterRanch/NOTICE.md) and [Campestre](CampestreSanJose/NOTICE.md)).

Most plugin READMEs link to their usage, technical reference and limitations; OpenGolfOnline keeps its guide in
`Docs/Integration.md`. See [architecture](../Docs/Architecture.md) for how they fit together.

`Plugins/NVIDIA/` is a local, ignored copy of NVIDIA's Windows DLSS plugin, installed by `install_windows_dlss.py`.
Restricted packs are never committed or put in Git LFS.
