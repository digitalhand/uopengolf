# Testing

Run checks for the behavior you changed. Extend an existing suite when possible;
add a test only when it protects a distinct failure. Avoid tests that simply repeat
implementation details. Keep the physics pins and meaningful regression cases.

## Before running Unreal

Build the matching editor configuration. Development builds do not update DebugGame
modules. Run only one editor, including automation processes. Let the owner close an
interactive editor before starting an automated one. Use the Training map:
`/TrainingRange/Course/L_TrainingRange`.

## Headless checks

Set `UE_ROOT` and run from the repository root:

```bash
bash Assets/Scripts/ue.sh build
bash Assets/Scripts/ue.sh build --config DebugGame   # only for the DebugGame editor
bash Assets/Scripts/ue.sh smoke
bash Assets/Scripts/ue.sh test --filter UOpenGolf.Range.AutoReset
```

On Windows, use `Assets/Scripts/ue.ps1 Build`, `Smoke`, or `Test -Filter <prefix>` through
PowerShell. Headless runs use NullRHI, so they do not validate rendering. Automation passes
`-NoMainMenu` to enter Play directly and use default preferences. Reports and
logs go to a fresh directory under `Saved/Automation/`. The report must contain
matching completed tests; an empty or failed run is not a pass.

| Changed behavior | Existing suite |
| --- | --- |
| Startup | `UOpenGolf.Smoke` |
| Flight, bounce, roll, stimp or contact | `UOpenGolf.Physics` (its `GameplayPins` must not move unless the physics is meant to change) and the affected range integration tests |
| Turf roll or flight accuracy against reference shots | Needs the local reference data ([Assets/Data](../Assets/Data/README.md#where-the-data-lives)): `python Assets/Scripts/shot_compare.py --build --check-baseline <local data>/baselines/pre_contact_20261116.csv`, then `python Assets/Scripts/carry_audit.py --before <earlier results.csv>`; see [physics accuracy scripts](Development.md#physics-accuracy-scripts) |
| Training games and finished balls | `UOpenGolf.Range.TrainingGames`, and `UOpenGolf.Training.Scoring` for the scoring rules alone. In rendered Play, `UOpenGolf.Visual.RangeHudControls` opens the game picker and drill dialog, and `UOpenGolf.Visual.TrainingTarget` captures tee, target and moving-camera views. |
| Input, shot recording, reset or scoring | Relevant tests under `UOpenGolf.Range` |
| Bluetooth or Open Connect | `UOpenGolf.LaunchMonitor`; hardware checks remain separate |
| Terrain, flag cloth or vegetation wind | `UOpenGolf.Course` and `UOpenGolf.Range.Terrain` |
| Module layout: editor tools, and course content named by shared code | `python -B -m unittest Assets.Scripts.test_module_layout` (the editor tools are in `UOpenGolfEditor`, which only the editor target builds; the course plugin's C++ names no course's content), `UOpenGolfEditor.Module` (the Course Designer tab and the wind indicator command are registered) and `UOpenGolf.Course.BoundaryRebuildButton` (Rebuild Training Surfaces goes through the boundary subsystem, which runs the script `DefaultEditor.ini` names) |
| Numbers and names shared by the C++ and the course scripts | `python -B -m unittest test_course_constants test_asset_naming` from `Plugins/OpenGolfCourse/Scripts` (`course_constants.py` holds the tile size and the splash drops' gravity and drag as the C++ defines them, and no script or C++ file keeps its own copy; `asset_naming.py` gives the names in `naming_cases.json`) and `UOpenGolf.Course.AssetNames` (`OpenGolfAssetNames.h` gives the same names) |
| The game mode's and player controller's parts (round, play rules, recording, camera, ball placement, aim, screens) | Without a world: `UOpenGolf.Course.Play.CourseRound`, `.PlayRules`, `.PlayerAim` and `.NamedRules`, `UOpenGolf.Range.ShotRecordingComponent`, `.ShotCameraComponent` and `.BallPlacementComponent`, and `UOpenGolf.Menu.PlayerScreens`. In play: `UOpenGolf.Course`, `UOpenGolf.Range`, `UOpenGolf.Menu`, `UOpenGolf.Camera`, `UOpenGolf.Minimap` (`UOpenGolf.Range.CupZoomCamera` follows the camera), and with rendering `UOpenGolf.Visual.CourseScorecard` and `.CourseBrowser` |
| Content names, folders or actor labels (any new or renamed asset) | `python3 Assets/Scripts/check_content_names.py` and `UOpenGolf.Content.Naming`; see [Content naming](ContentNaming.md) |
| Course definitions, round scoring or travel | `UOpenGolf.Course` (its `Catalog` test checks Hunter Ranch's definition) and `UOpenGolf.Range.HolePlay`. Use `UOpenGolf.Visual.CourseBrowser` for rendered browser coverage. |
| Club House (player tees, green speed slider, course information, wind, picked holes, scorecard) | `UOpenGolf.Course.Play.RoundSetup` (headless rules and the wind roll), `UOpenGolf.Menu.RoundSetup` (the page through its buttons), `UOpenGolf.Course.HunterRanch.BackNine`, `.PickedHoles` and `.RolledWind` (Play), and with rendering `UOpenGolf.Visual.CourseBrowser` (800×600 through 2560×1080, resizing across the column breakpoint, equal footer buttons, large-text Hunter Ranch captures, and starting its back nine) |
| Hunter Ranch's map | `UOpenGolf.Course.HunterRanch` (Play) and, with rendering, `UOpenGolf.Visual.HunterRanch` |
| Club Campestre San José's map | `UOpenGolf.Course.CampestreSanJose` (`.Round`, `.PracticeRange` and `.Surroundings`) and, with rendering, `UOpenGolf.Visual.CampestreSanJose` |
| Turf blades placed while playing (the streamer, its loading stage, the next tee) | `UOpenGolf.Course.TurfStreamer.Squares` (which squares, in what order, which are kept), `UOpenGolf.Course.CampestreSanJose.TurfStreamer` (a hole's squares: time, the 5 ms tick, release, the next tee, the grass switch), `UOpenGolf.Course.CampestreSanJose.RuntimeTurf` (every blade of hole 1 against the editor's bake), `UOpenGolf.Range.TurfHolePath`, `UOpenGolf.Loading`, `UOpenGolf.Course.PackagedDownload` in a packaged game (`check_course_install.py`: the presets cooked with the base game, blades placed round the first tee) and, with rendering, `UOpenGolf.Visual.CampestreRuntimeTurf` (the loading screen waits for the blades; no pop-in on the tee, flying the hole, or across the longest hole change; it writes `Saved/Screenshots/RuntimeTurf/results.json`). Python: `test_course_recipe_turf.py` and `test_course_turf.py` (the recipe's `"blades"`) |
| Water and the ball in it | `UOpenGolf.Physics.Water`, `UOpenGolf.Course.Water`, `UOpenGolf.Range.WaterHazard` and `UOpenGolf.Course.HunterRanch.Water` (both on Hunter Ranch's lake) and, with rendering, `UOpenGolf.Visual.WaterPond` |
| Course building scripts | `python3 -m unittest discover -s Plugins/OpenGolfCourse/Scripts -p 'test_*.py'` (layout, elevation, folders, the committed layout snapshot) |
| Group turns and scorecards | `UOpenGolf.Course.Play.Scorecard` checks turn order, scoring marks and player stats. `UOpenGolf.Course.GroupTurns` plays two golfers through a timed handoff and a swing during the post-rest pause. `UOpenGolf.Visual.CourseScorecard` renders the card, stats and rankings at 800×600 and 1920×1080 with four golfers and at 1280×600 with two, and checks that Stats is as wide as the card and fits wherever the card does. |
| Settings pages and saving (which row is on which page, save on change, Reset All, Browse-only folders, the display name) | `UOpenGolf.Menu.GameSettings`, `UOpenGolf.Menu.PlayerProfile` and `UOpenGolf.Menu.PreferenceValidation` (headless; their saving steps run only with `-NoMainMenu`), `OpenGolf.Online.PanelHeading`, and with rendering `UOpenGolf.Visual.RangeHudControls` |
| Fast-forward (Space and Auto fast-forward) | `UOpenGolf.Course.Play.FastForward` (tap and hold rules), `UOpenGolf.Course.Play.AutoFastForward` (the delay and the green), `UOpenGolf.Range.FastForward` and `UOpenGolf.Range.AutoFastForward` (Play; the latter changes preferences only with `-NoMainMenu`), `UOpenGolf.Menu.PreferenceValidation` (the delay setting), `UOpenGolf.Range.FrameRates` (the dilated step cap) and `UOpenGolf.Range.InputBindings` |
| Fairway speed or Gimmie choices | `UOpenGolf.Physics.FairwayStimp`, `UOpenGolf.Menu.PreferenceValidation` and `UOpenGolf.Menu.GimmieScoring` |
| Hole minimap | `UOpenGolf.Minimap` covers framing, ground fields, compositing and labels headlessly. Its `RenderedClick` test uses rendering to check that a click aims at the selected point. `UOpenGolf.Range.Aim` checks the map's target. |
| Aim and camera (A/D and Left/Right turn rates, the full turn, the camera behind the aim) | `UOpenGolf.Course.Play.Rules` (tap, ramp and sweep rates, the aim label), `UOpenGolf.Range.Aim` (Play: turning past 180°, the tee camera on the turned line, launch along the aim) and `UOpenGolf.Minimap.RenderedClick` |
| Shared assets kept across travel (wind widget, ring and trail materials, water splash and ripples) | `UOpenGolf.Loading.SharedAssets` (travels Training to Hunter Ranch and fails if one is read from disk again), and `python -B -m unittest Assets.Scripts.test_check_package_start` for the packaged start check |
| Out-of-bounds lines and stakes | `UOpenGolf.Course.OutOfBounds` (lines, drops, penalties) and `UOpenGolf.Course.OutOfBoundsGround` (stakes and points on the ground, and at a terrain's edge) |
| Built-in player avatars | `UOpenGolf.Profile.Avatars` with `-Rendered` (headless, the textures have no size), and `python -B -m unittest Assets.Scripts.test_fetch_fluent_emoji` for the download pins |
| In-game updates | `OpenGameUpdate` (run with `-Filter OpenGameUpdate`), and `OpenHash` for the SHA-256 both updates and course packs check; the installer by hand, see [In-game updates](Releases.md#in-game-updates) |
| Course packs (cook, catalog, publishing, install) | `python3 -B -m unittest Assets.Scripts.test_course_catalog Assets.Scripts.test_package_course Assets.Scripts.test_publish_course Assets.Scripts.test_check_course_install` and `UOpenGolf.Course.CatalogAddress` (the packaged host address). The package workflows run `check_course_install.py` on every package, and against the live host for version tags; see [Course packs](Releases.md#course-packs) |
| Ubuntu packaging | `python3 -B -m unittest Assets.Scripts.test_build_deb Assets.Scripts.test_check_package_runner`; requires `dpkg-deb` |

For Ubuntu package installation checks, run `Assets/Scripts/check_deb_install.sh` only inside
a disposable Ubuntu 24.04 Docker container. Mount this checkout read-only at `/src`, the
directory containing the `.deb` read-only at `/packages`, and a report directory at `/reports`.
Run `bash /src/Assets/Scripts/check_deb_install.sh /packages/UOpenGolf-<version>-Linux-amd64.deb`.
The check installs dependencies inside the container, tests upgrades and removal with small
fixtures, then installs the real game and starts it as an ordinary user for 60 seconds with
NullRHI. It checks all shipped ELF dependencies, validates the AppStream metadata and checks
that AppStream links it to the package. It also preserves sample user settings through
removal and purge. Graphical installation and menu launch require a separate desktop check.

Install the script-test dependencies into your Python environment, then discover each
suite from the repository root (`python` can replace `python3` on Windows):

```bash
python3 -m pip install -r Assets/Scripts/requirements-test.txt
python3 -m unittest discover -s Assets/Scripts -p 'test_*.py'
python3 -m unittest discover -s Plugins/OpenGolfCourse/Scripts -p 'test_*.py'
python3 -m unittest discover -s Plugins/OpenGolfSavanna/Scripts -p 'test_*.py'
python3 -m unittest discover -s Plugins/OpenGolfSavanna/Scripts/blender -p 'test_*.py'
```

These tests exercise helpers without importing assets or rebuilding the map. The course layout, elevation and backdrop
tests need GDAL's Python bindings and are skipped without them; tests of the Linux update script and installers are
skipped on Windows or without their tools. On GitHub, the package workflows run only the release-script tests and the map
building standard's, so run the rest locally.
The default filter, `UOpenGolf`, leaves out the plugins' own suites: run `OpenGameUpdate`, `OpenHash` and `OpenGolf.Online` by those
names. A full suite is useful after shared infrastructure changes; a focused suite is enough
for an isolated change once its results are understood.

## Rendered and hardware checks

`UOpenGolf.Visual.*`, `UOpenGolf.GreenGrid.Play`, `UOpenGolf.Minimap.Readback` and `UOpenGolf.Minimap.RenderedClick`
require rendering and are excluded from NullRHI runs. `UOpenGolf.Profile.Avatars` runs headless too, but fails there:
run it with `-Rendered`.
On Windows, run `.\Assets\Scripts\ue.ps1 Test -Filter UOpenGolf.Visual.CourseScorecard -Rendered` in PowerShell.
On Linux, `ue.sh test` always uses NullRHI. In a running editor with rendering enabled, enter
`Automation RunTests UOpenGolf.Visual.CourseScorecard` in the Output Log console.
Use the relevant rendered test and inspect its images. A successful screenshot request
alone is not visual evidence. `Assets/Scripts/check_range_render.py` runs range/flag captures
or tracer captures with `--shot-trail`.

Use `UOpenGolf.Visual.RangeTerrain` for terrain and vegetation stability. Compare
stationary Play sequences with grass on and off using `Assets/Scripts/grass_stability.py
--profile terrain`, then inspect slow camera motion. Keep the camera, resolution,
AA settings and editor layout fixed. See [Range assets](RangeAssets.md) for wind checks
and [phase status](PhasesStatus.md) for baseline measurements and pending acceptance.

Bluetooth hardware tests require an explicit device run. Replay success does not
establish connection, reconnect or shutdown behavior on hardware. Likewise, headless
package startup does not establish rendered performance.

## Evidence

Record the engine version, OS, selected tests, report location and any limits in
[phase status](PhasesStatus.md). Keep historical measurements dated. Do not use a result
from before a change as proof of that change.

This checkout uses UnrealBuildTool, including for `.Build.cs` and `.Target.cs` files.
