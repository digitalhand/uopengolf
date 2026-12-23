# Phase status

## Anti-patterns, phase 8: loading once, and shared code free of one feature's content · 2026-12-22

Assets every world uses are now read once per game instead of on every travel. The out-of-bounds stakes find the
terrain once per rebuild. The player avatars are the game's own content, and course downloads check files without the
game updater.

### What changed

- **Shared assets.** `UOpenGolfSharedAssets` (OpenGolfCourse, a game-instance subsystem) starts loading in the
  background as the game starts and holds what it loaded until the game quits:
  - the course kit's water splash and ripple simulation, which it lists itself;
  - the wind indicator widget and the shot trail and target ring materials, which `UCourseLoadingSubsystem::Initialize`
    adds.

  The HUD, green grid, target rings and water effects take them with `UOpenGolfSharedAssets::Get<T>`. Before, each
  read them with `LoadObject` or `LoadSynchronous` in every world, and after a travel the garbage collector could
  have dropped them. A missing one logs `Shared asset ... did not load`, and `check_package_start.py` now fails a
  package whose start log has that line. That covers the two materials, which had no warning of their own.
- **Out of bounds.** `AOpenGolfOutOfBounds` found the terrain areas with an actor iterator for every stake and every
  line point. `FOpenGolfBoundsGround` now collects them once per rebuild or outline change; the heights are the same.
- **Avatars.** The 24 `T_Avatar_*` textures moved from `/OpenGolfSavanna/UI/Avatars` to `/Game/UOpenGolf/UI/Avatars`,
  unchanged. `/Game/UOpenGolf/UI` was already always cooked, so the Savanna cook entry went.
  - `FetchFluentEmoji.py`, `ImportAvatars.py` and their test moved to `Assets/Scripts`.
  - The licence moved to `LICENSES/MIT-fluentui-emoji.txt`, and the notice to `THIRD_PARTY_NOTICES.md`.
  - Saved preferences keep avatar ids, so profiles keep their pick.
- **SHA-256.** It moved from OpenGameUpdate (`GameUpdateHash.h`) to a new plugin, `OpenHash` (`OpenHash/Sha256.h`).
  Course downloads, the library move and the updater use it, and course packs no longer include the updater's headers.
- **Layout checks.** `test_module_layout.py` fails if course pack code includes the updater, or if game code loads
  anything from `/OpenGolfSavanna`.

### Rulings

- **Order:** SHA-256, out of bounds, shared assets, then avatars, smallest first.
- **The stakes keep their own loads.** The plan said the stakes would take their assets from the shared handle. Their
  loads run in `OnConstruction`, which a cooked game never runs: placed actors keep the assets the map saved. Only
  the editor runs those loads.
- **What is shared.** The plan named the wind widget, green grid, target rings, golf bag and stakes:
  - The golf bag left the list, because the Training map saves its mesh.
  - The water splash and ripple simulation joined it, because they were read the same way in every world.
  - Constructor finders, course definitions and previews, the avatars, construction-time water, ocean, environment and
    stake materials, and the wind material collection were reviewed and left: they load once, or only while editing.
- **The subsystem lives in OpenGolfCourse**, so the water effects can use it, and the game adds its own paths.
- **The test clears `RF_Standalone`.** The editor keeps every loaded asset, so "kept across travel" could not fail
  there. `UOpenGolf.Loading.SharedAssets` clears the flag on the shared packages and records any sync load of them
  during the travel.
- **The break showed a gap.** When the subsystem's hold was removed on purpose, the HUD lost its wind widget: the
  subsystem answered null for an asset it had listed but no longer held. It now reads such an asset again, once, and
  keeps it. Absent paths are remembered, so each warns once.
- **The out-of-bounds test pins today's heights.** It was written against the old code and passed there. Counting the
  terrain lookups would have needed a counter in the game code just for the test.
- **SHA-256 got its own plugin,** not a second module in OpenGameUpdate: course packs must not depend on the updater
  plugin at all.
- **No redirectors were kept for the avatars.** Nothing referenced the textures: the code loads them by path, and
  profiles store ids.

### Verified (Windows 11, UE 5.9)

- Each new test failed before its code existed and passes now:
  - `OpenHash.Sha256` and the layout check that course packs include nothing of the updater;
  - `UOpenGolf.Loading.SharedAssets` and `check_package_start`'s shared-asset case;
  - the avatar checks in `UOpenGolf.Profile.Avatars` (24 "is the game's own content" failures) and `test_module_layout`.
- `UOpenGolf.Course.OutOfBoundsGround` passed on the old code and passes on the new.
- Breaking the subsystem on purpose made `UOpenGolf.Loading.SharedAssets` fail on the wind widget, the ring material and
  the splash.
- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`, and the game target builds.
- Every `UOpenGolf` test, headless: 242 of 244 passed. The two failures were known before this phase:
  - `UOpenGolf.Profile.Avatars` fails headless (0×0 textures) and passes rendered.
  - `CampestreSanJose.TurfStreamer` failed its 5 ms tick check (slowest tick 9.65 ms).
- `OpenHash` 1 of 1 and `OpenGameUpdate` 7 of 7 passed.
- The four Python suites: 853 tests without a failure (21 skipped).
- **A fresh base cook with the new cook settings:**
  - It holds the 24 avatars.
  - Its start log shows both shared lists loaded with none missing (514 ms), and `check_package_start.py` passes.
  - `package_course.py` cooks Hunter Ranch (137 MB) and Campestre (152 MB) against it.
  - `check_course_install.py` passes every step for both packs.
- **For the owner:** packages ship `LICENSE` and `THIRD_PARTY_NOTICES.md`, but not `LICENSES/`. The Fluent Emoji
  licence text, which must go with copies of the avatars, was not shipped before this phase either.

## Anti-patterns, phase 7: the game mode and player controller in parts · 2026-12-22

The game mode runs the shot and the controller routes the keys. What each did besides now sits in its own part, and
Training and a course hole each have a rules object instead of play-mode checks through the game mode.

### What changed

- **Game mode** (903 lines to 721, group file 76 to 47):
  - `FCourseRound` (`Play/CourseRound.h`) holds the round: course, setup, hole order and position, tee set, the group's
    card and the holes done, and the hole number, par and length.
  - `IOpenGolfPlayRules` (`Play/PlayRules.h`), with `FRangeRules` and `FHoleRules`. They hold what differs between the
    play modes: when the ball is at address, what a stopped shot does (Training tees up; a hole scores, penalises,
    concedes and holes out), which shots are refused, where the next shot is played from, which lies are cut, the gimmie
    ring, a hole's restart conditions and opening aim. 23 of the file's 25 play-mode checks are gone. The two left set
    the play mode from the course and define `IsRoundComplete`.
  - `UShotRecordingComponent` holds the file and online recorders. The five "cancel this shot" pairs are now one call.
- **Player controller** (999 lines to 706):
  - `UShotCameraComponent`: the address view, follow, glide back, cup zoom and the terrain and water clearance,
    moved unchanged.
  - `UBallPlacementComponent`: placing the ball from a click, the gamepad's A or the hole map.
  - `FPlayerAim`: A/D taps and holds, Shift, and the hole map's target.
  - `FPlayerScreens`: the menu, test-shot panel, drill dialog and scorecard on the viewport. Their layers are named in
    `HudLayers`; before, three were literals.
- **Callers.** The hole map, HUD and gamepad navigation place the ball through `GetBallPlacement()`. The camera tests
  read `GetShotCamera()`. Seven controller forwards that nothing needed then went.
- **Named.** `OpenGolfPlay::IsDrivingHole` (par 4 or 5) replaces two `== 4 || == 5` checks. `OpenFairway::MetersPerYard`
  replaces two `0.9144f` copies.
- **Test fix.** `UOpenGolf.Visual.CourseBrowser` opened the pause menu under the course loading screen, which since
  Phase 4 can still wait on the turf round the tee. Its steps now wait while the loading screen takes clicks, as Escape
  does for the player.

### Rulings

- **The public functions stayed.** 48 test files and 27 others use the game mode. Its round getters and the recording
  `UFUNCTION`s are its API. Only the forwards whose callers needed a single part moved.
- **The rules objects are friends of the game mode.** They are its play-mode halves and use its timers, ball and round.
  They keep no state, so `OpenGolfPlayRules::For` returns one of each.
- **The plan named `HasCupInPlay`, `GetPar` and `GetLineDeg` for the rules.** None of them checks the play mode any
  more, so they stayed in the game mode.
- **The hole-out line stays in `LogUOpenGolfGameMode`,** now shared through `Private/GameModeLog.h`, because
  `DataDiagnostics` collects that category.
- **Opening the scorecard now also lets go of Shift,** as the menu and the drill dialog did. Before, closing the
  scorecard let go of it.
- **The wind panel stays a flag on the controller.** It has no widget of the controller's.
- **Placement repeats `IsInViewportClient`'s four lines,** because the engine's is protected.
- **Tests ran per step on the suites each step can reach,** and every suite ran once at the end.

### Verified (Windows 11, UE 5.9)

- Each new test failed to build before its code existed and passes now: `UOpenGolf.Course.Play.CourseRound`,
  `.PlayRules`, `.PlayerAim` and `.NamedRules`; `UOpenGolf.Range.ShotRecordingComponent`, `.ShotCameraComponent` and
  `.BallPlacementComponent`; `UOpenGolf.Menu.PlayerScreens`.
  - For the recording component, the failure was shown afterwards instead: with `SetRecording` broken for one run, the
    test failed.
- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`, and the game target builds.
- Every `UOpenGolf` test, headless: 241 of 242 passed, including `CampestreSanJose.TurfStreamer`.
  - `UOpenGolf.Profile.Avatars` failed headless, as in every full headless run since 2026-12-21 (textures read 0×0
    without a GPU device). It passes rendered.
- `UOpenGolf.Physics.GameplayPins` passes unchanged.
- Rendered: `UOpenGolf.Visual.CourseScorecard` and `UOpenGolf.Visual.CourseBrowser` pass.
  - `UOpenGolf.Visual.RangeHudControls` fails its "PlaceBall reachable" check, as it did on 2026-12-16 and 2026-12-17.
- The four Python suites: 850 tests without a failure (21 skipped).
- `CampestreSanJose.TurfStreamer` failed its 5 ms tick check in both full `UOpenGolf.Course` runs (slowest tick 9.34
  and 5.01 ms) and in one five-test `CampestreSanJose` run (5.84 ms). It passed in the full `UOpenGolf` run (2.79 ms).
  In the first Course run, `CampestreSanJose.RuntimeTurf` was about five times slower than usual while VS Code's C++
  indexer was busy; alone it passes.

## Anti-patterns, phase 6: one source for shared numbers and names · 2026-12-22

The C++ defines the numbers the course scripts share with it, and the scripts import one copy of them that a test
checks. The C++ and Python name helpers are checked against one table of cases.

### What changed

- **One tile size.** `UOpenGolfTerrainDefinition::SquareM` is the course grid's 64 m. The editor's
  `OpenGolfTerrainTiles::TileM` is now `SquareM`, and the Course Designer finds the squares an edit touches with
  `SquareAt` instead of dividing by 64.
- **One copy for the scripts.** `Plugins/OpenGolfCourse/Scripts/course_constants.py` holds `TILE_M`, `GRAVITY_CM_S2`
  and `DROP_DRAG_PER_S`, and names the C++ definition of each. `course_surroundings.py`, `course_water.py` and
  `build_course.py` import them; before, `course_surroundings` and `course_water` each kept a 64 and `course_water`
  kept the splash drops' gravity and drag ("change both together").
- **`test_course_constants.py`** reads the C++ headers and fails when a copy differs, when a script or a C++ file keeps
  its own, or when an error text writes the scatter cap out by hand.
- **The scatter cap's error text comes from `MaxScatterPoints`.** Seven messages wrote "100,000".
- **One table of name cases.** `Plugins/OpenGolfCourse/Scripts/naming_cases.json` lists, for each rule
  `asset_naming.py` and `OpenGolfAssetNames.h` share, cases and the name each must give. `test_asset_naming.py` checks
  the Python against it, and the new `UOpenGolf.Course.AssetNames` checks the C++.
- **Left alone.** `build_course.py`'s 63 is a Landscape border, and `turf_mask.TILE` counts texels.

### Rulings

- **The C++ test is `UOpenGolf.Course.AssetNames`,** in `OpenGolfCourseEditor`, so the `UOpenGolf.Course` filter runs it.
  That module now links `Json` and `Projects`.
- **Where the two disagree, the C++ follows the Python.** `asset_naming.problems()` checks every name against ASCII
  letters and digits, so a name the C++ made otherwise would fail the content check.

### Verified (Windows 11, UE 5.9)

- `test_course_constants.py` failed before the change (5 of 5, each on its own finding) and passes now. With
  `DropDragPerS` set to 0.7 for one run, it failed on that value.
- All 850 Python tests ran without a failure (21 skipped).
- The game target builds with `-DisableAdaptiveUnity`.
- `UOpenGolf.Course.AssetNames` failed before the C++ fix on three cases (`segment("San José")` kept the accent,
  `without_prefix("DA_")` gave an empty name, `without_prefix("ÉA_X")` took `ÉA` for a prefix) and passes after it.
- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`, and the game target builds.
- `UOpenGolf.Course`, headless: 79 of 80 passed, twice. `CampestreSanJose.TurfStreamer` failed its 5 ms tick check
  both times (slowest tick 9.88 and 6.30 ms), as in the Phase 5 run. It fails in every full `UOpenGolf.Course` run
  since Phase 5 (3 of 3) and passes alone and in the five-test `CampestreSanJose` group (3 of 3, slowest tick under
  3.2 ms), with the same tests before it in the same order. The last full run that passed was on 2026-12-21, before
  Phase 5. The cause is not found: not a build just before the run, not the tests before it, not the editor's MCP
  plugin.

## Anti-patterns, phase 5: editor code out of the game module · 2026-12-22

The first of the anti-pattern phases (5 to 9) that follow the audit: the modules the game ships hold no editor tools,
and the shared course plugin names no course's content.

### What changed

- **The game's editor tools have their own module.** The Course Designer and `uopengolf.CreateWindIndicatorAsset`
  moved from `Source/UOpenGolf/Private/Editor` to the editor-only module `Source/UOpenGolfEditor`. Only the editor
  target builds it (`UOpenGolfEditor.Target.cs`, and `"Type": "Editor"` in `UOpenGolf.uproject`).
- **The game module links editor modules only for its tests.** `UOpenGolf.Build.cs` no longer links `DesktopPlatform`,
  `PythonScriptPlugin`, `ToolMenus`, `UMGEditor` or `AssetTools`. In editor builds the tests still need `UnrealEd`,
  `OpenGolfCourseEditor`, `AssetRegistry` and `Water`.
- **The Course Designer survives a missing course plugin.** It logs an error instead of dereferencing a null plugin.
- **Rebuild Training Surfaces asks the editor.** The boundary actor in the runtime course module ran Savanna's
  `TrainingSplines.py` itself. Now it broadcasts `AOpenGolfSurfaceBoundary::OnRebuildRequested`, and the boundary
  subsystem queues a full rebuild.
- **The project names the regeneration script.** The subsystem reads `RegenerationScript` from `Config/DefaultEditor.ini`
  (`OpenGolfSavanna/Scripts/TrainingSplines.py`). Before, the path was hard-coded twice in the shared course plugin.

### Rulings

- **The tests stay in the game module.** Moving the 112 test files would mean exporting many private game symbols.
- **The game module still links `OpenGolfCourseEditor` and `AssetRegistry` in editor builds**, besides `UnrealEd` and
  `Water`. `CampestreRuntimeTurf` compares blades with the editor's bake, and three tests query the asset registry.
- **Rebuild Training Surfaces now waits like an edit does:** for the delay (0.75 s), for any edit, transaction or Play
  to end, and for a regeneration already running. Before, it started at once.
- **The script is set for the project, not per map.** A per-map setting would mean saving the 66 MB Training map
  again.

### Verified (Windows 11, UE 5.9)

- `test_module_layout.py` failed on the old layout (4 of 4) and passes now. `Course.BoundaryRebuildButton` failed with
  the broadcast and the setting disabled (no script, no request), and passes with them. `UOpenGolfEditor.Module`
  passes; the registrations it checks existed before the move.
- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`, and the game target builds without the new
  module.
- All 842 Python tests ran without a failure (21 skipped).
- `UOpenGolf.Course`, headless: 78 of 79 passed, with `BoundaryRegenerate` and `BoundaryRebuildButton`.
  `CampestreSanJose.TurfStreamer` failed its 5 ms tick check once: one tick took 8.76 ms (p99 4.83 ms), right after
  `CampestreSanJose.RuntimeTurf`. Run alone it passed twice, with the slowest ticks at 2.96 and 3.17 ms. Not fixed;
  Phase 6 found it fails in every full run since Phase 5, and the cause is not found (see Phase 6).

## Audit fixes, phase 4: turf blades placed while playing · 2026-12-21

The fourth phase of the audit plan. Campestre and Hunter Ranch no longer keep their grass blades in their maps: the
game places them by 64 m square round play, with the bake's own scatter. Training keeps its bake.

### What changed

- **One scatter for both.** `ScatterSquare`, `NewBlades` and `ConfigureGrassComponent` moved from the editor module to
  the runtime module (`OpenGolfCourseTurf`), so placed and baked blades come from the same code. The editor bake wraps
  them and still grounds blades with traces.
- **Blades placed while playing.** `FOpenGolfTurfStreamer`, run by `UOpenGolfTurfStreamerSubsystem` in game and PIE
  worlds whose terrain area has `TurfPresets`:
  - squares within 200 m of the camera (and of where a moving camera will be in 2 s), of each ball and of the hole's
    line, nearest first;
  - once a hole is holed, the squares round the next tee, during the hole-out banner;
  - a scatter on worker threads, grounded on the built squares' collision triangles; the game thread makes components
    of at most 8192 blades, within 2 ms a frame;
  - squares play has left are taken away a component at a time, within the same budget;
  - `uopengolf.Grass3D` hides them.
- **The loading screen waits for them**: a "Placing the grass" stage (at most 12 s) until the blades round the first
  tee and along the hole are placed.
- **The recipe chooses.** A site recipe's turf block takes `"blades": "runtime"` or `"baked"` (the default).
  - `ApplyCourseTurf.py --blades` follows it: for runtime it sets the area's presets and materials and takes out baked
    blades. `--bake-blades` bakes whatever the recipe says.
  - `build_course.py` sets the runtime presets itself, and `ApplyCourseWater.py` no longer re-bakes a runtime course.
  - A recipe with a `practice_range` is refused runtime.
- **Rolled out.** Campestre: 239 baked actors removed, map 951 MB → 14.5 MB. Hunter Ranch: 177 removed, map
  599 MB → 7.2 MB. Their recipes say `"blades": "runtime"`.
- **Cooking.** The presets are in `/OpenGolfSavanna/CutTurf/Presets`, which the base game now always cooks.
- **Fixed from Phase 3: the loading screen's card.** Phase 3 loads the preview of a course installed while the game runs
  in the background. A round started before that load finished showed its loading screen without the course's
  picture. The packaged download test found it by starting the round in the frame the install finished. Phase 3 had
  expected that test to pass and had not run it. `UCourseLoadingSubsystem::MakeInfo` now loads a preview still
  pending, since the screen is about to load the whole course (`Loading.Progress`).
- **Docs:** `Plugins/OpenGolfCourse/Docs/Reference.md` ("Course turf placed while playing"), `Docs/CourseTurf.md`,
  `Docs/TurfWorkflow.md`, the course designer, vegetation and map-building guides, the Campestre and Hunter Ranch
  notes, and `Docs/Testing.md`.

### Measured

**The prototype on hole 1**, against the baked blades in the same run (the go/no-go):

- **Grounding:** placed blades sit at most 0.038 cm from the baked blades' height. Of hole 1's 896,192 placed blades,
  896,133 match one of the bake's 896,157.
- **Look:** in 7 views, runtime against baked differed no more than two baked shots differ from each other. The
  largest was the low approach view: 1.17 against 0.84.
- **Pop-in:** no blades appeared in view on the first tee, flying hole 1, during the hole-out banner or on the next
  tee.
- **Frame time:**
  - the 99th percentile flying hole 1 was 11.5 ms, against 11.3 ms baked;
  - the worst frame after a hole change was 21 ms, against 34 ms baked;
  - garbage collection took 33–38 ms, against 34–36 ms.

**Memory**, on hole 1's tee three seconds after play starts, in rendered Play in Editor (the baked map put back from
Git for the "before"):

| | Baked | Placed while playing |
| --- | --- | --- |
| Map file | 951 MB | 14.5 MB |
| Instanced mesh components | 2,896 | 752 |
| Blades | 7,259,648 | 1,863,849 |
| Blade instance data | 889 MB | 228 MB |
| GPU memory, non-transient | 3,353 MB | 3,020 MB |
| GPU-Scene instance buffers | 464 MB | 128 MB |
| Editor process RAM | 8.4 GB | 7.4–7.6 GB |

**Loading got slower.** A warm load of Campestre took about 4 s and now takes about 9 s:
- the map loads faster (2.4 s against 3.0 s);
- the grass stage takes about 6 s.

Two ways to shorten it, not done:
- wait only for the squares the first camera sees;
- let the scatter use every worker while the loading screen shows.

### Rulings

- **Grounding on collision triangles, not `HeightAt`/`NormalAt`.** The plan named the definition's height queries. The
  blades must sit on the built ground the bake traced, and its triangles give that off the game thread, within 0.04 cm.
  Where two faces meet at a blade's point, the later face wins. The editor bake keeps its traces.
- **Components of at most 8192 blades**, so that making one fits the 2 ms budget.
- **Radius = farthest blade cull + 50 m** (200 m), so a square is placed before its blades can show.
- **Beyond the plan:**
  - The next tee is prepared during the hole-out banner, and kept until play comes within 30 m of it. The course's
    longest walk, from cup 7 to tee 8, is 315 m, beyond the radius.
  - The camera is followed 2 s ahead when it moves. Without it, a flight at 40 m/s showed one component appearing at
    130 m.
  - The loading screen waits for the blades, so play never starts on bare ground.
- **Releases are spread over frames,** one component per step, and `IsSettled` waits for them. Taking a hole's 15–30
  squares away at once held the game thread for 17–22 ms.
- **Garbage collection frames are left out of the flight's worst frame.** PIE collects the editor's garbage too, about
  35 ms with blades baked or placed.
- **Training keeps its bake**, as the plan said: its map is 66 MB. Any recipe with a `practice_range` must bake.
- **`ApplyCourseTurf.py` reads the mode from the committed recipe**, because Hunter Ranch has no prepared source on this
  computer.
- **`UOpenGolf.Course.CampestreSanJose.RuntimeTurf` bakes hole 1 in memory** to compare against, because the map keeps
  no bake.
- **`UOpenGolf.Visual.CampestreRuntimeTurf` checks the placed blades alone.** The prototype's view-by-view comparison
  needed the baked map; its results are above.
- **Memory was measured in rendered Play in Editor** with `rhi.DumpResourceMemory`, the process's RAM and the blade
  components' resource sizes, not with `memreport -full` in `-game`. Both maps were measured the same way, in one
  session.
- **The hole change itself** takes 27–34 ms of a frame with baked blades. That is the range moving its tee and cup, not
  the blades, and it was not changed.
- **Nanite tiles are not adopted.** In a trial, every ground tile of Campestre (1,699 meshes, 2.64 million triangles)
  was given Nanite in memory:
  - the GPU took the same time flying hole 1: 7.71 ms against 7.76 ms;
  - the editor used about 700 MB more RAM;
  - frames were faster (9.1 ms against 9.7 ms at the median), but those flights crossed squares already placed, with a
    turf tick of 0.04 ms, so the difference is not Nanite's.

  The trial code was removed.
- **The CI download filter was dropped,** as the plan recommended. The Windows package job cooks the course packs and
  needs those files.

### Verified (Windows 11, UE 5.9)

- **Tests that failed first:**
  - `TurfStreamer.Squares` (the camera followed ahead);
  - `CampestreSanJose.TurfStreamer` (the next tee kept, no tick of 5 ms leaving hole 1, released squares gone);
  - `Visual.CampestreRuntimeTurf` (no pop-in, every turf tick under 5 ms);
  - `Loading.Progress` (a preview still loading is on the card).
- **Tests that changed:** `CampestreSanJose.PracticeRange` failed after the rollout, because it looked for baked
  blades. It now has the streamer place the range's blades.
- **Builds:** the editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`, and the game target builds.
- **`Test`, headless, after the rollout:** 226 of 228 passed. One of the other two was `PracticeRange`, fixed as above.
  `Profile.Avatars` failed headless as before, and it passes with rendering. The `OpenGolf.Online` tests pass.
- **After the last edits:**
  - the Campestre, Hunter Ranch, `TurfStreamer`, `Range`, `Loading` and `Menu` tests and `Course.PreviewLoad` pass;
  - so does `Visual.CampestreRuntimeTurf`, rendered: 2.69 million blades in 112 squares by the end, every turf tick at
    most 2.9 ms, and the flight down hole 1 at 9.8 ms per frame at the median.
- **Python:** all 838 tests ran without a failure (21 skipped).
- **Packs:**
  - `package_course.py` cooks Hunter Ranch (144 MB, against 312 MB in Phase 1) and Campestre (160 MB, against 406 MB)
    against a new base.
  - `check_course_install.py` passes every step for both packs.
  - In the packaged game, `PackagedDownload` finds each course's 5 presets loaded from the base game, with blades
    placed round the first tee: 1,515,858 at Hunter Ranch and 1,716,713 at Campestre.
  - The cooks log ocean-triangulation warnings for both courses, and a Campestre lake collision element without
    geometry. They concern the water, not the blades. Phase 1's cook logs were overwritten, so whether they are new
    is not known.

### Not yet run

- Linux.
- Hunter Ranch's frame times and pop-in. Only Campestre has a rendered run; Hunter Ranch's blades were counted in the
  packaged game.

### Release note

- Both course packs must be cooked and published again with the next release. Their maps changed, and the base game's
  content changed.
- A Campestre or Hunter Ranch pack built from these maps needs a game with the turf streamer: without it the course
  has no blades. An older pack still shows its baked blades in the new game.
- `[CourseDownloads] CompatibilityVersion` 3 comes from `3e5a738e`, which no release has yet. If these changes ship in
  the same release, it needs no bump. If a release with version 3 ships without them, bump it to 4 before publishing
  packs with blades placed while playing.

## Audit fixes, phase 3: runtime costs · 2026-12-21

The third phase of the audit plan: smaller costs while playing, each measured or pinned by a test.

### What changed

- **Ground queries skip the tree colliders from a cached list.** `AOpenGolfTerrainArea::GroundHitAt` walked every
  generated actor before each trace. In a game world it now keeps the tagged colliders and refreshes the list when the
  number of generated actors changes; editor worlds still look on every query. With 4,003 actors a query took 32.8 µs
  and now takes 1.0 µs (`Course.Terrain.GroundThroughTrees`).
- **Surface tags are made once.** Rolling physics built each surface's gameplay tag name from strings, up to seven times
  per lookup. A table now holds them: 1,159 ns per lookup before, 26 ns after. The tag text and every physics test are
  unchanged (`Physics.SurfaceResolution`).
- **Saving a shot no longer writes to disk on the game thread.** Each online shot saved, and each batch uploaded,
  rewrote the whole pending-shot file (up to 5,000 shots) before the game went on. A worker now writes it, in order:
  while a write runs, only the newest queue waits for it. Saves that must be on disk first (before a history deletion,
  at sign-in and sign-out, and when the game closes) wait for the worker, so no shot is lost
  (`OpenGolf.Online.LocalWrites`).
- **A missing avatar texture is looked for once**, not every time a menu or seat is drawn (`Profile.AvatarLookups`).
- **A course installed while the game runs loads its preview in the background.** It is listed at once, and the
  browser redraws its card when the preview arrives (`Course.PreviewLoad`).
- **A flag in calm air rests.** Once it hangs still, it stops simulating and its mesh is not uploaded again, until wind
  or a moving pole wakes it (`Course.FlagClothRest`).
- **The diagnostics log checks the level and category first.** Every line the engine logs passed through a lock and
  a new string before the filter dropped it; now the cheap checks come first.
- **HUD labels keep their text.** The player badge, wind panel, club button and replay panel made a new text every
  frame; they now make one only when the string changes (`Hud.HeldText`). Slate already skipped the layout for an
  unchanged string, so this saves little.

### Rulings

- **Course definitions still load at once.** Each is a small data asset whose only hard reference is its lie rules, and
  the startup previews already loaded in the background. Only the preview of a course added later was loaded at once.
- **The pending-shot file's text is still made on the game thread.** The queued shots are shared JSON objects that
  another thread may not read. Only the disk write moved.
- **A flag rests below 2 cm/s.** A hanging flag's shape is steady after about 2 s, but a corner creeps against the pole
  at about 1 cm/s for half a minute more. Waiting for 0.1 cm/s would keep it simulating for about 27 s.
- **The pack checksum's slowdown** (28 s instead of 3 s with two games running) was not measured.

### Verified (Windows 11, UE 5.9)

- Each new test failed on the old code first: `Online.LocalWrites`, `Profile.AvatarLookups`, `Course.PreviewLoad`,
  `Course.FlagClothRest` and `Hud.HeldText`. `Course.Terrain.GroundThroughTrees` and `Physics.SurfaceResolution` passed
  before and after, and their timings are given above. `Menu.DataDiagnostics` gained checks on the categories it keeps,
  which passed before and after the change.
- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`, and the game target builds.
- `Test`, headless: 222 of 223 passed, with `Physics.GameplayPins`. `Profile.Avatars` failed headless as before and
  passes with rendering. The 9 `OpenGolf.Online` tests pass.
- All 833 Python tests ran without a failure (21 skipped). No Python changed.

### Not yet run

- Linux, and the packaged download test (`Course.PackagedDownload`), which needs a packaged game and course packs. Its
  reinstall still finds the preview in memory, so its preview checks should hold.

## Audit fixes, phase 2: course builds that reuse their output · 2026-12-21

The second phase of the audit plan: course builds that rewrite only what changed, and one shared ocean material.

### What changed

- **Ground squares are named by their content.** Each square's folder is `Tile_<x>_<y>_<key>`, the key a hash of its
  meshes, their materials and the mesh settings (`UOpenGolfTerrainBuilder::CourseTileKey`). A square whose content is
  unchanged keeps its folder and files, so a rebuild adds nothing to Git LFS for it. A build may now start with
  `Generated/Tiles` still in the course folder. Afterwards it removes the squares the new map does not use and logs
  `COURSE_TILES reused=<n> built=<n> removed=<n>`.
- **The water zone is fitted once per build**, after the last square, instead of after every square: `build_course.py`,
  `course_water.rebuild_squares` and the Course Designer's outline edits.
- **Turf assets are saved only when they change.** Every edit gave a material instance new GUIDs, and every import gave a
  texture one, so each Campestre build rewrote 15 turf assets with new bytes. `course_assets.save` now skips an
  instance or texture whose content matches its last save, and a texture is not imported again from an unchanged file
  (`asset_fingerprint.py`). Materials, meshes and data assets are still always saved.
- **Backups.** `backups.py` gives the scripts that back up before changing assets one rule: each kind keeps its newest
  three. Backups made by hand, by older scripts or by a run that failed are never removed.
- **One ocean material.** Campestre's and Training's surf materials were the same graph. Both oceans are now instances of
  `/OpenGolfCourse/Water/M_OceanSurf`, with their own colours and swell as before.
- **Ground mask: not changed.** Building it with NumPy outside the editor would save about 7 s a build (8.0 s for
  Campestre, 4.8 s for Training), but every course build would then need an extra Python.

### Verified (Windows 11, UE 5.9)

- Campestre built five times into a scratch folder, which was then removed:
  - The first build, into an empty folder, built all 1,260 squares in 127 s.
  - Every later build reused all 1,260, wrote no square files and took about 90 s.
  - Before the save change, builds 2 and 3 each rewrote the same 15 turf assets with new bytes. After it, build 4
    saved them once with their keys and build 5 wrote none. The tracked turf assets were then restored from Git.
- `Course.Terrain.TileKey` failed on a stub and passes. A key is the same for the same square, changes when an outline
  point or a material changes, and stays the same for squares the change does not reach.
- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`. `Test`, headless: 217 of 218 passed, with
  `Physics.GameplayPins`; `Profile.Avatars` passes with rendering, as before. The 8 `OpenGolf.Online` tests pass.
- All 833 Python tests ran without a failure (21 skipped), and `check_content_names.py` reports 0 problems.
- Oceans: `Visual.TrainingRange` and `Visual.CampestreSanJose` look the same before and after the merge. The pictures
  differ only where the waves move.

### Not yet run

- Linux, and a pack cook: the course packs refer to the new shared ocean material, so they must be cooked and published
  again with the next release. That was already needed after phase 1.
- The committed courses still have random-named square folders. Each course's next build rebuilds every square once, into
  folders named by content, and removes the old ones. It also saves each turf asset once more, with its key.

## Audit fixes, phase 1: critical fixes and the fan palm · 2026-12-21

The owner asked for an audit of the project, above all of course building and asset reuse, and approved a four-phase
plan. This is the first phase. The next ones are faster course builds, runtime costs and blades generated at runtime.

### What changed

- **A hole without tees no longer stops the game.** `FinishRound` moved to the next hole before that hole was on the
  scorecard, and a hole with no tees never got there, so the next lookup asserted. The hole now goes on the card first,
  is played from its first aim point and logs an error. A hole that only lacks the chosen tee set still plays from its
  first tee, as before. No published course has such a hole.
- **Course packs cook against the base game again.** The courses refer to shared content that Training does not use, so
  the base release lacked it: the turf materials, the pond water, the blue oak and the red tee markers.
  `DirectoriesToAlwaysCook` now names their folders.
- **Course data is checked before a build** (`course_validate.py`, run by `prepare_course_site.py` and
  `build_course.py`, or alone). Errors stop the build before it makes a level, so a failed check leaves nothing to clean
  up. Equal tee yardages and steps over 90 yd are warnings.
- **Fairway islands** (inner rings) are kept as holes in the prepared map data. No course's shapes changed: every
  island so far is a green or a bunker with its own outline.
- **Turf previews** no longer rewrite the shared turf presets.
- **Course names.** `course_turf.py` finds the courses from their recipes, and the wind script skips content of courses
  that are not installed.
- **Fan palm.** Both palms on Training are now `MexicanFanPalmV2`, restored from `1c8fe522`, in the same places. The
  first version is deleted.

### Verified (Windows 11, UE 5.9)

- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`.
- `Course.HunterRanch.HoleWithoutTees` crashed the old code (`FindChecked`) and passes on the new code.
- `Test`, headless: 216 of 217 passed, `Physics.GameplayPins` among them. `Profile.Avatars` reads empty textures under
  NullRHI and passes with rendering. The 8 `OpenGolf.Online` tests pass, and so does `Visual.TrainingRange`, rendered.
- All 817 Python tests ran without a failure (21 skipped), and `check_content_names.py` reports 0 problems.
- `package_course.py` cooks Hunter Ranch (312 MB) and Campestre (406 MB) against a new base. Before the change, both cooks
  failed on content missing from the base. `check_course_install.py` passes every step for both packs.
- The palms: both versions stand at the same height at both places, compared in one session.
- `course_validate.py` finds no error in the three recipes. Its warnings are tee yardages to compare with the
  scorecards: Hunter Ranch 12; Campestre 2, 3, 4, 12 and 17.

### Not yet run

- Linux, and the rendered tests other than Training and the avatars.
- The packs above are local test cooks. Both must be published again with the next release, because the base game's
  content changed.

## Project cleanup: Savanna Range removed · 2026-12-21

The owner asked for unused assets, tests and outdated documentation to be cleaned up, and approved deleting the old Savanna
Range now that [Training](CourseDesign/training_range.md) is Club Campestre's real practice range.

### What changed

- **Map.** `L_SavannaRange`, `DA_SavannaRange` and the content only they used are deleted, with old generated terrain
  runs and turf, grass and tree kits that no map placed: 490 assets. The game bundles no course; Hunter Ranch and Club
  Campestre San José come as course packs. The repository's current LFS files went from 3.07 GB to 2.57 GB; the history
  keeps the old ones.
- **Course packs.** `[CourseDownloads] CompatibilityVersion` went from 2 to 3, because packs cooked earlier may refer to
  shared assets that are gone. Both course packs must be published again for the next release.
- **Tests.** The tests that loaded the Savanna map now play Hunter Ranch: `Range.HolePlay`, `Course.LiePenalty`,
  `Minimap.RenderedClick`, `Course.Catalog`, `Visual.CourseBrowser`, and `Range.WaterHazard` and `Visual.WaterPond` on its
  lake. Tests that need a one-hole course on the Training map build it in memory (`TestCourses.h`).
- **Code and scripts.** `uopengolf.CreateCourseAssets`, unused module dependencies and the scripts that only built or
  repaired the Savanna map are deleted. The turf boundary tool stays and works on any open map
  ([Turf boundaries](TurfBoundaries.md)).
- **Physics pins.** `GameplayPins` records the [4 ft fringe](#fringe-plays-at-a-fixed-4-ft--2026-12-16) of 2026-12-16:
  `bump_and_run` totals 57.39 yd (58.60 before) and `putt_fringe` 2.40 yd (2.96 before). No other pin moved, and the
  physics did not change in this cleanup.
- **Screenshots.** The README and the Linux store listing show Campestre's hole 17 and a target game on Training.
- **Docs.** The Hunter Ranch QGIS and Blender chapters became one archived
  [manual workflow](CourseDesign/manual_qgis_blender_workflow.md). The other guides describe the two courses, the four
  standard tee sets and the current turf.

### Verified (Windows 11, UE 5.9)

- The editor builds with `-DisableAdaptiveUnity` and with `ue.ps1 Build`.
- `Test`, headless: 215 of 216 passed, counting `Physics.GameplayPins` from a run after its two rows were re-recorded.
  `Profile.Avatars` reads empty textures under NullRHI and passes with rendering.
- Rendered: every `Visual` test, `GreenGrid.Play`, `Minimap.Readback` and `Minimap.RenderedClick` ran, and all but one of
  the 25 passed. `Visual.RangeHudControls` still finds the wind control over **Place Ball** at the largest HUD size, as it
  does on `main`.
- All 785 Python tests ran without a failure (21 skipped), and `check_content_names.py` reports 0 problems.
- The Training, Hunter Ranch and Campestre maps load without a missing asset.
- `ue.ps1 Package` passed its start check on Training (1.7 GB with DLSS); the cook log names no missing content.

### Not yet run

- Linux, the course pack cooks and a pack installed on the new compatibility version.

## Fringe plays at a fixed 4 ft · 2026-12-16

The owner asked what speed the green's collar plays at. The collar is `ESurface::Fringe`, and its rolling friction
(0.0680) was still scaled from the old 7.4 ft fitted fairway, so it read about 5.2 ft on a stimpmeter. When the
fairway moved to a 4.0 ft standard and rough to 1.0 ft (see
[Course fairway speed and fixed rough roll](#course-fairway-speed-and-fixed-rough-roll)), the fringe was left behind and
rolled faster than the default fairway. No published average exists for collar speed. A collar is mown at about fairway
height, so the owner chose a fixed 4.0 ft that does not follow the fairway setting.

### What changed

- **Fringe speed.** `BuildCatalog` solves the fringe's rolling friction for 4.0 ft (`TurfSpeed::FringeStimpFeet`) with
  its own grass drag, as it already did for fairway and rough. Rolling friction goes from 0.0680 to about 0.1100. Grass
  drag (0.0349, form drag 0.0124), the landing law and the struck drag are unchanged. Rough's 1.0 ft is now
  `TurfSpeed::RoughStimpFeet`, with the same value.
- **Feel.** At putt pace the collar rolls like the default fairway. Its grass drag is higher, so a faster ball slows
  more: one rolling at 4 m/s goes about 3.8 m on fringe and 4.2 m on fairway (it went about 4.6 m on the old fringe).
  A fairway set below 4.0 ft now rolls slower than its collar; the owner chose a static collar.
- **Tests.** `FairwayStimp` checks that the fringe measures 4 ft within 0.1 m and logs its rolling friction.
  `RolloutRegression` logs the fringe's stimp and checks that it is slower than the green and faster than rough. The
  existing check that the fairway setting leaves the fringe alone is unchanged.
- **Docs.** The OpenFairway [Reference](../Plugins/OpenFairwayPhysics/Docs/Reference.md#surfaces) still gave the
  7.4 ft fairway, the 3.9 ft rough and the 5–12 ft fairway setting. Its surface table, Fairway speed section and
  calibration note now give 4.0 ft fairway (2.5–6.0), 4.0 ft fringe and 1.0 ft rough, with a new friction table for
  the setting. [Playing](Playing.md) adds the Club House's Fairway speed row and the fixed collar speed. It no longer
  says that fairway speed is not part of the round setup.
- **Values.** The friction values in the docs come from a Python mirror of `StimpRollingFriction`. It gives the old
  docs' 7.4 ft fairway and 3.9 ft rough, and the pinned stimp-10 green.

### Verified

- The `UOpenGolf` Game target builds with `-DisableAdaptiveUnity`. This covers the catalog change, but not the editor-only
  tests.

### Not yet run

- (Done 2026-12-21.) `GameplayPins` must be re-recorded for its two fringe rows, `bump_and_run` (58.60 yd total before) and
  `putt_fringe` (2.96 yd before). Both should come out shorter, and no other row may change.
- The editor build and the `UOpenGolf.Physics` tests, because the owner's editor was open. A Live Coding patch would
  not rebuild the catalog, which is a function-local static built once, so the editor must be restarted.

## Putts skid before they roll · 2026-12-16

The owner asked for our physics to be checked against OpenTeeGolf commit `bfe7421` ("Putts skid before they roll"),
and chose its realistic putt start. Our `GolfPhysics::LaunchSpin` had the same behaviour that commit fixed. A putt
with no spin measured left the face already rolling at the launch monitor's ball speed, so it rolled as far as a
stimpmeter ball at that speed. A real putt leaves the face sliding, with a few tens of rpm of roll, and loses over a
quarter of its pace before true roll.

### What changed

- **Launch spin.** A putt with no measured spin now leaves the face with `PuttLaunchRollShare` (5%) of its rolling
  spin (`GolfPhysics.h`, `Impact.cpp`). The green turns it over in its first few tenths of a metre, and it goes
  0.54–0.57 of the way a ball already rolling at that speed would.
  - A 6.4 mph putt on stimp 10 goes 3.95 m. The 8 mph `putt` pin went from 11.88 yd to 6.69 yd.
  - On stimp 11, 3.9 / 6.0 / 9.5 / 12.5 mph putts go 5.4 / 12.6 / 30.0 / 49.2 ft. Before, they went
    10.0 / 22.7 / 52.6 / 84.0 ft, close to the sim putting charts in common use.
- **No jump at 0 rpm.** Measured spin was already used as given, so a putt with even 10 rpm measured skidded and went
  about half as far as the same putt with none measured. Now 20 rpm of backspin measured plays within 5% of none, and
  40 rpm of topspin within 1%.
- **Unchanged.** The green's stimp calibration: a ball rolling at stimpmeter speed still goes the stimp distance.
  Shots of 18 m/s and over already started with no rolling spin, so full and topped shots are unchanged. Every other
  gameplay pin is the same.
- **Manual shot "Skid putt - 5 mph".** It sits under "Straight putt - 5 mph" (`OpenLaunchMonitorSubsystem.cpp`), so a
  putt with no spin can be compared with one that skids harder. It is the same Square frame with 300 rpm of total
  spin at a 0° axis, which decodes to 300 rpm of backspin.
  - `UOpenGolf.LaunchMonitor.Replay` now expects 11 presets and checks both putts.
  - `UOpenGolf.Physics.GreenPlay` checks that the backspin stops a 5 mph putt 15–35% shorter on stimp 10.
- **Not ported.** OpenTeeGolf's `PuttLaunchSpeed` helper (we have no putt-for-distance button) and its slope grid
  changes (our green grid colours by height, and its glows are already capped at 4%).

### Tests

- `UOpenGolf.Physics.GreenPlay`:
  - The stimp and speed-dependent-resistance checks now launch a ball measured rolling (`MakeRollingPutt`).
  - New checks: a skidding putt goes 0.4–0.65 of a rolling one, and 20 rpm and −40 rpm measured play within 10% of
    none measured. The 6.4 mph → 4 m check from OpenTeeGolf was replaced by a measured putt (see Review follow-up).
- `UOpenGolf.Physics.GameplayPins`: the `putt` and `putt_sidehill` rows are refreshed for this intended physics change.
- **Range tests that putt.** Their speeds were tuned for a ball that left the face rolling. They now use about 1.37×
  that speed, the launch pace that rolls the same once the skid is over: 7 / (5 + 2 × 0.05).
  - CupThirtyFoot: 8.6 → 11.8 mph. The putt reaches the cup at 1.92 m/s with 858 rpm, fully rolling.
  - AutoFastForward: 6 → 8.2 mph. It rolls 4.84 s on the green.
  - CupZoomCamera: 8 → 11 mph and 3 → 4.1 mph.
  - HolePlay: the dying 3 mph putts → 4.1 mph. Its 9 mph firm putt still lips out and is unchanged.
  - GreenContour's 4 mph putt still passes. It now rolls 1.59 m across the slope.

### Review follow-up

A review called the shorter putts unvalidated, said the change reaches past putts, and said the tests check it only
through final distances.

- **Checked against a measured putt.** Quintic Ball Roll recorded ten 12 ft putts by a top-60 tour pro on a flat
  stimp-11 green (Hurrion et al., WSCG 2016). `GreenPlay` now plays the average one: 6.16 mph off the face, 26 rpm of
  roll, 2.14°.

  | | Model | Measured |
  |---|---|---|
  | Total | 13.1 ft | 12 ft putt |
  | Speed 16 in out | 4.25 mph | 4.22 mph (4.05–4.46) |
  | Speed lost before true roll | 30% | about 31% |
  | True roll starts at | 13.1 in | 19 in (15–23) |

  Started rolling, the same putt goes about 24 ft, and the sim charts give about 20 ft for 6 mph. TrackMan's putting
  guide shows a 25% drop from ball speed to roll speed.
- **The skid itself is tested.** With no spin, 4, 6 and 9 mph putts roll on at 0.70 of their launch speed. They reach
  true roll 4.9, 10.4 and 23.3 in out. 300 rpm of backspin skids longer, and a ball started rolling does not skid.
- **Scope.** Shots with measured spin are never touched. With none measured, only launches that meet the ground at
  under 2 m/s and leave at under 18 m/s start sliding. `GreenPlay` checks this on `GolfPhysics::LaunchSpin` itself.
  New `GameplayPins` rows pin a no-spin putt from the fringe (2.96 yd), a 25 mph bump at 5° (14.25 yd) and a 20 mph
  chip at 20° (11.22 yd). The chip leaves with no spin either way.
- **Known gap, left alone (owner's call).** The skid ends early: 13 in, against 19 measured. The green's sliding
  friction (0.58) grips harder than the ~0.4 these measurements imply. It changes distance only a few percent, and the
  same friction shapes the bite and spin-back of approach shots on the green, so retuning it is a separate change.
  `Reference.md` records it under Known gaps.
- The game tests' higher putt speeds stay. Those tests check scenarios (reaching the cup, fast-forward, a dying
  putt), not realism.

### Verified

- Full-unity UBT build (`-DisableAdaptiveUnity`) and `ue.ps1 Build`: succeeded.
- `ue.ps1 Test -Filter UOpenGolf.Physics`: 32 passed, with the measured-putt, skid and scope checks and the new pins.
- `ue.ps1 Test -Filter UOpenGolf.LaunchMonitor`: 19 passed, including the "Skid putt - 5 mph" preset.
- `ue.ps1 Test -Filter UOpenGolf.Range`: 45 passed.

### Not yet run

- The "Skid putt - 5 mph" manual shot in game. The owner is trying it.
- Putting with a real launch monitor. Players used to sim putting charts will need more pace: about 5.4 mph for 10 ft
  on stimp 11, where those charts give about 4 mph.

## Golfer names edit in place · 2026-12-07

The owner asked for names to be edited by clicking them, with no pencil and no Edit or Save buttons, the same way in
the Club House and in Settings › Player.

### What changed

- **Club House player cards.** A signed-in or QR golfer's name is now the field itself, as on a local golfer's card
  (`SRoundSetup::MakeProfileName`, tag `RoundProfileName.<seat>`). Typing starts the edit. **Enter** or clicking away
  saves it to the golfer's profile, and the menu's **Escape** puts the saved name back. **Edit name**, **Save name**
  and **Cancel** are gone. The card shows "Saving…" or the error under the name. An unchanged name sends nothing.
- **Settings › Player.** The pencil is gone; the display-name field takes typing at once and keeps the same save and
  Escape rules.
- Both fields keep keyboard focus after **Enter**. Before, Enter cleared focus, and Slate's second commit (`OnCleared`)
  cancelled the edit, which wiped an error such as "Enter a display name." as soon as it appeared.
- Slate also reports a bound name changing by itself (a profile refresh) as a text change. Both fields ignore a value
  equal to the shown name, so only typing starts an edit.
- `SMainMenu::CancelNameEdit` handles Escape for both fields. It then moves focus off the field so the saved name
  shows: to **Start round** in the Club House, or to the menu in Settings.

### Verified

- Syntax-only compile (`-fsyntax-only` with UBT's own Development response files, `-Werror`) of the seven changed
  files and the 25 files that include `RoundSetup.h`, `MainMenu.h` or `SOpenGolfAccountPanel.h`: no errors.

### Not yet run

- Development and DebugGame editor builds (link included).
- `UOpenGolf.Menu.RoundSetup.Controls` and `UOpenGolf.Menu.PlayerProfile` (both updated for this change), and
  `OpenGolf.Online.PanelHeading`.
- In a real window, where keyboard focus exists:
  - Enter keeps the caret in the field.
  - An invalid name keeps its error.
  - Clicking away saves.
  - Escape shows the saved name again and moves focus to Start round (Club House) or the menu (Settings).
- A real QR guest renaming themselves from the Club House.

## QR guests across courses, main sign-in restore and 3 ft gimmies · 2026-12-07

QR guests had to sign in again after each course and could not change their name. The main account was signed out
at a later start, and course rounds started with gimmies off. The owner chose: guests stay until the game closes,
the main account stays until logout or token expiry, every QR-joined golfer has a profile and can rename it, and
gimmies start at 3 ft.

### What changed

- **QR guests.** `UOpenGolfOnlineSubsystem` keeps each guest's tokens in memory only (`FSeatSession`), and the QR
  code asks for `offline_access` so a guest can be renewed. Round Setup reads the guests back on every course
  (`SyncGuestPlayers`). Removing a guest or closing the game forgets them.
  - One seat per account, at most four, never the main account.
  - A rename saves to the golfer's own profile (`PATCH /me` with their token, renewed once after a 401).
  - A guest who can no longer be renewed signs in again by QR for the same seat.
- **Main account.** A renewal reply without a new refresh token (Auth0 without rotation) used to end the session and
  clear the stored token. Malformed replies and `invalid_client` did the same. Now:
  - A renewal without a new refresh token keeps the current one.
  - Only `invalid_grant` ends the session; other failures retry every 10 s.
  - Credential-store reads and writes are retried, and closing the game finishes the last write
    (`FinishCredentialWrite`).
  - The access token is renewed when it expires.
- **Gimmies.** A course round with no Gimmie choice (direct course URL) plays at 3 ft. Before 2026-11-30 the
  default was Off, and preferences files save every field. A file without `PreferencesRevision` that stores
  `GimmieFeet=0` now reads as 3 ft once. An Off saved from now on is kept.

### Verified

Linux, Development editor, headless (NullRHI) unless noted:
- `OpenGolf.Online`: 8 tests passed, including the new `HostRestore` and the guest additions to `Session`. Another
  3 `UOpenGolf.Online` tests matched the prefix and passed. Report:
  `Saved/Automation/20261207-140838-Qe57DS`.
- `UOpenGolf.Menu`: 16 passed, including `RoundSetup.Controls` (guest rename, guests return on another course) and
  `PreferenceValidation` (the one-time Off → 3 ft read, a later Off kept, 6 ft kept). Report:
  `Saved/Automation/20261207-140902-18fNs5`.
- `UOpenGolf.Course`: 48 passed, including `Play.RoundSetup` and `GroupTurns` (a new group round plays 3 ft).
  Report: `Saved/Automation/20261207-140927-Sdn3tS`.
- `UOpenGolf.Visual.Menu`, rendered offscreen (Vulkan): passed. The ring is hidden when Off and its inner edge sits
  at 3 and 6 ft. Report: `Saved/Automation/20261207-141259-VisualMenu`.

### Not yet run

- DebugGame build.
- A real phone QR join: two guests, one rename, leave mid-round, start another course, then check the database name.
- Restart checks: the main account still signed in after a restart, a logout surviving a restart, and guests gone
  after closing.
- Packaged builds: Linux (libsecret) and Windows (Credential Manager).
- The installed game's saved Off playing 3 ft gimmies.

## Course pack publishing from the release workflows · 2026-12-01

Installed builds had no downloadable courses: no game config set `[CourseDownloads] BaseUrl`, and no pack had been
published. The owner chose S3 behind CloudFront, publishing only from CI and never from a workstation, with Linux and
Windows packs together. See [Course packs](Releases.md#course-packs).

### What changed

- **`digitalhand_platform`:**
  - Bucket `digitalhand-uopengolf-courses` behind its own CloudFront distribution, from the existing read-only module,
    serving `courses/` only.
  - New module `github_oidc_s3_publisher`: the GitHub OIDC provider and role `uopengolf-course-publisher`, assumable
    only from environment `course-publish` of this repository. It can list, read and write `courses/*`, and cannot
    delete.
- **Package workflows.** Every run:
  - records the shipped cook as release version `Courses-<version>`;
  - cooks Hunter Ranch against it (`package_course.py --base-release`);
  - runs the local install check.

  Version tags also run `publish_course.py upload` on GitHub-hosted Ubuntu through OIDC, then install the course from
  the live host with the packaged game (`check_course_install.py <game> <BaseUrl>`).
- **`publish_course.py`:**
  - Picks whole-number labels shared by both platforms, and skips a platform that is already listed.
  - Never overwrites a listed version.
  - Writes the catalog with S3 conditional writes, so the two platforms can't drop each other's entries.
  - Checks every file's size and SHA-256 through CloudFront.
- **`course_catalog.py`** holds a Python copy of the game's `ParsePack` rules, so the publish step refuses an entry the
  game would skip (for example a dotted version).
- **Layout snapshot.** `build_course.py` now copies `source_layout.json` and `source.geojson` to
  `Assets/Data/CourseDesign/<Course>/` after each build (`layout_snapshot.py`). A clean checkout can then publish the
  OpenStreetMap-derived layout the map was built from. Hunter Ranch's current snapshot (378 KB + 243 KB) was written
  from `Saved/CourseDesign/HunterRanch`.
- **`package_course.py`:**
  - Reads the layout from that committed folder rather than `recipe.json`'s absolute path.
  - Hashes in chunks, so it runs on Python 3.10.
  - Shares `merge_entry` with the publisher.
- **`UOpenGolf.Course.CatalogAddress`** checks that `BaseUrl` is set, uses HTTPS, has no trailing slash and names the
  `courses` folder.

### Verified

- **Script suites:**
  - `python3 -m unittest discover -s Assets/Scripts`: 237 tests, 1 skipped;
  - `Plugins/OpenGolfCourse/Scripts`: 164 tests;
  - the changed scripts parse as Python 3.10.
- **Terraform:**
  - `fmt -check` and `validate` pass.
  - An offline plan of a scratch copy with the production tfvars resolves both delivery entries and the publisher.
  - The rendered trust and publish policies are as described, and the missing-provider-ARN guard fires.
- **Workflow scripts:** all 21 bash `run:` blocks pass shellcheck. `ue.sh` accepts valid release-version names and
  rejects bad ones before any engine work.
- **C++:** `ue.sh build` (Development editor) compiled `CourseCatalogConfigTest.cpp`.
- **Content names:** `check_content_names.py` reports 0 problems.

### Not yet run

- **Infra applied (owner).**
  - The account had no GitHub OIDC provider, so the apply created it.
  - The role `uopengolf-course-publisher` and the bucket exist.
  - `https://d1f6j10415uajr.cloudfront.net/courses/catalog.json` answers 403 while the bucket is empty.
- **`BaseUrl`** is set to that host. `course_catalog.py` reads it back, and `publish_course.py label` reads the live
  (empty) catalog and picks label 1. `UOpenGolf.Course.CatalogAddress` passed headless (`ue.sh test`, Development
  editor, report `Saved/Automation/20261201-202616-67kty5`). Its only warning is the engine's SDL/Wayland startup
  line.
- **GitHub (owner):** environment `course-publish`, limited to tags `v*`, with the environment variable
  `COURSE_PUBLISH_ROLE_ARN`. The Hunter Ranch rebuild and its snapshot are committed.
- **First tag run, `v0.2.4-rc.1` · 2026-12-02 (Package Linux):**
  - The Linux package job passed: package and start check, course label (1), course cook and local install check,
    `course-pack-linux` upload, archive.
  - Publish course pack failed: AWS refused `sts:AssumeRoleWithWebIdentity`. The repository issues immutable OIDC
    subjects (`repo:digitalhand@5245988/uopengolf@1429154840:...`), but the role trusted
    `repo:digitalhand/uopengolf:...`.
  - Fix: `github_oidc_s3_publisher` takes `github_owner_id` and `github_repository_id`. The rendered trust subject is
    `repo:digitalhand@5245988/uopengolf@1429154840:environment:course-publish`, and after the owner's apply the live
    role's condition shows it.
  - Re-run of the failed jobs (attempt 2,
    [run 46810750584](https://github.com/digitalhand/uopengolf/actions/runs/46810750584)): Publish course pack
    (Linux) passed, then Install course from the live host (Linux) passed in 4 min. The package job took 8 min.
  - Live host after publishing:
    - `courses/catalog.json` answers 200 with `application/json` and `Cache-Control: public, max-age=300`.
    - It has one entry, HunterRanch `1` for Linux with game `0.2.4-rc.1`, which passes the game's catalog rules and
      carries the OpenStreetMap attribution.
    - The three pack files answer 200 through CloudFront with their catalog sizes and an immutable cache header.
    - All four layout files are published under `HunterRanch/1/layout/`.
    - The pack is 141 MB (`Course.ucas`), up from 92 MB before the Hunter Ranch turf rebuild.
- **Never run:**
  - the first Windows pack;
  - `ue.ps1 -ReleaseVersion` and the PowerShell workflow steps (no PowerShell on this machine);
  - the Courses page with a live catalog entry, by hand: download, play and uninstall in the packaged game.
- actionlint was not run.
- The `-DisableAdaptiveUnity` build was not run. The new test file defines only its own test class.

## Hunter Ranch turf: ground look and hole 1 blade preview · 2026-12-01

This continues the [Hunter Ranch turf design](CourseDesign/course_turf_hunter_ranch.md#as-built--2026-12-01). The owner
asked to see the look before tests and docs. Later the same day they asked for the docs alone, so the new code has
no tests yet.

**Ground, whole course.**
- **Code.**
  - `course_turf.py` bakes the course field.
  - `ApplyCourseTurf.py` makes the course's turf assets.
  - `course_recipe_turf.py` lets `build_course.py` take surface presets and the mowing collection from the site
    recipe's new `turf` block.
  - Ground squares now get a distance field at a resolution scale of 0.05.
- **Content.** `/HunterRanch/Turf`, 1.0 MB:
  - the 4096² field;
  - five ground instances and five blade instances, children of Training's;
  - five surface presets.

  The rough has no savanna desert, and the tee pads draw the fine Tee cut.
- **Rebuild.** The course was rebuilt with the recipe's presets. The UE 5.8.4 Development editor ran headless with
  `-nullrhi`, and no other editor was running.
  - It made 460 squares, 254 regions and the lake, and the 6 hand-placed trees were restored.
  - The backup is in `Saved/CourseDesign/Backups/20261201-145019-before-turf-rebuild/`.
- **Owner.** "Color, collar, rough color looks good."

**Blade preview, hole 1.**
- **Code.**
  - `UOpenGolfTerrainDefinition::MakeWindow` cuts the terrain down to the regions near a square.
  - The editor-only `PlaceTurfPreview` and `RemoveTurfPreview` place and remove the blades.
  - `ApplyCourseTurf.py --preview-hole N` and `--remove-preview` drive them.
- **Content.**
  - Training's five sample presets, within 70 m of hole 1's line, with Hunter Ranch's blade materials.
  - 30 squares; 857,049 blades in 17 actors in the Outliner folder `TurfPreview/Hole_01`, placed in 26 s.
- **The map grows from 1.5 MB to 111 MB.**
- **Removed.** At the owner's request the same day, the preview was removed headless: 17 actors, and the map is back
  to 1.5 MB with no preview actors left.
- **Training's presets.** The preview first wrote Training's grass presets in full, so the edge overlap from
  [Smooth turf edges](#smooth-turf-edges-and-the-course-turf-recipe--2026-12-01) is now in the saved presets. Training's
  placed grass was not placed again.

**Tee pads.**
- **What the owner saw.** Fairway blades on hole 1's tee pads.
- **Cause.** Placement goes by play surface, and tees play as fairway. The pads sit inside mapped fairway, so nothing
  laid the blades flat.
- **What was visible.** Only the blades within 10 m of the camera showed, ending in a zigzag line where whole tiles
  were culled.
- **Fix.** A new surface preset setting, `bKeepVegetationOff`, set on the tee preset.
  - Scatter keeps off those regions as it keeps off Training's tee box (`KeepOutDistance`).
  - The owner asked why this isn't done as on Training. Training has no tee blades, and its tee box is one 5 m square
    that can't mark 60 turned pads. The owner then kept the flag.
- **After the fix.**
  - The preview was placed again: 874,457 blades before, 857,049 after.
  - A check of every blade found none centred on the 15 tee pads the preview reaches, except one first-cut tile
    0.01 mm inside a hole 2 pad's edge.

**Checks run:**
- The Development editor build passed, including after the tee change.
- Script suites: Savanna 133 tests and Course 156 pass. The content naming scan found zero problems. The map
  standard's doc test and the course turf doc test pass after the doc changes.
- **Unreal tests** on the rebuilt course, headless with MCP disabled, all pass:
  - `UOpenGolf.Course.HunterRanch.Round`, `Water`, `BackNine`, `PickedHoles` and `RolledWind`;
  - `Range.CourseHoleMowing`;
  - `Content.Naming.Actors` and `Assets`.

  The only warnings came from the environment: a Wayland query, and an analytics connection.
- **Visual test.** `UOpenGolf.Visual.HunterRanch` passed offscreen before the blades were placed. Its frames, in
  `Saved/Automation/HunterReview/Review-20261201-230227/`, have not been inspected.

**Not run, or pending:**
- **Tests** for `course_turf`, `course_recipe_turf`, `MakeWindow`, the preview and the keep-out. These come after the
  owner approves the blades.
- **Compile check.** The `-DisableAdaptiveUnity` build for the new C++.
- **Owner's side.** Rebuild DebugGame before opening the editor, because the presets carry the new property.
- **Load time.** The first editor load at the lower distance-field scale, and a Lumen-on comparison.
- **Look and cost.** Shimmer, GPU time, Play timings and Windows.
- **Runtime placement**, which replaces the preview.

**Known limits:**
- Blades end at a tee pad's edge in steps of the smallest tile. Training's blade material folds blades at its tee box,
  but the course field has no tees.
- Fairway blades disappear 10 m from the camera in whole tiles, as on Training. The line shows where the ground
  under them differs in tone.
- 7 of the 60 tee pads reach past their mapped fairway into the rough.

## Map building standard and Hunter Ranch fringe rings · 2026-12-01

The owner made Training the standard for building every course map: "similar to training". The standard is recorded
in [Map building standard](CourseDesign/map_building_standard.md). It names its constants in `course_layout.py`, and
`test_map_building_standard.py` checks them against the doc and Training's `savanna_hole.py`. A course skill points
to it. It was first made in the project as `design-builder`. The owner later moved it to their user-level Claude and
Codex skill folders as `golf-course-designer`.

**Layout code** (`course_layout.clean_regions`):
- **Ring.** Every green gets a 2 m fringe ring. Beside a mapped bunker or tee, the ring narrows to stay 1.5 m clear
  (Training's bunker clearance), but never below 0.5 m. Bunkers and tees are not moved.
- **Fairway.** A fairway stops 1 m short of the ring, as on Training (`FAIRWAY_GAP_M`). It no longer grows a band
  around the green.
- **Wiring.** Fringe was added to the draw order, `build_course` presets and spacing, the corrections file's surfaces
  and the review drawing.

**Hunter Ranch layout.** Prepared again offline from the cached map data; the earlier files are backed up in
`Saved/CourseDesign/Backups/`.
- 25 rings, with 3,916 m² of fringe.
- 21 approach fairways now end 0.98–0.99 m from the ring.
- Two rings narrow to 0.5 m.
- Greens, bunkers, tees and cups are unchanged.
- The review notes are the same as before: tees on holes 2 and 10, which the author's corrections move.

**Checks run.** The OpenGolfCourse script suite passes, 156 tests, with new tests for:
- ring width;
- the fairway gap;
- narrowing beside bunkers;
- nested and shared rings;
- the standard's numbers.

A changed number in the doc fails the doc test.

**Course rebuilt** (owner's go-ahead; UE 5.8.4 Development editor on Linux, headless with `-nullrhi`, no other editor
running).
- **Backup.** `course_actors.py` recorded 6 hand-placed trees. The old content is backed up in
  `Saved/CourseDesign/Backups/20261201-105207-before-fringe-rings-build/`.
- **Build.** `build_course.py` built 460 ground squares, 254 regions and the lake. The 6 trees were then restored.
- **Meshes.** There are now 43 fringe meshes, and fairway meshes went from 153 to 147. The course content went from
  85 MB to 86 MB.
- **Editor exit.** Both editor runs ended with signal 11 after the log closed: the known shutdown crash, after every
  save.

**Checks run:**
- **Layout review.** With the author's corrections it reports no problems on any of the 18 holes.
- **Unreal tests,** headless with MCP disabled. All 37 `UOpenGolf.Course` tests pass, including:
  - `HunterRanch.Round`, `Water`, `BackNine`, `PickedHoles` and `RolledWind` on the rebuilt course;
  - `Terrain.TiledGrass` and `TiledGrassEdgeOverlap`.

  `Content.Naming.Actors` and `Assets` pass too. The only warnings came from the environment: a Wayland query, and
  the engine's analytics failing to connect.
- **`Range.CourseHoleMowing`.** At first its test world had no flagstick, so its check compared zero with zero. It now
  builds the range layout directly. It fails with the `SetCourseHole` fix removed and passes with it.

**Not run:**
- `UOpenGolf.Visual.HunterRanch` captures. The run was stopped when the owner opened the editor.
- A look in Play.

**Load time.** The first editor load of the rebuilt course spends minutes in "Preparing Mesh Cards":
- Each of about 760 ground meshes builds a 126³ distance field, 2.7–4 s each, plus its Lumen cards.
- The results are cached per machine.
- See the Hunter Ranch design for options.

## Hunter Ranch turf: measurements, decisions, first code · 2026-12-01

This continues the [Hunter Ranch turf design](CourseDesign/course_turf_hunter_ranch.md). No Hunter Ranch content changed.

**Owner decisions:**
- 2 m fringe rings around every green;
- finely cut tees with no first cut, through a tee channel;
- blades placed at runtime per 64 m square;
- the Primary rough.

**Measured** (local runs on the course's cleaned outlines; method and numbers in the design):
- **Course field.** One uncompressed 4096² field reads within 0.76 cm at p95 on every outline and on the first cut's
  line. Its misses over 4 cm cover 3.7 m of 14.6 km of fairway and tee outline, all at sharp corners. BC7 misses the
  1.5 cm p95 target at 4096² and at 8192². The page atlas is not needed.
- **Fairway gaps.** The closest fairways of different holes are 5.35 m apart, so a 2 m direction texel would separate
  them all. 22 of 81 fairways have no hole route inside them.
- **Pack cost.** Training's cooked map ships at most 63 bytes per grass instance, so baking Hunter Ranch's blades
  would add at most 170–220 MB.

**Not measured:** placement time (no log was kept) and vertex-shader sampling (needs an editor).

**Code:**
- `turf_mask.py` measures only the outline segments within range of each 64-texel block.
  - Training's field now bakes in 0.3 s instead of 39.3 s, byte-identical to the saved field.
  - Hunter Ranch's 4096² field bakes in 1.7 s instead of an estimated 28 min.
  - `--size` sets the field size.
- `AUOpenGolfRange::SetCourseHole` refreshes the mowing direction, so each course hole is mown along its tee-to-cup
  line.

**Checks run:**
- Savanna script suite: 133 tests pass, including the new exact-match tests for the culled bake.
- The Development editor build passed, also with `-DisableAdaptiveUnity`.

**Later the same day:** `UOpenGolf.Range.CourseHoleMowing` passes. See
[Map building standard and Hunter Ranch fringe rings](#map-building-standard-and-hunter-ranch-fringe-rings--2026-12-01).

## Smooth turf edges and the course turf recipe · 2026-12-01

The owner's Training screenshots showed stair-stepped lines where the first cut meets the fairway and where the rough
meets the green fringe. The cause was placement. The smallest grass tile was kept only when its centre lay on its own
surface, so the rough stopped on a 12.5 cm staircase and the first cut on a 6.25 cm one. The blade fold can hide
blades but cannot fill places where no tile was placed. The first cut's outer line, a distance band, already
overlapped and looked smooth.

**Fix (code, not yet applied to the map):**
- New preset settings `EdgeOverlapM` and `EdgeOverlapSurfaces` (`OpenGolfTerrain.h`). A smallest tile centred on a
  listed surface is kept when its footprint, grown by the overlap, reaches its own surface. The fold then draws the
  line along the course field.
- The rough kit's blades and the first cut use 0.05 m onto fairway, fringe and sand (`turf_roughs.TILED_EDGE`). The
  green is left out because the fold does not lay rough blades flat on a green. Tufts, fairway and collar blades keep
  the centre test; the fairway and collar stop up to 4.4 cm inside their outline.
- Unreal rejects an overlap with a boundary clearance, an empty or self-including list, or scattered placement.
- `ApplyTrainingTurf.py --presets` now writes every preset in full, so a removed setting returns to its default.

**Checks run:**
- Savanna, Blender and Course script suites pass. They include new tests for the overlap margin against the fold's
  jitter, wobble and field step, for the folded-surface list against the shader, and for the recipe's numbers.
- The Development editor build passed, also with `-DisableAdaptiveUnity`.
- The content naming scan found zero problems.

**Not run yet:**
- `UOpenGolf.Course.Terrain.TiledGrassEdgeOverlap` (new) and `TiledGrass` passed later the same day, headless in the
  Development editor, during the Hunter Ranch rebuild checks.
- Applying the presets and placement to `L_SavannaRange`, which needs a DebugGame rebuild and restart.
- Before and after captures, per-preset counts and shimmer.

The estimated increase is about 8,400 rough tiles and 20,000 first-cut tiles, all under the 100,000 cap.

**Recipe.** [Course turf](CourseTurf.md) records the Training look for any course: target images, a look table
checked against the code by `test_course_turf_doc.py`, the edge rule, the steps for each course, calibration,
validation and a glossary. [Hunter Ranch turf](CourseDesign/course_turf_hunter_ranch.md) is the design for the first
downloadable course; no Hunter Ranch content changed.

## Video review fixes · 2026-12-01

A cloud review of `feature/video-enhancements` raised seven findings. Five were fixed:
- The Linux DLSS runtime keeps NVIDIA's name, `libnvidia-ngx-dlss.so.310.9.16`, beside the editor plugin and
  the packaged game. The Linux package workflow checks that name.
- Linux DLSS frees its NGX features once the player switches to TSR or DLSS fails. Before, they stayed in video
  memory until exit.
- Linux DLSS caches its render fraction for each output size and mode, so the game thread no longer takes the NGX
  lock every frame.
- `r.DistanceFieldAO=0` in `DefaultEngine.ini` keeps distance field AO off while Lumen is off. Mesh distance fields
  are generated for Lumen; without the line, scalability ran distance field AO for the movable sky light.
- A settings change checks the data folders once instead of twice.

Two were left unchanged. Lumen GI does run at Medium on UE 5.8.4: `BaseScalability.ini` sets
`r.Lumen.DiffuseIndirect.Allow=1` at global illumination quality 1. The DLSS fallback copy stays, because an NGX
failure is known only after the frame's render graph is built.

**Checks run:** Linux Development editor builds, with the NVIDIA SDK (the DLSS backend compiled and linked) and
without it.

**First DLSS run** (DebugGame editor, RTX 3060, driver 595.99.02): NVIDIA's runtime loaded and the DLSS feature was
created. The editor then stopped at the first evaluation on
`InCommandBuffer == ImmediateContext.GetActiveCmdBuffer()->GetHandle()` (`VulkanRHI.cpp:1660`). With
`r.RDG.ParallelExecute=1` the DLSS pass ran on a parallel context, and `RHIFinishExternalComputeWork` accepts only
the immediate context's command buffer. The pass now takes the immediate command list, which RDG runs inline. Crash
report: `Saved/Crashes/crashinfo-UOpenGolf-pid-108552-01A232A3CB3E71B08BA0D7DBD2FE187C`. The DebugGame editor
rebuilt with this change has not run yet.

**Linux HDR output.** Unreal 5.8.4's Vulkan renderer never reports HDR output on Linux, so Settings › Video kept HDR
off, and its Linux HDR metadata falls back to sRGB. `LinuxHDR.cpp` reports HDR support when SDL's Wayland colour
management shows HDR for the game window, or for any display before the window opens, and selects ST2084 output with
the Rec.2020 gamut. Unreal's Vulkan swapchain then requests `VK_COLOR_SPACE_HDR10_ST2084_EXT`, and the back-buffer
format change (FP16 for HDR) rebuilds it. `uopengolf.LinuxHDR` overrides the detection: -1 automatic (default), 0 off,
1 on. Without HDR, the Linux menu says HDR needs a Wayland session with HDR turned on for the display. A manual test
on KDE Plasma (Wayland) enabled the HDR row, but no game log yet shows an HDR10 swapchain. The Development editor
build passed; `UOpenGolf.Menu.LinuxHDRSupport`, a DebugGame build and a rendered HDR check have not run yet.
`OpenGolfLinuxDLSS.Build.cs` now reports when a build offers TSR only.

**Not run yet:**
- DLSS on RTX hardware, including the switch to TSR and the failure path.
- Automation tests. The owner's DebugGame editor was open.
- A rendered look and timing check of the default Lumen-off lighting with distance field AO off.

## Linux DLSS build and system freeze · 2026-12-01

The UE 5.8.4 Linux DebugGame editor built with NVIDIA DLSS SDK 310.9.16 after linking
`libstdc++` and staging the NVIDIA runtime and licence beside the editor plugin.
The staged files matched the SDK copies. Build log: `Saved/Logs/Build-editor-DLSS-DebugGame.log`.

The running editor hot-reloaded game modules during the build. The machine later froze
and required a hard reboot before a rendered DLSS test was recorded. The Unreal log contains no DLSS
initialization or crash report, and the previous boot's journal contains no NVIDIA fault
or out-of-memory report near the freeze. The cause is unknown.

The local DebugGame build was restored to TSR. The rebuild passed, and the build
definition and target receipt confirm that the NVIDIA backend was excluded.
Build log: `Saved/Logs/Build-editor-TSR-DebugGame.log`. Rendered validation remains pending.

## Training turf approval and brighter Sunset · 2026-11-30

The owner approved the Training turf in the editor. The saved map has a 15 mm fairway, a 1.5 m collar with
34 mm grass, and primary rough with 66–100 mm blade tips at full height. Only the fairway has mowing passes.
The editor check found all five baked grass presets, including the separate 20 mm green fringe. See the
[authored and reference color swatches](TurfWorkflow.md#current-turf-palette).

The **Sunset** preset uses the brighter late-day test at Daylight 0.8. The manual time control and automatic
daylight can continue into twilight. The UE 5.8.4 Development editor build passed on Linux. The Blender,
Savanna and Course test suites passed 73, 124 and 148 tests respectively. The content naming scan found
zero problems.

## Rough kit: primary and deep roughs, no rough mow lines · 2026-11-30

The owner reviewed the Training turf sample and asked for four changes:
- save its rough as a deep rough;
- remove the rough's mow lines, and never add mow lines to rough;
- replace the rough on Training with a PGA-standard primary rough of the same quality;
- make both roughs reusable on future courses.

Details, heights, commands and rollback are in [Rough kit](TurfWorkflow.md#rough-kit--2026-11-30). The changes were
applied to `L_SavannaRange` in the running UE 5.8.4 Development editor on Linux through Unreal MCP, and the map was
saved.

**Python and import checks.**
- Python tests passed: 73 in Blender, 124 in Savanna and 148 in OpenGolfCourse. The content naming scan reported 0
  problems.
- The new tests pin the deep rough's meshes to the saved rough by fingerprint. They check that:
  - the primary rough's measured tips are 66–100 mm;
  - its tufts stay at mowing height;
  - no rough mowing parameter exists.
- The Blender `--rooted` export wrote 56 meshes. All 56 were imported, and the root checks passed for all five rooted
  families.
- The rough material, surface material and blade material now carry only the fairway's mowing parameters.

**Placement.**
- 170,352 instances: fairway 67,517, fringe 5,638, first cut 50,520, primary rough 38,912 and primary tufts 7,765.
  These are the same counts as the deep rough, as expected for identical placement settings.
- Shader pixel instructions after the stripe removal: surface 1356, rough ground 1623, blades 1073 (1386, 1653 and
  1103 with the rough mow lines).

**Captures.** Day-light editor captures are in `Saved/Automation/TrainingTurf`:
- `RoughDeep` shows the deep rough without mow lines;
- `RoughPrimary` and `RoughPrimaryPass1`–`3` show the primary rough and its calibration passes;
- `DeepVsPrimary.jpg` compares the two.

At the primary rough's `lightness` of 0.93, the Across view reads fairway 0.219, first cut 0.186 and rough 0.179. That
keeps the first cut between the rough and the fairway, nearer the rough. Fairway ÷ rough is 1.22 (Across) and 1.26
(EdgeClose); the hue is 84–86°.

**Open.**
- The Training-named copies of the deep rough are still on disk. Their retire step refused, correctly, because the
  20:43 generated placement folder still refers to them and stays loaded until the editor restarts.
- Not measured:
  - shimmer and slow pan;
  - GPU time;
  - ball visibility in each rough;
  - Unreal `Range.Terrain` and `Content.Naming`;
  - Windows and packaged builds.

## Training turf sample · 2026-11-30

The owner asked for a Training sample of more realistic turf before committing to it, following a reference
screenshot from OpenTeeGolf. The sample replaces the first Training attempt:
- a one-hue palette;
- a raised 1.5 m first cut, coloured close to the rough;
- tall tufted rough, drawn to 60 m, with tufts to 150 m (mown in lines until the
  [rough kit](#rough-kit-primary-and-deep-roughs-no-rough-mow-lines--2026-11-30) removed them);
- crisp mowing lines from blades folded by where they grow;
- contact shadows from the Training sun.

Details, commands and rollback are in [Training turf sample](TurfWorkflow.md#training-turf-sample--2026-11-30). It was
applied to `L_SavannaRange` in the running UE 5.8.4 Development editor on Linux (Vulkan SM6) through Unreal MCP, and
the map was saved. The editor's unsaved collar preview from an earlier session was discarded first, at the owner's
request.

**Python and import checks.**
- Python tests passed: 71 in Blender, 114 in Savanna and 148 in OpenGolfCourse. The content naming scan reported 0
  problems.
- The Blender export wrote 36 meshes.
- After import, every vertex plus its stored offset landed on its blade's root in all three families, so the axis
  and UV flips are correct.

**Placement.**
- Course grass placed 170,352 instances: fairway 67,517, fringe 5,638, first cut 50,520, rough 38,912 and tufts
  7,765.
- Shader pixel instructions rose: surface 1284 → 1386, rough ground 1534 → 1653, blades 956 → 1103.

**Captures.** These are editor-viewport captures, 1660 × 795 at FOV 90, under the range's day light, with Play stopped.
They are in `Saved/Automation/TrainingTurf/SampleBefore`, `SampleAfterDay` and `SampleAfterReferenceLight`;
`SampleAfterDay/Comparison.jpg` puts them beside the reference.

| | Before | Sample | Reference |
| --- | --- | --- | --- |
| Hue | 70–75° | 81–87° | 83° |
| Linear R/G | 0.74–0.81 | 0.53–0.63 | 0.55 |
| Fairway ÷ rough lightness | 0.98–1.07 | 1.30 | about 1.2 |

The first cut renders at lightness 0.186, between the rough (0.171) and the fairway (0.222).

**Not verified.**
- Stationary and slow-pan shimmer in Play with `UOpenGolf.Visual.RangeTerrain` and `grass_stability.py`. The run needs
  the rendered test with its command-line views in a single editor, so it waits for the owner's go-ahead.
- GPU time.
- `UOpenGolf.Range.Terrain` and `UOpenGolf.Content.Naming` in Unreal.
- How much of a resting ball the rough hides.
- Packaged rendering, Windows and owner review.

**Highest risk.** The sample departs from the established blade stability treatment, for the Training families only:
per-blade normals and sheen on the rough; a static vertex offset, which runs Nanite's programmable raster for the
sample's blades; contact shadows; and longer draw distances. Lower `BladeNormalUp` and `Specular` first if the rough
shimmers. Then reduce the contact-shadow length.

## Training mowing and rough edges · 2026-11-30

Training uses matching mowing direction on the ground and grass blades. The shaded passes swap when viewed from
the opposite end and fade when viewed across the cut. `RangeSettings` sets the direction from tee to pin in the
editor and in Play. Shaded fairway passes are 3.2 m wide and darken by up to 20%. The tee has no mowing passes
(an earlier note described 1 m tee passes; the materials have none). The fairway base is sRGB `#50612E` and the rough
base is `#435126`. Green `StripeContrast` is zero. See the [full turf palette](TurfWorkflow.md#current-turf-palette).

Training's `RoughTraining` tiles keep the original blades' roots and add variation in length and lean. The
existing rough material shades the taller blades. The 1.2 m taper applies beside the fairway and tee.

The Blender export, 173 Python checks, content naming scan and Linux UE 5.8.4 DebugGame build passed. Training
saved with all 16 rough tile assets and a 36 m draw distance. The before-and-after placement check matched all
110,520 baked tiles, including 38,585 rough tiles, by position, rotation and scale.
The saved fairway, rough blade and green material instances match their palette entries. Green stripe contrast is zero.

MCP captures with Play stopped are under `Saved/Automation/TrainingTurf/AfterLive` (`Tee.png`, `FairwayEdge.png`
and `LowRough.png`). The running Development editor used a session-only mowing direction for this capture because
it was open before the native preview change. The earlier editor captures in `Before` used a different viewport size.
Automatic preview after reopening and Play shimmer and GPU timings are pending.

### Earlier mowing and taper measurements

The grass bake shortens rough tiles nearest the fairway and tee edges toward 45% of their full height, then
returns them to full height at 1.2 m. A before-and-after placement check matched all 110,520 turf tiles by
mesh, position and rotation. It found 12,072 shortened rough tiles, with a minimum height of 45.7%.

`UOpenGolf.Visual.RangeTerrain` passed on Linux with the UE 5.8.4 Development editor, Vulkan SM6 and an RTX 3060.
All three runs used the same 1455 × 470 Play viewport and project TSR settings, with cloud motion stopped.
Each stationary view used 20 frames. The stationary figures below are the share of pixels in the lower 40%
that changed by more than 3/255 between frames, averaged over the sequence with `grass_stability.py --profile terrain`.

| Measurement | Before | Mowing only | Mowing and rough taper |
| --- | ---: | ---: | ---: |
| Tee, grass on / off | 0.015% / 0.001% | 0.018% / 0.001% | 0.016% / 0.001% |
| Edge, grass on / off | 0.012% / 0.000% | 0.011% / 0.001% | 0.012% / 0.001% |
| Close grass, on / off | 0.170% / 0.011% | 0.156% / 0.011% | 0.166% / 0.011% |
| Worst band at tee, grass on | 5.622% | 5.705% | 5.540% |
| Worst band at edge, grass on | 5.498% | 5.712% | 5.735% |
| Worst band close up, grass on | 4.033% | 3.820% | 3.955% |
| Slow pan, lower 40%, change over 16/255 | 3.49% | 3.45% | 3.62% |
| Median GPU time at tee | 8.78 ms | 8.78 ms | 8.83 ms |
| Median GPU time close up | 10.08 ms | 10.07 ms | 10.27 ms |
| Median GPU time on the slow pan | 10.23 ms | 10.11 ms | 10.11 ms |

The along, reverse and cross-fairway captures showed the expected change in band shade. The close view showed a
subtle taper with continuous grass cover. The pan figure includes pixel changes from the moving camera. The GPU
figures come from one run per setup on this machine. Owner review of the look in Training is pending.

Reports are under `Saved/Automation/MowingBaseline`, `DirectionalMowing` and `DirectionalMowingRoughEdge`.
Captures are under `Saved/Automation/RangeTerrainReview` with the same labels. The Development editor build
and 106 Savanna Python tests passed. Unreal reports under `Saved/Automation` also passed for tiled grass
(`20261130-172104-L2RE7E`), saved terrain (`20261130-172239-yDRohS`), content naming (`20261130-172133-ZRov9n`)
and course assets (`20261130-172351-rRaQBd`). The unattended grass bake saved before its editor exited with a
shutdown fault. A fresh editor loaded the saved map for the final rendered test. Map and turf backups are in
`Saved/TerrainBackups` and `Saved/TurfAssetBackups`.

## Rounded shot tracer, course tracers and pause-menu exits · 2026-11-30

### What changed

- **The tracer is drawn round.** Ground and obstacle contacts used to leave jagged ribbons. Causes found:
  - The samples came from the ball as shown, once per frame. Where a bounce corner fell depended on frame timing, and
    fast-forward spaced samples metres apart.
  - Bounces, rollout hops, deflections and ground-recovery snaps were drawn as raw corners and spikes.
  - The ribbon is centred on the ball and is wider than it at a distance. Seen from the side, it sank into the turf
    at a contact and was cut along the terrain's triangles.

  The fixes:
  - **Sampling.** The physics ball now calls `OnSimulationStep` before each 120 Hz step, and the game ball samples
    there, at least 25 cm apart. The ribbon's end follows the ball as shown.
  - **Rounding.** `ShotTrailPath` (new, game module) smooths with 8 neighbour-averaging passes, then splits any
    corner sharper than 10°. Only the changed end is recomputed each frame. Both settings are editable:
    `TrailRoundingPasses` and `TrailMaxTurnDeg`.
  - **Lift.** The ribbon's lower edge is kept no lower than the ball's.
- **Course rounds keep no tracers.** The tracer fades as the ball slows and is gone at rest, with no orange
  previous-shot ribbons. Training's tracers are cleared when a round starts, so they no longer follow onto the course
  or to the next hole. Training still keeps the last two. Settings › Ball tracer now says so.
- **Pause menu.** **Main menu** became **Exit game** in a course round and **Exit training** in Training. The
  question reads "Exit game?" or "Exit training?" and says the main menu opens.

### Verified

On Linux with UE 5.8.4:

- The Development **game** target builds with no warnings, also after the last edit. It compiles the runtime code; the
  tests are editor-only, so it does not compile them.
- The rounding was prototyped in Python before the C++ was written, with the same arithmetic. These are prototype
  figures, not engine results:
  - a 70° bounce sampled every 25 cm is drawn with turns of at most 8.0°, and stays above the contact;
  - 120° and 170° deflections come out at 8–10° per point;
  - a 100 m radius flight arc sampled every 50 cm moves by at most 5 mm;
  - a 10 cm single-sample spike shrinks to 1.96 cm;
  - over 600 random frames, the per-frame tail update matches a full recompute exactly.

### Not yet run

- **The editor build**, Development and `-DisableAdaptiveUnity`. The owner's Development editor and a multiplayer
  `-game` client were running, and an editor build would replace that editor's modules.
- **The tests.** They were written before the code but have not been run, so neither the RED nor the GREEN result
  has been observed:
  - new: `UOpenGolf.Trail.Rounding`, `UOpenGolf.Range.CourseShotTrail`, `UOpenGolf.Menu.PauseExitLabels`;
  - extended: `UOpenGolf.Range.ShotTrail` (a fourth shot at 8x world speed, with sample gaps under 1 m and
    no drawn turn over 10°), `UOpenGolf.Range.ObstacleContact` (drawn round through each contact) and
    `UOpenGolf.Visual.CourseBrowser` (the round's pause menu shows Exit game);
  - to re-run because the code they cover changed: `UOpenGolf.Range.FastForward`, `.HolePlay`, `.FlightParity`,
    `.RecordedContactParity`, `UOpenGolf.Menu.ReturnToMainMenu` and the physics plugin suites.
- **Rendered evidence.** No before or after `UOpenGolf.Visual.ShotTrail` capture or `trail_us` timing exists. In flight
  at 60 fps the ribbon has about twice as many points as before. A slow camera orbit around a resting history tracer,
  checking the lift for flicker, is also pending. No material, texture or grass asset changed, so no shimmer suite
  applies.
- **The 60x item** in the auto fast-forward entry below ("the tracer's coarser points at 60x"). The new sampling
  addresses it, but it has not been seen in a real round.
- **The owner's checks** after the DebugGame rebuild:
  - a course hole shows no tracer once the ball stops, and none on the next hole;
  - the pause menus read Exit game and Exit training;
  - bounces and tree deflections look round from behind and from the side.
- **Windows** is not built.

## Auto fast-forward, Settings › Game, saving as you change and a 360° aim · 2026-11-30

### Auto fast-forward

On Hunter Ranch a ball could roll for a long time before it stopped. A roll still going after the player's delay now
skips to where the ball stops, the same 60x skip as a Space tap. This applies in course rounds, training games and free
Training. It never skips on the green: putts, and balls that roll onto the green, play at normal speed.

- `OpenGolfPlay::FOpenGolfFastForward::WatchRoll` lives in the OpenGolfCourse plugin, which every course shares.
  - It counts the real seconds since the first landing. Once the delay has passed, the roll skips while the ball is
    off the green.
  - A skip that runs onto the green drops back to 1x.
  - Space's hold and tap are unchanged, and a tap still skips on the green.
- `UShotFastForward` feeds it `UWorld::DeltaRealTimeSeconds` and whether the ball's surface is `Green`, and reads the
  delay when each shot starts. A course needs nothing of its own.
- **Settings › Game › Auto fast-forward**: Off, or 3.5 to 6.5 seconds in half seconds; the default is 4.5 s (it was
  3.5 s until later the same day; see **Defaults** below).
  - It is stored as `AutoFastForwardTenths`. Unknown values return to 3.5 s.
- `UOpenGolf.Range.FastForward` turns it off, so that test covers Space alone.

### Settings › Game

- The **Game Defaults** category is now **Game**.
- **Auto club**, **Auto tee delay** and **Auto fast-forward** moved there from Player. Player keeps the account, Shot
  history, handedness and units.
- The rows are built by `SMainMenu::BuildGame` in `MainMenuGame.cpp`, not inline in the category switch or in
  `BuildPlayer`.

### Saving as you change

- Settings has no Apply or Discard, and leaving it never asks about unsaved changes. Every row's setter calls
  `SMainMenu::SaveNow`.
  - The member that held unsaved edits is now `Prefs`. `Saved` and `Dirty()` are gone.
- A new display mode or resolution applies at once and keeps the 15 s **Keep / Revert** prompt. Revert keeps the old
  window and still saves anything changed with it.
- **Reset All** asks "Reset all settings?" first.
- `Commit` rebuilds the page and the HUD only when the change needs it:
  - Text size, HUD scale, contrast, units and shot detail rebuild both.
  - A new window mode or size rebuilds the page.
  - Any other change keeps the page, so keyboard and gamepad focus stay on the row just changed.
- An avatar pick saves at once.
- The display name saves when its field commits: Enter, or focus leaving the field. Escape cancels; the menu's Escape
  cancels a name being typed before it leaves Settings.
  - In the OpenGolfOnline plugin, the display-name editing type is now `FOpenGolfDisplayNameEdit`, with `Save` and
    `Cancel`.
- The two folder rows show the folder in use, with **Browse** and **Default**; there is no text box.
  - `FolderPicker::Pick` is asynchronous.
  - Windows keeps the shell dialog.
  - Linux uses the engine's SDL 3.4 `SDL_ShowOpenFolderDialog`, which tries xdg-desktop-portal, then zenity.
    `UOpenGolf.Build.cs` adds the SDL3 headers on Linux.
  - `FolderPicker::SetForTests` stands in for the operating-system chooser in tests.

### 360° aim and camera

The aim, and the camera behind the ball that follows it, were held to 45° either side of the range's target line, the
line to the cup or a course tee's opening aim. Around a dogleg, in trees or beside the green the player could not point
where they needed. The aim now turns all the way round, everywhere.

- `AUOpenGolfPlayerController::SetAimYaw` stores any direction (normalised); `MaxAimYawDeg` is gone. The centre line
  only measures the offset (`GetAimOffsetDeg`).
- The camera code is unchanged: it already sits behind the ball along the aim at any yaw.
- A hold of A/D now speeds up twice: 2 to 20°/s over the first second, then from 2.5 s a sweep to 90°/s, so a half turn
  takes about four seconds (`OpenGolfPlay::AimTurnDegPerSecond`). Shift stays at 2°/s.
- `OpenGolfPlay::AimOffsetLabel` gives no "yards wide" for an aim turned 89° or more from its target, which it passes
  nowhere near. The HUD does not show this label today.

### Defaults: Gimmie 3 ft and auto fast-forward 4.5 s

- `GolfSettings::FPreferences` now defaults to Gimmie 3 ft (Training's radius and new rounds' starting choice) and auto
  fast-forward 4.5 s. An unknown radius falls back to 3 ft.
- Saved preferences are not migrated; nothing with the old defaults was released. A file saved during development
  keeps its values until they are changed in Settings › Game or by Reset All.
- An earlier attempt in commit `cd17e89` made `FOpenGolfRoundSetup::AppliedGimmieFeet` return 3 ft while the Gimmie was
  off. `ToOptions` then sent `?Gimmie=3`, so a round could never turn the Gimmie off. It again returns 0 while off,
  and the default comes from the preferences.

### Verified

On Linux with UE 5.8.4:

- **Aim and defaults.**
  - RED first: `UOpenGolf.Course.Play.Rules`, `UOpenGolf.Menu.PreferenceValidation` and `UOpenGolf.Range.Aim` failed on
    the old code (aim held at 45°, no sweep, the label's distance at 120°, the old defaults). They pass after.
  - Builds: Development editor, full `-DisableAdaptiveUnity` editor and Development game target, no warnings.
  - Headless, with Gimmie now 3 ft in every automated Play test, all passing:
    - `UOpenGolf.Course` (34, including Hunter Ranch rounds and `RoundSetup`) and `UOpenGolf.Menu` (11);
    - `UOpenGolf.Range.Aim`, `.HolePlay`, `.TrainingGames`, `.AutoFastForward`, `.FastForward`, `.RolloutSurfaces` and
      `.InputBindings`.
  - Rendered offscreen: `UOpenGolf.Minimap.RenderedClick` passes. A hole-map click aims exactly at the point clicked
    (`Saved/Automation/aim-360-minimap-114841/`).
  - In `UOpenGolf.Range.Aim`, the tee camera followed a turn to 170° one frame later, behind the ball on that line.

- **Builds.** The final code passes the Development editor build, the full `-DisableAdaptiveUnity` editor build and
  the Development game-target build, with no warnings.
- **Headless suites** (`ue.sh test`, `-NoMainMenu`), all passing:
  - before the settings work:
    - `UOpenGolf.Course.Play` (9), `UOpenGolf.Menu.PreferenceValidation`
    - `UOpenGolf.Range.AutoFastForward`, `.FastForward`, `.InputBindings`, `.FrameRates`, `.HolePlay`,
      `.TrainingGames`, `.RolloutSurfaces`
    - `UOpenGolf.Course.HunterRanch` (5), `UOpenGolf.Course.LiePenalty`
  - after the settings work: `UOpenGolf.Menu` (11, including the new `GameSettings` and the rewritten
    `PlayerProfile`), `OpenGolf.Online` (7), `UOpenGolf.Course.Play` (9), `UOpenGolf.Range.AutoFastForward`,
    `.FastForward` and `.TrainingGames`.
  - The last change, rebuilding only when needed, touched only `SMainMenu::Commit`. `UOpenGolf.Menu` and the rendered
    test were run again after it.
- **New test, RED then GREEN.** `UOpenGolf.Menu.GameSettings` failed before the change: the play assists were on
  Player, "Game Defaults" existed and there was no Game button. It passes after.
- **Auto fast-forward timing.** In `UOpenGolf.Range.AutoFastForward`, the replay shot skipped 3.48 s after landing and
  stopped within 0.01 m of the same shot played with the setting off. A 6 mph putt rolled 4.87 s on the green at
  normal speed.
- **Rendered run.** `UOpenGolf.Visual.RangeHudControls` ran offscreen in Development at 1280 × 720, with no other
  editor running.
  - The first run rebuilt the whole page and HUD after each change. Keyboard focus ended up outside the menu, so
    Escape reached the editor and stopped Play at stage 27 (`Saved/Automation/settings-save-on-change-hud-111050/`).
  - After the rebuild-only-when-needed change, the handedness change saves at once and Escape returns straight to
    Training (`Saved/Automation/settings-save-on-change-hud-111726/`).
  - Its one failure is the existing "Large HUD keeps PlaceBall reachable" overlap, word for word as in the 2026-11-26
    run.
- **Test order.** The auto fast-forward tests were written before their code, but were not built and run in between.

### Remaining

- **The owner's DebugGame rebuild.** The DebugGame editor that was opened during this work predates these changes.
  After the rebuild, check:
  - Hunter Ranch's skip, a long putt at 1x, and Space hold and tap;
  - the rows on Settings › Game;
  - that **Browse** opens the desktop's folder chooser on Linux (the tests stand in for it);
  - Keep / Revert after a display mode change;
  - that Reset All asks first.
- **Focus after a restyle.** After a Text size, HUD scale, contrast, units or shot-detail change, the page rebuilds
  and focus goes to its first control. No test checks that focus stays inside the menu then; the first rendered run
  showed that a rebuild can leave it outside.
- **Tests that change preferences.** The Play and menu tests change them only in the `-NoMainMenu` automation run;
  in an interactive editor they leave the player's preferences alone.
- **Your check of the aim and the defaults** after a DebugGame rebuild:
  - On a Hunter Ranch tee, hold D: the view turns all the way round, faster after about 2.5 s.
  - A click on the hole map behind the ball aims there.
  - After Reset All, or on a machine with no saved settings, Settings › Game shows Gimmie 3 ft and Auto fast-forward
    4.5 seconds. Your current saved files keep Gimmie Off until you change it.
- **Aiming backwards on the range.** It sends the ball towards the tee area. Only the existing playable-bounds handling
  applies; no test covers a shot hit back past the tee.
- **Windows** is not built or tested. Its chooser code only gained the callback.

## Training flag distance · 2026-11-26

Place Ball previews the horizontal distance from the spot under the cursor to the flag. After placement the label
follows the ball. It uses the same distance and putting unit preferences as Course.

On Linux with UE 5.8.4 Development, `UOpenGolf.Range.HolePlay` and the new checks in
`UOpenGolf.Visual.RangeHudControls` passed. The HUD test still reports the existing Place Ball button overlap at
1024 × 640 and 150% HUD and text size. The rendered captures show 395 yd during Training placement and 400 yd in
Course. The close green view puts the flag label behind the wind HUD, so the putting units were checked from the
label text in the test. Reports are in `Saved/Automation/training-flag-distance-before/` and
`Saved/Automation/training-flag-distance-final/`.

## Training ball placement cursor · 2026-11-26

Activating Place Ball shows the toolbar's ball icon under the pointer, even while the mouse is still over the
button. The ball's centre marks the spot to click. Escape and a successful placement restore the usual cursor.

On Linux with UE 5.8.4, `UOpenGolf.Visual.RangeHudControls` checked the drawn cursor in Development on a virtual
desktop and in DebugGame with offscreen rendering. Both passed the toolbar and B shortcut checks. A sky click
kept placement active, and a ground click placed the ball within 2 cm horizontally of the point under the cursor.
The reports are in `Saved/Automation/ball-cursor-desktop-final/` and `Saved/Automation/ball-cursor-offscreen-final/`.
The overall test also checks a 1024 × 640 window at 150% HUD and text size. In that layout the wind control
intercepted clicks on Place Ball both before and after the cursor change.

## Round turf patches and rough-style fairway · 2026-11-26

### What changed

- **Feathered patches.** Round cut-turf patches for hand painting: fairway 40, 20 and 10 cm, rough 60, 30 and 15 cm
  (nominal), four variants each.
  - Generator: `turf_rules.CIRCLES` and `circle_layout`. Lobed, feathered outlines whose edges break into clusters,
    an even, tile-dense middle and a built-in sink.
  - Assets: 24 Nanite meshes, `SM_Turf<Family>_Circle<NN>cm_<01-04>`.
  - Foliage types: 24, `/OpenGolfSavanna/CutTurf/FoliageTypes/<Family>/FT_...` (`turf_foliage.py`; together the four
    of a size place twice the painted area in patch area).
  - Base cook: `Config/DefaultGame.ini` always cooks the foliage types, so every course pack can use them.
- **Fairway colour.** The fairway takes the rough's colours and style at its own height: palette, patch amount, blade
  gradient, `DetailStrength` 2.0 and a re-baked `T_TurfFairway_D`. Its tones are the rough's scaled by
  `FAIRWAY_LIGHTNESS` ×1.2, the look the owner approved on the training map. The green, fringe and tee are unchanged.
- **Repeat lines.** The fairway and rough ground textures and the relief normal map are hex tiled (`turf_tiling.py`),
  so their 50 cm repeat no longer shows as straight lines down the fairway. The blades keep a single sample. See
  [Tile repeat lines and hex tiling](TurfWorkflow.md#tile-repeat-lines-and-hex-tiling--2026-11-26).
- **Training fairway.** The tiled interior stops 15 cm inside every play edge (`BuildCutTurf.FAIRWAY_EDGE_BAND_M`),
  for hand-painted patches. The rough keeps its square tiles until the owner approves.
- **Naming.** The `FT_` prefix is registered in `asset_naming.py`, `ContentNamingTest.cpp` and
  [Content naming](ContentNaming.md).
- **Scripts.**
  - New: `ApplyTurfCircles.py`, `turf_tiling.py`.
  - `BuildCutTurf.py --textures-only --family F` reimports one family's maps.
  - `FixTurfTransitions.py --no-backup` skips the backup copies.
- **First sample.** It used round clumps with a smooth rim and a round carpet over the whole fairway. The owner saw a
  taller-looking middle in each clump and circular patterns. Both came from the rim falloff and the gaps the
  100,000-point cap left in the carpet. See [Round clumps and rough-style fairway](TurfWorkflow.md#round-clumps-and-rough-style-fairway--2026-11-26).

### Verified

Linux, UE 5.8.4 Development editor, Vulkan SM6, one offscreen editor at a time.

- **Script tests.** 168, 148, 106 and 66 tests pass (Assets, OpenGolfCourse, OpenGolfSavanna, blender), and
  `check_content_names.py` reports no problems.
- **Generator.** The maintained turf fingerprints and the 76 square Blender objects are unchanged.
- **Build.** The Development editor builds with no warnings.
- **Tests.** `UOpenGolf.Content.Naming`, `UOpenGolf.Range.Terrain` and `UOpenGolf.Visual.RangeTerrain` passed.
- **Placement.** Course grass is 110,520 instances: fairway tiles 66,297, rough 38,585, collar 5,638.
- **Capture.** `RangeTerrainReview/AfterFeathered-20261126-194300`.
  - **Stationary shimmer** is low: close grass 0.080% of pixels changed with grass on, 0.016% off.
  - **View 9 pan flicker** is 19.1% above 16/255 (8.5% before the fairway colour change). The fairway third is 18.6%,
    as with the round carpet, so the flicker comes from the rough-style contrast. The lever is the fairway
    `DetailStrength` (1.35 gave 13.0% in a test).
- **Rendered lightness.** Authored ×1.2 renders 1.34–1.35× the rough, and the owner approved it. A ×1.07 calibration
  rendered the fairway 13% darker and was reverted.
- **Hex tiling** (`BeforeHexTiling-20261126-201955` → `AfterHexGroundOnly-20261126-211041`, 1455 × 586):
  - **Tee view, 10–30 m.** The 25 cm and 16.7 cm repeat peaks fell from 25–27× their neighbouring spacings to 3.3×
    and 1.7×, and the 50 cm peak from 3.6× to 1.5×.
  - **Colour.** Turf brightness is within 0.5% in every view.
  - **Shimmer.** Stationary shimmer is unchanged within noise. View 9 pan flicker went 19.2% → 19.6%.
  - **Blades.** With the blades hex tiled too, pan flicker was 22.6%, so the blades keep a single sample.
  - **Tests.** `UOpenGolf.Visual.RangeTerrain` passed on the final state. `UOpenGolf.Range.Terrain` passed on the same
    build with hex-tiled blades.
  - **Cost.** Pixel instructions: surface 972 → 1284, rough 1222 → 1534; the blades are unchanged.

### Still unverified

- **Generated folder.** The leftover `Terrain/Generated/Vegetation_01A219615156749AA8C3E368993EA5B4` (untracked) still
  needs `generated_folders.py --root /Game/UOpenGolf/Terrain/Generated --apply`. Another session's automation run was
  in progress, so no editor was launched for it.
- **Owner review.** Hand-painted edges, then a shimmer run on them.
- **Capture size.** It changed between runs (1959 × 1958 → 1959 × 1535) after the editor layout changed. Use the
  same layout for later comparisons.
- **Other checks.** Not yet run:
  - frame timing, including the hex tiling's extra texture samples
  - the course-pack cook check
  - a DebugGame rebuild and `UOpenGolf.Content.Naming` in DebugGame
  - Windows

## Content naming and layout · 2026-11-25

### What changed

The owner asked for meaningful, Epic-style names across the game, kept that way from now on. The rules are in
[Content naming](ContentNaming.md).

- **Rules and checks.**
  - Name helpers: `asset_naming.py` (Python) and `OpenGolfAssetNames.h` (C++). Generators build their names with them.
  - `Assets/Scripts/check_content_names.py` checks names and folders offline; `test_check_content_names` fails the
    script tests on any new problem.
  - `UOpenGolf.Content.Naming.Assets` checks each asset's prefix against its class and that no redirector is left.
  - `UOpenGolf.Content.Naming.Actors` checks the labels in every project map.
- **Hunter Ranch, rebuilt** with `build_course.py`:
  - The map is `L_HunterRanch`, with `DA_HunterRanch` and `DA_HunterRanch_Terrain`.
  - 460 ground squares sit under `Generated/Tiles/Tile_<x>_<y>_<GUID>/`, as meshes and actors such as
    `SM_Rough_Tile_0_-10`, filed under `Terrain/<Surface>`. They were `CourseTile_<x>_<y>` actors with
    `SM_Coastal*` meshes.
  - The lake is `SM_Lake_01`.
  - The hole 1 tree was recorded and placed back by `course_actors.py` as `BP_Tree_IslandTree02_Hole01`.
  - Backup: `Saved/CourseDesign/Backups/20261125-181211-before-content-naming/`.
- **Committed content renamed** by `Assets/Scripts/rename_content.py`, from the plan in `content_renames.py`: 330
  assets moved.
  - The startup map is `L_SavannaRange`.
  - The course kit's "Coastal" surfaces are `M_TerrainSurface`, `MI_TerrainSurface_<Surface>` and
    `DA_TerrainSurface_<Surface>`; its grass clumps are `SM_TerrainGrass_Tall` and `_Short`.
  - Third-party textures take role suffixes (`T_Jacaranda_Leaves_N`, `T_Rock029_D`, `T_NE_Branch_N`).
  - Tree parts are separated (`MI_Jacaranda_Leaves`, `SM_IslandTree02_Canopy`).
  - Savanna tree presets are numbered within each kind (`DA_SavannaTree_Outer_00`).
  - OpenGolfSavanna moved from type folders to feature folders: `CutTurf`, `Grass`, `Ground`, `Surfaces`,
    `NatureEssentials`, `Shared`.
  - `/Game/UOpenGolf/Art` became `Effects`, `M_Water` moved to `Water/`, and `M_Pole` became `M_FlagstickPole`.
  - All 81 redirectors were fixed up and deleted.
  - The unused club-face textures and two orphaned vegetation runs were deleted.
  - Backup: `Saved/AssetBackups/20261125-180757-content-rename/`, taken after the moves and before the clean-up. The
    untouched originals are in Git.
- **Range labels.** The range map's actors were relabelled: `Landscape_West`, `SM_Fairway_Ground`, `Trees_01`–`38`,
  `Colliders_SavannaTree_Near_00`, `RangeSettings`, `Environment_Daylight`, `TerrainArea_SavannaRange`.
- **Code and scripts.**
  - Every path in C++, the INI files, scripts, tests and docs was updated. The test map paths are in one header,
    `TestMaps.h`.
  - The Coastal tests became `UOpenGolf.Range.Terrain` and `UOpenGolf.Visual.RangeTerrain`, with
    `-RangeCaptureLabel`, `-RangeCsvProfile` and `grass_stability.py --profile terrain`.
- **Editor tool.** `UOpenGolfContentTools::FixUpRedirectors` is the engine's redirector fix-up without its report
  dialog, which crashes a headless editor.
- **Config.**
  - The Asset Manager's map scan now points at `/Game/UOpenGolf/Maps`.
  - OpenGolfOnline no longer claims a content folder.

### Verified

All runs: Linux, UE 5.8.4 Development editor, one headless editor at a time.

- **Build.** The C++ builds with no warnings.
- **Script tests.** All four suites pass: 168, 147, 88 and 54 tests. Before this change they were 153, 127, 88 and 54.
- **Name check.** `check_content_names.py` reports no problems.
- **Automation.** These suites passed:
  - `UOpenGolf.Content.Naming` (2)
  - `UOpenGolf.Smoke` (1)
  - `UOpenGolf.Course` (33, including all five `HunterRanch` tests on the rebuilt course)
  - `UOpenGolf.Training` (3)
  - `UOpenGolf.Minimap` (11)
  - `UOpenGolf.Environment` (2)
  - `UOpenGolf.Physics` (24)
  - `UOpenGolf.Hud`, `UOpenGolf.UI` and `UOpenGolf.Calibration` (1 each)
  - `UOpenGolf.Online` (3)
- **`UOpenGolf.Range`** passed 32 of 33.
- **Rendered.** `UOpenGolf.Visual.RangeTerrain` and `UOpenGolf.Visual.HunterRanch` passed in an offscreen
  rendered editor (`-RenderOffscreen -ResX=1792 -ResY=1087`). Captures:
  `Saved/Automation/RangeTerrainReview/AfterNaming-20261125-182828` and
  `Saved/Automation/HunterReview/AfterNaming-20261125-183011`.

  A visual check of the tee, green, edge, bunker and Hunter Ranch hole 1, 9 and 12 views found no missing or
  default materials. The hole 1 tree is in place. No shimmer comparison was made: renames change no asset data, and
  no earlier capture of the same views survived to compare against.

- **Packaging.** `ue.sh package` (Linux Development) cooked with no warnings or missing imports, and its 60-second
  start check passed. The packaged game loaded `/Game/UOpenGolf/Maps/L_SavannaRange` (report
  `Saved/Automation/20261125-103351-package-UNT9Fz`).

### Failing and unverified

- **Four failing tests.** None of them touches renamed content:
  - `UOpenGolf.Range.WindControls`: the play bar has new controls.
  - `UOpenGolf.Menu.RoundSetup`: chip lookups on the round-setup page fail; the page has changed.
  - `UOpenGolf.Profile.Avatars`: textures report 0×0 under NullRHI.
  - `UOpenGolf.LaunchMonitor.OpenConnect.ReconnectIsolation`: a network listener test.

  No earlier report survived to show whether they failed before this change.
- **DebugGame binaries.** They are not rebuilt; the owner's DebugGame editor needs a rebuild to load the new C++.
- **Not checked:** a Hunter Ranch course pack cook (`package_course.py`), Windows, and shimmer and frame time after the change.
- **Risks** of the rename (LFS growth, a stale DebugGame editor, the course pack and base game needing to ship
  together, paths outside the repository) were listed in [Content naming](ContentNaming.md) at the time.
  Tree collider risks, and how to give a new tree its colliders by hand, are in
  [Course vegetation](CourseDesign/course_vegetation.md#3c-add-colliders-to-another-species-by-hand-in-the-editor).
- **Follow-up fix.** `ApplyVegetationWind.py` failed on any course-plugin tree in the wind list (the Hunter Ranch
  island tree since 2026-11-24): its backup looked up only the base-game mounts. It now resolves every plugin with
  content. Not run in the editor since the fix.
## Hunter Ranch tree: Island Tree 02 as a blue-oak stand-in · 2026-11-24

### What changed

No open-licence blue oak model was found on Poly Haven or Sketchfab. The owner chose Poly Haven's Island Tree 02
(CC0) for now; the guide is [Course vegetation](CourseDesign/course_vegetation.md#3-get-a-tree-actor).

- **Source.** `FetchPolyHaven.py island_tree_02` pins the `.blend` and its 10 textures.
- **Exporter.** The jacaranda's Blender exporter is now the shared `blender/tree_export.py` (`TreeSpec`). The
  course's `Plugins/HunterRanch/Scripts/ExportIslandTree.py` builds `<art root>/IslandTree02/IslandTree02.blend`:
  - 9 m tall at scale 1
  - leaves at 0.9 times and their density at 2.6 times the source's, after scaling
  - 921,882 triangles: trunk 27,298, twigs 198,725, leaves 695,859
- **Colour.** The leaf `Tint` (1.051, 0.954, 3.583) and `Saturation` 0.387 are fitted to the foliage colour of the
  owner's reference photo (`export_rules.chromatic_tint`, `fit_saturation`). A tint alone would need about 5.75 times
  on the leaves' weak blue channel.
- **Import.** `ImportSavannaAssets.py` imports a manifest into the plugin it names (`import_destination.py`), using
  the savanna's shared card and solid parents, and applies its material settings. It now matches mesh slots by
  exact name, then the longest prefix. The old first-prefix match gave all three island tree slots the trunk
  material.
- **Assets.** The assets are in `/HunterRanch/Vegetation/Trees/IslandTree02/` (69 MB), with wind registered as
  `BroadleafTree` (150 m hold-still).
- **Blueprint.** `BuildTreeBlueprint.py` with `tree_blueprint_rules.py` made `BP_Tree_IslandTree02`.
- **Hole 1.** The owner's hand-placed `SM_Jacaranda_Hole1` (scenery only, pitched 10°) was replaced by
  `BP_Tree_IslandTree02_Hole1` at the same X/Y and yaw, upright on the ground and sunk 10 cm. The map was saved;
  its backup is `Saved/CourseDesign/Backups/20261125-064948-hole1-tree/`.

### Verified

- Linux, UE 5.8.4, Blender 5.0.1, the owner's DebugGame editor (one editor).
- Script tests passed:
  - OpenGolfSavanna scripts 88/88, including the import destination and slot tests
  - Blender rules 54/54, including the tint and saturation tests
  - OpenGolfCourse scripts 127/127, including the Blueprint rule tests
- The jacaranda re-exported through the shared exporter matches its pre-change export: same manifest, same textures
  and same FBX sizes.
- MCP checks:
  - `SM_IslandTree02` has Nanite with Preserve Area.
  - The wood helper collides on its triangles, with Nanite off; the canopy has one convex hull.
  - The leaf, twig and trunk slots each have their own instance, with savanna parents.
  - The Blueprint's parts have the profiles `NoCollision`, `BlockAll` and `OverlapAll`, the right tags and the right
    visibility.
  - Nothing changed under `/OpenGolfSavanna`.
- Look: Blender previews and editor captures of hole 1 are in `Saved/Automation/IslandTree02/`. The crown colour
  share (1.06, 1.00, 0.84) is close to the photo's (0.98, 1.03, 0.81). Its brightness relative to the ground is
  0.29, against the photo's 0.17.

### Still unverified

- Shots into the trunk and crown in Play.
- `UOpenGolf.Course.HunterRanch` and `UOpenGolf.Visual.HunterRanch` after the change.
- Shimmer and slow-motion sequences, wind at 10 and 20 mph, frame time, and the pack install check.
- The editor captures are look checks, not shimmer evidence.
- The hole 1 tree is in `Course.umap`, not a vegetation level.

## Full-width course lobby · 2026-11-24

The round lobby now fills the menu. The course preview and tabs stay above the scrolling settings, and the selected holes, par, distance and start button stay at the bottom. Course information moves under the settings on a narrow window. Back returns to the selected card and search.

- UE 5.8.4 on Linux. The Development game and both the Development and DebugGame editors built successfully.
- The rendered course browser test now exercises the same lobby from 800×600 through 2560×1080. With Hunter Ranch installed it also exercises the hole picker at 150% text and high contrast. The interactive editor was open after the build. The new automation and rendered captures are pending.

## Hunter Ranch course orientation · 2026-11-24

The course builder now maps east to +X and south to +Y. Terrain, playable surfaces, boundaries,
the lake, tees, cups and aim points share that conversion. Saved author corrections use geographic
east/north for both older maps and newly built maps.

- Rebuilt `/HunterRanch/Course/Course` from cached public sources on Linux with UE 5.8.4.
  The map contains 460 terrain squares, 228 surface regions and one lake. The previous plugin and
  corrections are backed up under `Saved/CourseDesign/Backups/HunterAxes/`.
- All 5,760,000 exported heights match the north-up source at the expected sample centres.
  Route lengths match for all 18 holes. Reading the old and rebuilt assets reproduced the same
  correction data, including hole 2 White and hole 10 Silver and Red.
- The Development editor built successfully. All 120 course-script tests passed.
  The asset-script suite ran 153 tests with four existing skips.

## Round setup tabs, course information and random wind · 2026-11-24

### What changed

The owner sent three screenshots of another simulator's match setup as the model for the round setup page. The rule
was to take the structure without copying it, and to offer only what the game supports. Owner decisions:
- tabs **Players · Match · Course**, with the holes at the bottom of Course rather than in their own tab;
- Players shows the signed-in player, or nothing;
- a sidebar with **Course information** (location, elevation, par, designer, total distance) and **Course conditions**;
- no wind choice: each round gets a random wind of 0–13 mph from any direction, fixed for the round;
- no time of day: rounds are played in daylight;
- elevation is shown only and does not change ball flight;
- course scripts, folders and display names no longer mark the course as unfinished.

**Page.**
- `SRoundSetup` has Players / Match / Course tabs.
  - Players shows the signed-in player's avatar and name.
  - Match has the Gimmie switch and the 3 / 6 ft radius.
  - Course has the green speed, tee chips and the holes.
- The sidebar (`SCourseInformation`, `SCourseConditions`) shares an `SWrapBox` with the tabs, so it moves under them
  on a narrow window. Reset to defaults and Start round sit at its foot.
- The wind slider, quick picks, direction pad and time-of-day chips are gone.

**Wind and daylight.**
- `FOpenGolfRoundSetup::RollWind` picks a whole speed from 0 to 13 mph and a whole direction from 0 to 359°.
  The direction is world-fixed (clockwise from +X).
- The wind is rolled when the page opens, on Play again, and by the game mode when a travel URL carries none.
- `?Time=` is gone, and old URLs that carry it are ignored.
- Rounds set the sky's Day preset after `BeginPlay`.
- The definition's `WindMph` / `WindFromDeg` are removed.

**Course information.**
- `UGolfCourseDefinition` gains `Location`, `Designer` and `ElevationM`.
- `prepare_course_site.py` measures the elevation as the median ground inside the course boundary
  (`GroundGrid.elevation_inside`); for Hunter Ranch that is 263.0 m.
- The builder copies the elevation from the layout and the `location` / `designer` from the site recipe.
- Hunter Ranch's recipe now gives "Paso Robles, California" and "Ken Hunter Jr. and Mike McGinnis".

**Names.**
- The course builder, layout module and its tests take plain names: `build_course.py`, `course_layout.py` (with
  `make_layout()`) and `test_course_layout.py`.
- The builder no longer adds a status suffix to the display name. Its log marker is `COURSE_BUILD_COMPLETE`.
- The Course Designer says **Build course** and defaults to `/<Course>/Course`.
- Tests, packaging and docs use `/HunterRanch/Course/`.

### Verified

- RED before the code:
  - the plugin test did not compile without `RollWind` / `RoundWindRelativeFromDeg`;
  - the page test did not compile without the panels header;
  - the elevation tests failed with `AttributeError`.
- The Development editor build, the full `-DisableAdaptiveUnity` editor build and the Development game-target build pass
  with no warnings.
- The script suites pass: 117 tests in `Plugins/OpenGolfCourse/Scripts`, and 153 in `Assets/Scripts` with 4 existing
  skips.
- `elevation_inside` on the staged Hunter Ranch ground gives 263.0 m, matching an independent GDAL check
  (median 263.0 m, range 245.7–284.7 m inside the boundary).

### Still unverified

- The Hunter Ranch orientation repair rebuilt the course at the new package path with the round setup information.
  See the orientation entry above for checks against the rebuilt map.
- **Automation:** `Course.Play.RoundSetup`, `Menu.RoundSetup`, `Course.HunterRanch.BackNine` / `.PickedHoles` /
  `.RolledWind` / `.Round`, `Range.HolePlay`, `Visual.CourseBrowser` (narrow and wide captures), and every suite still
  pending from the entry below.
- The rendered look of the tabs and sidebar, and gamepad navigation between the tabs and the sidebar.
- **Course pack:** the Hunter Ranch pack must be re-cooked, because the definition's properties changed and its path
  moves.

## Round setup, fairway speed and Space fast-forward · 2026-11-24

### What changed

The owner asked for a reusable way to set a course round's conditions before play, a game-wide fairway speed, and a way
to fast-forward a long roll. Owner decisions:
- a full **Round setup** page opened by a course card's Play;
- the wind fixed over the course and picked against the first played hole's tee shot;
- a Space tap skips to where the ball stops, and a hold plays it fast while held;
- the speed-up uses the game clock (global time dilation).

**Round setup.**
- `OpenGolfPlay::FOpenGolfRoundSetup` (OpenGolfCourse `Play/`) holds a course round's setup:
  - tees and green stimp (8–15);
  - wind: any whole mph from 0 to 25 on a slider, with None, Calm 3 mph and Windy 15 mph as quick picks;
  - wind direction in 45° steps;
  - Gimmie on/off at 3 or 6 ft;
  - time of day: Morning, Midday or Sunset;
  - the holes, as all, front 9, back 9 or any ticked set.
- The setup travels in the URL. The game mode reads it in `StartPlay` and plays the holes in ascending order.
- The range holds the setup's wind in world space: the chosen direction turned by the first tee shot's bearing.
- The environment's preset is set after `BeginPlay`.
- `SRoundSetup` and `SChoiceChips` are new. The tee-set button moved from the course card to the page.
- Each row puts its control under the label, and the chips and hole boxes wrap, so no label is cut off on a narrow page.
  **Reset to defaults** sits beside **Start round**. Both follow owner feedback from a first look at the page.
- The final scorecard sums each nine played by the real hole numbers.
- **Play again** reuses the setup. `UGolfCourseSubsystem` remembers each course's last setup for the session.

**Fairway speed.**
- Game Defaults › **Fairway speed** offers 6, 7.4 (standard), 8, 9 and 10 ft on the stimpmeter, for every fairway in
  Training and rounds.
- At 7.4 ft the fairway is the fitted catalog value, bit for bit. Other readings scale it by the green's stimp solve,
  which now also takes grass form drag.
- The disabled "Fairway firmness" and "Time of day" placeholder rows are gone from Game Defaults.

**Gimmie.** The choices are Off, 3 ft and 6 ft everywhere. Saved 5, 8 and 10 ft become 6 ft.

**Fast-forward.**
- `UShotFastForward` sits on the player controller. While the ball is on the ground, holding Space plays at 4x and a
  tap plays at 60x until rest. It is back to 1x on rest, on cup capture, on a new shot, when the ball leaves `Rollout`,
  and with a menu or drill dialog open.
- The ball's 12-steps-per-frame cap scales with the dilation.
- The world's `MaxGlobalTimeDilation` is raised to the skip rate at runtime (the engine default is 20).
- There is no on-screen hint or caption for Space (owner request).

### Verified

- Development editor build, full `-DisableAdaptiveUnity` editor build and Development game-target build pass with no
  warnings (Linux, 5.8.4).
- The new headless tests failed to compile before the code existed (RED). Those were `Course.Play.RoundSetup`,
  `Course.Play.FastForward`, `Physics.FairwayStimp` and the `Menu.PreferenceValidation` additions. The game-side tests
  (`Menu.RoundSetup`, `Course.HunterRanch.BackNine`/`.PickedHoles`, `Range.FastForward`, the `Range.FrameRates` case and
  the `Visual.CourseBrowser` step) were written before their code, but no build ran in between.
- A Python mirror of `StepGround` and the stimp solve shows these readings:

  | Case | Reads | Note |
  | --- | --- | --- |
  | Fitted fairway | 7.397 ft | |
  | 6, 8, 9, 10 ft settings | within 0.005 m of target | |
  | Stimp-10 green | 9.97 ft | rolling friction 0.07466, matching the documented 0.0747 |

### Still unverified

- **No automation test has run yet.** The owner's DebugGame editor was open, so no second editor was started; every
  suite listed above, plus `UOpenGolf.Course` and `UOpenGolf.Range`, is pending.
- Rendered look of the Round setup page (`Visual.CourseBrowser` saves `Menu/RoundSetup-narrow.png`) and gamepad focus
  on the page.
- A real round with the setup's wind and time of day, and the Python fairway numbers in the engine.
- Fast-forward feel in a real round:
  - fast grass sway during a skip;
  - the tracer's coarser points at 60x;
  - Space after a mouse click on a HUD button.
- The DebugGame rebuild, Windows and packaged builds.

## Hunter Ranch downloadable course and Course Designer · 2026-11-24

### What changed

A Codex session began the [Course Designer](CourseDesign/course_designer.md) and a downloadable Hunter Ranch
on 2026-11-24. This entry finishes that work and makes it accurate to play. Owner decisions:
- one map per downloadable course, with Savanna kept as the startup map
- a public catalog, with the host chosen later
- keep the OpenStreetMap data and publish the derived layout under ODbL

**Layout data.**
- Fairways that the map stores as multipolygons are now read; that is 21 fairways previously missing.
- Lakes come from `natural=water`, `water=pond` and `golf=water_hazard`. Only one of the ten mapped lakes lies inside
  the course boundary; the other nine are vineyard ponds.
- Outlines are smoothed and cleaned so none cross.
- One cup per green is chosen on flat ground at least 4 m from the edge.
- Tee sets are placed by published yardage, then moved onto nearby level ground, each with a tee pad.
- Author fixes live in `Assets/Data/CourseDesign/HunterRanch/corrections.json`. `review_course_layout.py` draws every
  hole over NAIP 2022 aerial imagery and checks tees, cups and route lengths. Holes 2 (White) and 10 (Silver, Red)
  needed tee corrections. Hole 2's White tee measures about 30 yd longer than published, because no separate tee box
  is visible.

**Ground.**
- `OpenGolfTerrainTiles` triangulates each 64 m square with every outline as a constrained edge, so surface borders
  follow the outlines.
- Spacing: greens and bunkers 0.5 m, tees and fairways 1 m, rough 2 m. Before this, every surface used a 4 m grid.
- Neighbouring squares share identical edge vertices.
- The lake has a flat water surface (`M_Water`, procedural).
- `ImportElevation` now checks only the elevation grid (`ValidateElevation`); the legacy single-area budget does not
  apply to squares.

**Play.**
- A ball at rest in a lake or out of bounds costs a stroke and is replayed (`PenaltyAt`), and the HUD status line
  says why.
- The Courses card has a tee-set picker and one **Play** button.

**Downloads.**
- A new course mounts and plays without a restart.
- An update of a mounted course and an uninstall finish at the next start.
- Downloaded courses show **Update** and **Uninstall** on their card; catalog courses get a **Download** card.
- `package_course.py` publishes the ODbL layout beside each pack.
- `check_course_install.py` accepts Unreal's exit code 1 after `-TestExit`.

**Designer.**
- Paths come from the site recipe.
- **Save** removes replaced ground squares and lakes (`generated_folders.py --course`).
- **Save corrections** writes edits back to the corrections file.

### Verified

- Python: 105 course-script tests and 153 `Assets/Scripts` tests pass (4 skipped).
- C++: Development editor and game builds pass, including a full build with `-DisableAdaptiveUnity`.
- `UOpenGolf.Course` (23 tests) and `Range.HolePlay` passed on Codex's snapshot before these changes.
- After all changes: `UOpenGolf.Course` (26 tests) and `Range.HolePlay` pass.
- `Visual.CourseBrowser` passes after one fix. It expected exactly "1 installed", but course plugins are listed in the
  editor too, so it now expects the subsystem's own count.
- New or changed tests pass: `Course.Terrain.Tiles`, `Course.Terrain.Definition`, `Course.Play.Penalties`,
  `Course.HunterRanch.Round` and `Course.HunterRanch.Water`.
  - Round checks every hole's cup surface, tees, ground and opening aim, then plays 1 to 18.
  - Water chips a real ball into the lake and checks the penalty stroke and the replay.
- The course builds headless in 38 s: 460 squares, 721 meshes, 228 surfaces, 1 lake. The content is 100 MB
  (38 MB before).
- Packaged Linux (Development): `check_course_install.py` passes absent, install (mounted and played in the same
  session), offline play, uninstall and absent, for the third test pack and again for the fourth after the last fix. Each pack is 92 MB;
  the base package holds no course content.
- Rendered (off screen, 1792×1087, one editor): `UOpenGolf.Visual.HunterRanch` captured tee, approach and green
  views of holes 1, 9 and 12, 20 frames each, in `Saved/Automation/HunterReview/`. Surface borders follow the outlines
  smoothly and bunkers sit in the ground.
  - Still views changed by a mean of 0.13–0.15 grey levels per frame, with no pixel changing by more than 8, so there
    is no visible shimmer.
  - The green views pan 5 cm per frame and kept changes above 8 levels to 0.02–0.17 % of pixels.
  - Every view logged 8.3 ms per frame. That is the 120 fps cap, not a GPU measurement.
  - Only hole 1 shows its flag, because the capture plays hole 1.
  - No before/after pair exists: this is a new map, and Codex's earlier 4 m build is kept in `Saved/CourseDesign/Backups/`.

### Still unverified

- Owner visual review. The course has no trees, uses the coastal surfaces, and the coastal environment's sea shows on
  the horizon, which is wrong for inland Paso Robles.
- Windows packs, S3/CloudFront hosting, and the full automation suite after these changes.
- DebugGame builds; the owner rebuilds those.
- Tee and cup positions are estimates. Green contours come from 1 m lidar, with no hand shaping.
- Pack size: 92 MB may need coarser rough beyond the boundary, or Nanite.

### Follow-up: tee pads, performance and review fixes · 2026-11-24

The owner noticed that hole 2's White tee had no tee turf. A cloud review of the branch ran at the same time.

**Fixed.**
- Tee pads were built at the tees estimated from the map, before the author's corrections moved them. Hole 2 White
  sat in rough, and hole 10 Silver and Red sat on fairway. Site preparation now builds each pad at the corrected tee.
  The layout review and `Course.HunterRanch.Round` both check that every tee of every set is on a tee pad. On the old
  layout the review flags exactly those three tees; after preparing again it is clean.
- `IsRoundComplete` turned true when the last ball dropped, 5 s before that hole reached the scorecard. Opening the
  menu in that window cached a final card without the last hole. The round now completes once its last hole is
  recorded.
- The Courses card totalled yards by tee index, but the round finds each hole's tee by set name.
  `FGolfCourseHole::FindTee` and `UGolfCourseDefinition::TeeSetYards` now serve both (`Course.Play.TeeSets`).
- A rebuilt lake left its old `Water_<GUID>` folder behind. **Save** now cleans lakes as well as ground squares
  (`generated_folders.py --course`, renamed from `--tiles`).
- The update panel kept showing an earlier helper failure after a new attempt failed. A new attempt now clears it.
  This is part of the Linux update work, and no test covers it.

**Performance.**
- Rough is built at 2 m within the play area (the boundary grown by 25 m) and at 4 m beyond it, where 54 of the
  ground's 76 MB was rough.
- Ground meshes keep the elevation grid's normals instead of recomputing them per mesh, which could not see across
  square edges, and skip lightmap UVs, which dynamic lighting never uses.
- Not changed: Nanite for the ground, and the 0.5 m spacing along every square edge. Nanite may open cracks at square
  edges at a distance, and coarser edges need a change to how neighbouring squares agree on edge points. Both need a
  rendered comparison first.

**Verified.**
- 115 course-script tests pass, as do the Development editor and game builds, including `-DisableAdaptiveUnity`.
- The course was rebuilt headless in 26 s, after backing up the old one to
  `Saved/CourseDesign/Backups/Course-20261124-164752`. It has 460 squares and 722 meshes.
- Sizes: rough fell from 54.0 to 37.6 MB, the ground squares from 76 to 60 MB, and the whole course from 100 to 84 MB.
- Unreal reports the ground meshes' build settings: normals and tangents are not recomputed, there are no lightmap
  UVs, and there is one UV channel.
- `UOpenGolf.Course` passes 28 tests, including the new `Course.Play.TeeSets` and the tee-pad check in
  `Course.HunterRanch.Round`. `Range.HolePlay` passes.
- Rendered, off screen, with one editor: all 180 `Visual.HunterRanch` frames match the earlier review in
  `Saved/Automation/HunterReview/`, to a mean of 0.7 grey levels or less below the horizon. The coarser rough
  beyond the play area does not show in these views. Holes 2 and 10, whose tees moved, are not among the captured
  holes.

**Still unverified.**
- Owner review of holes 2 and 10 in Play.
- A new pack. The 92 MB fourth test pack predates these changes; the next pack needs a new version.

### Follow-up: stall at each hole change · 2026-11-24

The owner saw lag after holing out, while the camera moved to the next hole. The DebugGame editor's log showed that
the hole map (the minimap's picture) was rebuilt on the game thread at every hole change. On Hunter Ranch this took
0.7–1.5 s, and on Savanna about 0.3 s.

Most of that time went on the distance-from-play field: 558–1330 ms on Hunter Ranch. Every 3 m sample measured its
distance to all 228 surfaces, and walked each outline up to three times.

**Changed.**
- `FOpenGolfPlayDistance` measures distance from play only up to 66 m, the farthest the dimming can tell apart.
- It measures only from the surfaces within reach of the hole's frame.
- One pass over each outline now answers both questions, inside or not and how far (`DistanceFromOutline`). This also
  speeds up grass scatter.
- The capture is read back from the GPU without waiting for it (`FHoleMapReadback`).
- A worker thread builds the distance field, dims, shades and contours the picture, and builds its mips.
- The game thread then publishes the picture, frame and heights together, so the minimap never mixes two holes.
- A result made stale by a newer hole change is dropped.

## Player badge, short club label, avatars · 2026-11-24

### What changed

**Short club label.** The club button shows the short label (DR, 3W, 7i, PW, PT) instead of the full name, in the
course tiles' number font (`HudStyle::ValueFont`, Bold 18 with their shadow). This covers both a club picked by hand
and the club Auto club picks. Screen readers still hear the full name. The button is as wide as the widest label, so
it is much narrower than the "Pitching Wedge" width it had. That may resolve the open regression below, where Place
ball and Record became unreachable at 150% HUD and text; this has not been rerun.

**Player badge.** In a course round, a signed-in player's avatar (36 px circle) and display name sit right of the club
button, in the same toolbar tile and font. A name wider than 220 px ends in an ellipsis. Nothing shows while signed
out or on the range.

**Avatar.** The game shows, in order:

1. the built-in avatar the player picked for this account;
2. otherwise the account picture that Auth0's `/userinfo` names (`picture` claim);
3. otherwise the default avatar (Golfer).

The pick is a local preference (`AvatarId`, with `AvatarAccount`, the account key it was picked for). Another account
signed in on the same computer ignores it.

**Account picture.** OpenGolfOnline keeps the `picture` address and downloads it (`OnlinePicture`):

- https only;
- no credentials (no Authorization header, no cookies);
- 15 s timeout and 1 MiB limit;
- PNG or JPEG only, at most 2048 px a side, centre-cropped to 128 px.

The download is not repeated while the address is unchanged. A failed one is retried at the next token refresh. Sign
out, a change of account and a changed address clear it. The picture is not cached on disk, so an offline start shows
the default avatar.

**Settings › Player › PROFILE.** The empty right half of the profile section now holds the avatar picker: the account
picture tile (when there is one), then 24 built-in avatars. The shown one has an accent ring, with its name in the
caption. A pick waits with Settings' other unsaved changes, so the footer shows **Unsaved changes** and Apply/Discard
work as for other preferences. The account panel takes the picker through a new `ProfileAside` factory, so the plugin stays independent
of the game.

**Avatars.** 24 Fluent Emoji 3D images (MIT), pinned by `FetchFluentEmoji.py` and imported to
`/OpenGolfSavanna/UI/Avatars` as UI textures (no mips, uncompressed, sRGB). They are always cooked. See
[Player avatars](AssetLicenseRoadmap.md#player-avatars--2026-11-24).

### Verified

On Linux with UE 5.8.4:

- The Development editor build passed, including a full `-DisableAdaptiveUnity` build, with no warnings.
- `python3 -m unittest test_fetch_fluent_emoji test_fetch_polyhaven` (in `Plugins/OpenGolfSavanna/Scripts`): 11 passed.
  One of them checks that the fetch list and `AvatarCatalog.cpp` name the same avatars in the same order.
- `FetchFluentEmoji.py` downloaded and verified all 24 PNGs (256 × 256 RGBA) and the licence.
- All 24 textures were imported in the running editor through its MCP texture tools and saved. Their UI settings were
  read back. They are stored in LFS.

### Still unverified

- No automation test has run. The new or changed tests need the rebuilt DebugGame editor:
  - `UOpenGolf.Profile.Avatars`
  - `UOpenGolf.Hud.PlayerBadge`
  - `OpenGolf.Online.Picture`
  - `UOpenGolf.Menu.PreferenceValidation`
  - `UOpenGolf.Menu.PlayerProfile`
  - `Visual.RangeHudControls` (expects `8i`, the value font size and the badge's toolbar slot)
- No rendered capture yet of the badge, of the picker's layout, or of the round clip of photos and emoji.
- `ImportAvatars.py`, the rerunnable import script, has not been run. The editor's Slate inspector saw no windows, so
  the import used the editor's MCP texture tools with the same settings.
- A real Auth0 account picture download (gravatar redirect included), and the owner's look review.
- The DebugGame build, Windows and packaged builds.

## Course lie penalties, auto club, minimap lie header · 2026-11-23

### What changed

**Lie penalties.** In a course round, shots from the rough and from sand lose part of their measured ball speed and
spin. The amount depends on the kind of club: woods, irons or wedges.

- A greenside bunker, within 30 yd of the cup, plays as an explosion shot at −40% speed and −30% spin.
- The putter is never penalised.
- Launch angle and direction stay as measured.
- Recorders keep the raw shot.
- Training never applies penalties.

The rules are a reusable `UOpenGolfLieRules` data asset in OpenGolfCourse. A course definition can point at one; an
empty reference plays the standard. The standard values are provisional (see
[Lie rules](../Plugins/OpenGolfCourse/Docs/Reference.md#lie-rules)).

**Auto club.** Course rounds pick the club on the tee and when the ball turns to the pin for the next shot, from the
lie, its penalty and the distance. Carries are PGA Tour averages from TrackMan. Settings › Player › Auto club switches
this off; it replaces the disabled "Club suggestion" row.

**Club button.** The toolbar's club button now names the selected club beside its icon, for example "7 Iron". It is as
wide as the longest name ("Pitching Wedge"), so the toolbar doesn't shift when the club changes.
`Visual.RangeHudControls` now expects:
- the club's name on the closed button;
- a club button wider than the icon buttons but the same height;
- a button size that stays the same when the club changes.

**Club drawer fix.** The owner reported that some clubs in the drawer (7i, 6i) needed two clicks.

- **Cause.** A press focuses its row, and the drawer's scroll box centres a focused row (`InstantScroll`, kept so
  keyboard and gamepad focus stays in view). The row slid away before the release.
- **Fix.** Rows now pick on the press (`EButtonClickMethod::MouseDown`; touch uses `PreciseTap`).
- **Auto club.** It no longer replaces a club picked in the 2 s while a stopped shot is shown (`ClubAtRest`).
- **Tests.** The new rendered `Visual.ClubDrawerClick` presses and releases frames apart, as a hand does.
  `Course.LiePenalty` now checks that a pick is kept and that an untouched club is replaced.
- **RED.** Before the fix, both failed (`Saved/Automation/20261123-233602-club-red`).
- **GREEN.** After it, both passed (`Saved/Automation/20261123-233839-club-green`).

**Club name regression.** `Visual.RangeHudControls` failed in the same GREEN run. With a 150% HUD and 150% text in a
1024 × 640 window, the wider club button leaves Place ball and Record unreachable. This is still open.

**Minimap header.** The header no longer shows "Hole 1 · Par 4" or "Training". It shows the lie, the speed cut beside
it and the spin cut on the right, for example "Rough −10%" with "Spin −20%". The cuts are blank where a lie costs
nothing.

### Verified

On Linux with UE 5.8.4:

- The Development editor build passed, including a full `-DisableAdaptiveUnity` build, with no warnings.
- These headless runs passed in one editor process, with no other editor open:

  | Filter | Tests | Report |
  | --- | --- | --- |
  | `UOpenGolf.Course` | 22, including the new `Course.Play.LieRules`, `Course.Clubs` and `Course.LiePenalty` | `Saved/Automation/20261123-230951-6ZlGdk` |
  | `UOpenGolf.Menu` | 9 | `Saved/Automation/20261123-231038-43iG9a` |
  | `UOpenGolf.Minimap` | 11 | `Saved/Automation/20261123-231054-kEoGPV` |
  | `UOpenGolf.Range.HolePlay` | 1 | `Saved/Automation/20261123-231109-bFfTGE` |

- `Course.LiePenalty` hit the same 7 iron from the tee and from the rough. The rough shot launched at 0.92 of the
  tee shot's speed and 0.75 of its spin; the log reads "Lie …Rough, 7 Iron: ball speed -8%, spin -25%".
- An offscreen Vulkan run at 1792 × 1087 passed `Minimap.RenderedClick` and `Course.LiePenalty`. The only warnings were
  the editor's blocked telemetry upload. See `Saved/Automation/20261123-231421-rendered-minimap` and
  `Saved/Screenshots/Minimap-course-rough.png`, which shows "Rough −10%" and "Spin −20%" with the Driver selected.
- `Minimap.RenderedClick` now also checks the header in a course round, with the ball placed in the rough.

### Still unverified

- The DebugGame build.
- Windows.
- Packaged builds.
- The owner's review of the header's look and of the penalty and carry values.
- A full round played with Auto club and a real launch monitor.
- The club name on the club button. Its Development build passed, but `Visual.RangeHudControls` has not run, because
  the owner's editor was open again.

## Open-ended Distance Practice, lie-only minimap header, two-line hole heading · 2026-11-23

Distance Practice has no shot limit. The distance can change whenever the ball is at rest, and each
change starts a new hit count. Only the Distance Ladder offers 3 or 5 tries. The minimap header no
longer says In flight or Rolling: it keeps the lie the shot was hit from while the ball is in the air,
then names the surface. In a course round the top-right heading is two tiles tall, with "Hole 1" and
"Par 4 · 400 yd" on separate Bold 18 lines.

On Linux with UE 5.8.4, the Development editor build passed, including a full `-DisableAdaptiveUnity`
build. In one guarded editor with no other editor running:
- Six headless tests passed: `Training.Scoring` (3), `Range.ShotDisplay`, `Minimap.Labels` and
  `Range.TrainingGames`. See `Saved/Automation/20261123-223005-Headless-AD82Fl`.
- Four offscreen Vulkan tests at 1792 × 1087 passed: `Visual.RangeHudControls`,
  `Minimap.RenderedClick`, `Visual.DistanceLadderReplay` and `Visual.TrainingTarget`. Two were marked
  with warnings, which came only from the editor's blocked telemetry upload. See
  `Saved/Automation/20261123-223049-Rendered-2MskVx` and
  `Saved/Screenshots/RangeHud/20261123-223246-course-heading.png`.

Still unverified:
- The DebugGame build.
- Windows.
- Packaged builds.
- The owner's look review.
- A rendered shot from the tee box. The rendered in-flight check started from a rough lie.

## Training game picker and winning radius · 2026-11-23

The Training picker shows both games side by side, with a 3 ft, 6 ft, or 10 ft radius and a
choice of 3 or 5 shots or tries. Both games use the same line-touch rule and show a single ring.

On Linux with Unreal Engine 5.8.4, the Development and DebugGame editor builds passed.
Six Development tests passed in offscreen Play at 1045 × 801, including the three scoring tests,
training gameplay, the HUD controls, and the 35 yd replay. The replay stopped 91.5782 cm from
the cup and advanced to 45 yd after the HUD called it on the line. See
`Saved/Automation/TrainingPicker-Development-5ymrBw/index.json` and the captures
`Saved/Screenshots/RangeHud/training-game-picker.png` and
`Saved/Screenshots/RangeHud/20261123-215608-distance-ladder-10ft.png`.

The DebugGame target test passed separately in Vulkan SM6 at 1792 × 1087 offscreen with one
editor and six stationary frames per view with the ring shown and hidden. Compared with the
earlier two-ring Development capture, the 6 ft far-arc continuity stayed at 97.7%, 95.3%, and
100% at 15, 50, and 150 yd, with zero toggles. Ring-box sparkle went from 0.001% to 0.004% at
15 yd and stayed at 0.000% at 50 and 150 yd. A close view and a 3 cm camera move show one
labelled ring. Continuous camera motion was not measured. See
`Saved/Automation/TrainingPicker-DebugGame-gbKpeK/ring-stability.txt` and the frames in
`Saved/Screenshots/TrainingGames`.

## Distance Ladder line touches · 2026-11-23

The ladder now counts a stopped ball that touches the white 3 ft stripe. On Linux with UE 5.8.4,
both Development and DebugGame editor builds passed. A standalone check of the compiled scoring
function passed at 35 and 150 yd, including exact contact and a 1 mm gap.
All five tests passed in one DebugGame editor with Vulkan rendering. The 45 mph replay at 35 yd
stopped 91.578205834662398 cm from the cup, 1.38 mm past the old cutoff. The HUD showed “on the 3 ft
line” and advanced to 45 yd. The report is in `Saved/Automation/LadderLine-whH67k/index.json` and the
1606 × 906 Play capture is in `Saved/Screenshots/TrainingGames/ladder-35yd-rest.png`.
The original session logged distances rounded to tenths of a yard.

## Vulkan Nanite base-pass assertion · 2026-11-23

One of about 11 Linux Play in Standalone Game launches (UE 5.8.4, DebugGame, Vulkan SM6 with
`VK_EXT_descriptor_buffer` bindless, RTX 3060) failed `ByteOffset + NumBytes <= PackedUniformBuffers.Num()`
(`VulkanResources.h:1105`) on frame 3, in the main view's `Nanite::BasePass`. The run just before it, with
the same map, content and config, played 741 frames. The project has no shader code on this path.

The engine source points to a race. With the default `r.RDG.ParallelExecute=2`, the Nanite shading pass
records in `FRDGAsyncTask` tasks that are not awaited when the graph returns. In the first frames, PSO
precaching triggers static mesh updates that unregister and re-register Nanite shading bins. That mutates
the shared pipeline-group sets those tasks read, without `FRDGBuilder::WaitForAsyncExecuteTask()`. This is
inferred from the source; the interleaving itself was not captured. `Config/Linux/LinuxEngine.ini` sets
`r.RDG.ParallelExecute=1`, which keeps passes parallel but awaits them. It replaces an untested
`r.Nanite.ParallelBasePassBuild=0`, which still leaves the pass as an un-awaited async task.

After the change, 30 of 30 offscreen DebugGame Standalone launches of the public map ran 25 s past their
first frame with no assertion. Each log showed `r.RDG.ParallelExecute = "1"`, bindless Vulkan SM6, the same
first-frame PSO creation (100 by frame 3) and a hole-map capture. At the earlier rate, 30 clean runs would
occur by chance about 6% of the time. That rate rests on one failure, and no offscreen baseline was run.
No other editor ran during the batch. Windowed runs, packaged builds, Windows and the CPU cost of awaiting
the tasks are unmeasured.

## Training games · 2026-11-23

Linux UE 5.8.4 Development and DebugGame editor builds passed. The first rendered run passed 18 tests, including Distance Practice, range HUD controls, automatic tee-up, cup placement, and the minimap. The 26 yd tee capture shows both colored zones, the moved flag and matching minimap distance. The run is in `Saved/Automation/TrainingGamesReview/index.json` and the capture is in `Saved/Screenshots/RangeHud/20261123-175631-distance-practice.png`. The owner’s editor opened during the run, so it provides no controlled timing measurement. The expanded dialog, reset and close-target checks were built after this run. Their results are pending.

## Training ring shimmer, game prompt, HUD tooltips and 5-yard steps · 2026-11-23

The owner saw the 6 ft ring shimmer with the camera still, not while shots were played. From the tee
camera (2.2 m up, 70° FOV) the 5 cm edges were 0.3–0.8 px tall, and as `M_ShotTrail` translucency TSR's
thin-geometry and anti-flicker handling skip them, so each jittered frame drew a different dash pattern.
The edges now use `M_TargetRingLine` ([Range assets](RangeAssets.md)), which keeps them at least 2 px
wide on screen, and `UTargetRingMesh` pads the mesh bounds so the grown edges are not occlusion-culled.

Measured with `Assets/Scripts/ring_stability.py` on `UOpenGolf.Visual.TrainingTarget` (Linux, UE 5.8.4
Development editor, Vulkan SM6, 1792 × 1087 offscreen, one editor; six stationary frames per view, rings
shown and hidden). Toggles are the share of far-arc columns that switch between frames; sparkle counts
ring-box pixels changing by more than 16/255.

| Tee view | Far-arc continuity before → after | Toggles before → after | Ring-box sparkle before → after (rings hidden) |
|---|---|---|---|
| Chip (about 10 yd) | 19.4% → 97.7% | 25.1% → 0.0% | 2.595% → 0.008% (0.025%) |
| 15 yd | 38.7% → 97.7% | 36.2% → 0.0% | 2.613% → 0.001% (0.000%) |
| 50 yd | 24.9% → 95.3% | 29.2% → 0.0% | 2.559% → 0.000% (0.000%) |
| 150 yd | 0.0% → 100.0% | 0.0% → 0.0% | 0.144% → 0.000% (0.012%) |

Before the bounds fix, the grown 150 yd target blinked as a whole (60% toggles, 4.27% sparkle). Frames are
in `Saved/Automation/TrainingRings/{Before,After}-frames`. By eye the near rings are continuous white
ellipses, the 150 yd target is a steady 2 px bar, and the overhead view looks as before. In the test's 3 cm
pan step the lower-middle box changes as much before as after (18.05% and 18.13% of pixels), but that box
holds only the ring's near edge, so it is no ring measurement.

Picking the other training game while one runs opens the drill dialog with a caption ("Exit Drill to start
Distance Ladder, 3 tries."): Exit Drill ends the running game and starts the picked one; Restart Drill or Esc keeps
the running game. The Distance Practice slider moves in 5-yard steps. HUD toolbar: the training games button has no
tooltip, the club button's reads "Change Club" and the record button's "Record Shots" (the recording status stays in
its accessible name; failed saves are logged and turn the icon amber). While placing a ball the pointer is the HUD's
ball icon (a software pointer for the crosshair cursor). In the Development editor (one editor, 1792 × 1087) these
passed: `UOpenGolf.Range.TrainingGames` (prompt, pending choice, ring material, UV rows, padded bounds),
`UOpenGolf.Visual.RangeHudControls` (prompt from the HUD, tooltip texts and absence, ball pointer, 5-yard step),
`UOpenGolf.Training.Scoring`, `UOpenGolf.Visual.Menu` and the five shot-recording tests (`UOpenGolf.Menu.GimmieScoring`
passed earlier with the ring change), and the full `-DisableAdaptiveUnity` build passed. The tests were written before each fix
but could only run after it, so there is no recorded red run. The ball pointer is checked by its mapping, not in a
capture. Pending: the owner's DebugGame rebuild and
look review, a measured slow pan from the tee, packaged rendering and Windows. The flat labels remain
sub-pixel from the tee.

## Training target rings, try counter and Distance Ladder · 2026-11-23

The first Distance Practice zones measured 3 yd and 10 yd, not feet, and sat 0.6 cm above the ball-contact ground.
Cut-turf blades are 15 mm (fairway), 20 mm (collar) and up to 55 mm (rough). Within the grass draw distance they hid
the near half of the target, which showed only as specks between blades (owner screenshot of the 25 yd target from the
tee). The target is now white 3 ft and 6 ft rings with flat "3 ft" and "6 ft" labels, 6 cm above the ground. Each ring
edge widens with distance from the tee (5 cm, or 0.15% of the distance, whichever is larger).

The player picks 3 or 5 tries with the game. Distance Practice plays one set at the chosen yardage. Distance Ladder runs
15, 25 … 145, 150 yd: one ball inside 3 ft moves on, and missing every try moves back one target (not below 15 yd).
Balls are scored where they stop. While a game runs, launch-monitor shots wait for the ball to stop and are refused once
the game is finished.

Linux UE 5.8.4: the Development editor build passed, including a full unity build with `-DisableAdaptiveUnity`.
`UOpenGolf.Training.Scoring` (rings, target set, ladder; 3 tests) passed headless with no other editor running
(`Saved/Automation/20261123-191411-6pOHzy`). The DebugGame build, `UOpenGolf.Range.TrainingGames`, the range HUD controls test and
`UOpenGolf.Visual.TrainingTarget` (now with 15 yd and 150 yd tee views) have not run yet. Before-change captures from
the same test were not taken; the owner screenshot is the only before evidence. Rendered ring and label checks
(visibility over the grass, label orientation, stationary flicker, pan), packaged rendering of the engine text material
and Windows are pending.

## Rough mask behind the green · 2026-11-23

Brown zig-zag steps along the back of the green's fringe came from a stale savanna rough mask. It was baked before the
par-4 hole and left desert under the rough beside the back of the green and the greenside bunker. `RefreshRoughMask.py`
re-baked it from the current outlines in the owner's DebugGame editor (Linux, UE 5.8.4, Vulkan SM6, one editor), and
`BuildParFourHole.py` now re-bakes it too. The details were in
the turf workflow guide, whose Savanna sections were removed with the map.

Editor viewport captures show the steps gone. In a slow pan at the back of the green, lower-40% pixels whose second
difference exceeds 16/255 fell from 35.5% to 25.9%. The stationary comparison is inconclusive: editor captures are not a
controlled measurement. A rendered Play run, frame timing and owner acceptance are pending. The 70 OpenGolfSavanna
script tests pass.

## Fringe only around the green · 2026-11-23

The fairway's first-cut band was removed. The fairway now meets the 50 mm rough at its mowing line, and only the green
keeps a fringe, coloured like the old first cut. The details were in
the turf workflow guide, whose Savanna sections were removed with the map. Terrain, physics and outlines are unchanged.

Rendered run: Linux, UE 5.8.4 DebugGame editor (the owner's, in Play), Vulkan SM6, one editor,
`UOpenGolf.Visual.CoastalTerrain` passed, 1792 × 1087 (`Saved/Automation/CoastalReview/NoFirstCut-20261123-215012`).
The before run is `Cloud-FullAfter-20261121-175057`. It came from a separate offscreen Development editor at
1787 × 1081 and has the same turf apart from the first cut and the collar colour. `UOpenGolf.Range.CoastalTerrain`
passed.

| Stationary view | Lower 40% changed, before → after | Worst 5% band changed |
| --- | --- | --- |
| Tee, grass on | 0.002% → 0.001% | 5.137% → 5.707% |
| Tee, grass off | 0.001% → 0.001% | 4.969% → 5.383% |
| Grass edge, on | 0.003% → 0.001% | 5.090% → 5.502% |
| Grass edge, off | 0.002% → 0.001% | 5.017% → 5.315% |
| Close grass, on | 0.024% → 0.037% | 4.767% → 4.644% |
| Close grass, off | 0.002% → 0.008% | 3.876% → 4.107% |

View 9 pan, lower 40%:
- Pixels whose second difference exceeds 16/255 rose from 3.6% to 9.7%, and the mean second difference from 5.9 to
  7.7/255 (`Saved/Automation/CutTurf/NoFirstCut/pan_flicker.py`).
- The rise is in the rough. The rough now fills the old first-cut band in the view's foreground, so it covers 32% of
  the lower frame, up from 15%.
- The fairway-only third went from 0.9% to 0.7%.

Limits:
- No Play view shows the putting green, so the fringe was checked only in editor-viewport captures, and its
  stationary shimmer is unverified.
- The before and after runs used different editor processes.
- Frame timing was not measured.
- Owner acceptance is pending.

## Course weather · 2026-11-21

The saved range uses the reusable OpenGolfEnvironment actor. The plugin material draws a continuous cloud field from Unreal’s shape and erosion volumes. Coverage zero clears the layer. Speed zero freezes cloud drift. The morning and sunset sun angles and brightness were adjusted for the range’s fixed exposure.

Rendered checks use the saved UOpenGolf map in Play on Linux with Unreal Engine 5.8.4, Vulkan SM6 and an RTX 3060. Each stationary view has 20 frames at 1792 × 1087. The previous material and its replacement use the same tee, grass-edge and close-grass cameras, grass switches and anti-aliasing settings. Both runs use one editor.

The capture folders under `Saved/Automation/CoastalReview` are `Environment-CumulusDay-20261121-081006` (previous clouds) and `Environment-FairWeatherDay-20261121-082413` (revised clouds). The latter contains `Cumulus-comparison.jpg`. Measure the captures with `Assets/Scripts/grass_stability.py <folder> --profile coastal`. Timing between screenshot requests includes capture overhead.

| Stationary view | Lower 40% changed, previous → revised | Worst 5% band changed, previous → revised |
| --- | --- | --- |
| Tee, grass on | 0.001% → 0.002% | 6.338% → 7.136% |
| Tee, grass off | 0.001% → 0.001% | 5.917% → 7.012% |
| Grass edge, on | 0.002% → 0.002% | 6.522% → 6.693% |
| Grass edge, off | 0.002% → 0.002% | 6.452% → 6.489% |
| Close grass, on | 0.027% → 0.027% | 6.009% → 7.353% |
| Close grass, off | 0.003% → 0.003% | 5.421% → 6.337% |

Values are mean percentages of pixels changing by more than 3/255 between successive captures. The fixed canopy boxes include visible sky. Pixels changing by more than 16/255 increased from 0.109% to 0.151% at the tee, 0.082% to 0.085% at the green, 0.108% to 0.184% at the edge and 0.151% to 0.194% at the bunker. These measurements include both intended cloud motion and temporal noise. The slow-moving camera sequence completed and its start, middle and end frames showed continuous cloud banks.

Median elapsed time per editor frame between screenshot requests went from 27.07 to 26.57 ms at the tee, 28.69 to 28.54 ms at the grass edge and 30.83 to 31.08 ms close to the grass, with grass on. Standalone packaged frame rate remains unmeasured.

## Cloud shimmer · 2026-11-21

The clouds above shimmered even with cloud speed zero. `AOpenGolfEnvironment` left the cloud component at Unreal's default of 96 view samples per 15 km, so each ray-march step was about 156 m. In `M_Clouds`, one such step is nearly opaque. Unreal jitters each frame's first sample with blue noise, so a pixel alternated between lit edge, shadowed interior and sky. The actor now sets **View Sample Count Scale** to 4 (about 39 m per step). The material and map are unchanged. `UOpenGolf.Environment.Actor` checks the setting and failed before the change.

Rendered runs: Linux, UE 5.8.4 Development editor, Vulkan SM6, RTX 3060, one offscreen editor at a time (`-RenderOffscreen -ResX=1792 -ResY=1087`, 1787 × 1081 captures), same saved map and anti-aliasing settings. Cloud GPU time comes from `-CoastalCsvProfile -csvGpuStats`. It is the median `GPU/VolumetricCloud` over each view's capture frames. Reports are under `Saved/Automation/20261121-09*-cloud-*`, and captures are in `Saved/Automation/CoastalReview/Cloud-*-20261121-17*`.

Cloud review (`-EnvironmentCloudReview`, speed 0, so any change is noise). Columns give the share of pixels in the top 40% that change by more than 3/255 between captures. Clear sky measured 0.034–0.035% in every run.

| View | Scale 1 (before) | Scale 4 | Scale 8 | Cloud GPU ms, 1 → 4 → 8 |
| --- | --- | --- | --- | --- |
| Tee, day | 0.924% | 0.073% | 0.076% | 0.28 → 0.97 → 1.88 |
| Across range | 1.293% | 0.000% | 0.000% | 0.33 → 1.14 → 2.19 |
| Overhead | 1.439% | 0.002% | 0.000% | 0.09 → 0.25 → 0.45 |
| Morning | 1.131% | 0.121% | 0.128% | 0.35 → 1.21 → 2.33 |
| Sunset | 1.004% | 0.123% | 0.114% | 0.42 → 1.46 → 2.82 |

Scale 8 doubles the cost without steadier clouds. At scale 4, all remaining change in the tee, morning and sunset views is in tree canopy at the bottom of the band. A repeat of scale 1 matched its first run to within 0.2 percentage points. A run with the shipped default (no override) reported scale 4.00 and matched the scale 4 row.

Full `UOpenGolf.Visual.CoastalTerrain` (default cloud drift), scale 1 → 4:

| Stationary view | Lower 40% changed | Worst 5% band changed |
| --- | --- | --- |
| Tee, grass on | 0.002% → 0.002% | 6.988% → 5.137% |
| Tee, grass off | 0.001% → 0.001% | 7.056% → 4.969% |
| Grass edge, on | 0.002% → 0.003% | 5.776% → 5.090% |
| Grass edge, off | 0.002% → 0.002% | 5.833% → 5.017% |
| Close grass, on | 0.023% → 0.024% | 6.806% → 4.767% |
| Close grass, off | 0.002% → 0.002% | 5.963% → 3.876% |

Canopy-box sparkle (> 16/255, boxes include sky) fell from 0.153% to 0.050% at the tee, 0.077% to 0.059% at the green, 0.120% to 0.057% at the edge and 0.184% to 0.095% at the bunker. The tee's top 40% went from 1.089% to 0.080%. The cloud pass went from 0.22–0.28 ms to 0.76–0.98 ms in these views. The slow-moving camera (a 5 cm slide per frame) showed continuous cloud banks with no smearing in the start, middle and end frames. Camera rotation, the DebugGame editor, packaged rendering and Windows remain unchecked.

At scale 1, part of the clouds' fine grain was this sampling noise. At scale 4 the cloud bodies look softer; the shapes are unchanged. Sharper billows would need a material change, which needs its own shimmer check.

### Course fairway speed and fixed rough roll

Training and new rounds default to 4.0 ft fairways and 10 ft greens. Course setup allows 2.5 to 6.0 ft fairways in half-foot steps. Rough measures 1.0 ft. The gameplay regression pins reflect the shorter rollout. The reference drive carries 248.05 yd and finishes at 263.96 yd, down from 267.21 yd on the fitted fairway.
