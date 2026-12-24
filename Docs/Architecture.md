# Architecture

## Current foundation

The game module is `UOpenGolf`. Its editor tools, the Course Designer and `uopengolf.CreateWindIndicatorAsset`, are
in the editor-only module `UOpenGolfEditor` (`Source/UOpenGolfEditor`), so the game ships none of them. Its C++ GameMode uses the map's saved range controller
(`AUOpenGolfRange`) and spawns a game-side `AUOpenGolfBall` on its tee. The terrain owns the ground. The flagstick and lighting are saved actors, selectable before Play. Multiple controllers are rejected to prevent duplicate
scenes. Training (Range mode) shots start from the tee; a course round (Hole mode) uses the current lie and counts
strokes and putts. In range mode, the GameMode returns a stopped ball to the tee after the configured delay; the ball keeps
its last shot result until the next launch. The HUD
adds a Slate widget (`SRangeHud`) with shot tiles and a course header with a settings button; the player controller
binds keys (C connect, T disconnect, H replay shot, Tab next club, R tee up, A/D or the Left/Right
arrows held to turn the aim, Space to fast-forward a rolling ball) and runs the shot camera along the ball's aim line. The keys are Enhanced Input
actions and one mapping context built in code (no input assets); a HUD panel that holds keyboard
focus hands its keys to the controller (`ForwardUIKey`), so they act as they would from the viewport. There is no player pawn. A course round plays par 3, 4 and 5 holes, each with its own par, and supports gimmies;
Training places practice lies. `L_TrainingRange`
(`Plugins/TrainingRange`) is the Training map, used for editor and game startup; see
[Training range](CourseDesign/training_range.md). The base game bundles no course: Hunter Ranch and Club Campestre
San José each have their own map in a content plugin (see [Downloadable courses](#downloadable-courses)). On the
Training range the range controller's flag stands on the putting green, and its target line (`TargetLineM`) takes the
place of the tee-to-pin line; a training game adds a flag of its own to the range and takes it away when it ends. A world
without a range controller gets one with daylight and a flag; the ground always comes from a
terrain area.

The top-center wind readout shows whole mph and an arrow pointing where wind blows relative
to the camera. Down means headwind, up means tailwind. It uses the ball's effective wind,
including the captured wind during a moving shot, and falls back to the range without a ball.
Open `/Game/UOpenGolf/UI/WBP_WindIndicator` in the Widget Blueprint Designer to preview
it before Play. Select its WindIndicator child and edit Wind Speed Mph, Wind From Deg and
View Yaw Deg to try directions. The default preview is 10 mph from the right. The saved
Canvas sets the top-center position; gameplay embeds this same asset in the Slate HUD.
The native `UOpenGolfWindIndicator` wraps `SWindIndicator`, sharing the drawing in both views.
The editor command `uopengolf.CreateWindIndicatorAsset` (in `UOpenGolfEditor`) creates the asset only if missing.

### Training games

The GameMode creates one `ATrainingSession` per Training world. It keeps the active drill and the
finished balls. When a shot stops, the session remembers its final transform. When the live ball
moves to its next lie, a collision-free copy takes its place. The session records where each drill
run starts in that list so restarting can clear just that run. Leaving the map clears the session.

To add a game, derive from `UTrainingDrill`, give it a display name and a one-line `Hint`, implement its
start and finish behavior, and return its controls from `MakeSettings`. Add its class to
`ATrainingSession::Games()`. The training games menu reads `Name`, `Hint` and `UsesTries` from the class
default object: only a game that uses tries offers the choices in `TrainingScoring::TryChoices` (3 or 5).
A running game reports its settings through `GetChoice`, so the menu opens on them. The toolbar hosts
the running game's controls. The session forwards each ball at rest to the drill, asks it
whether a launch-monitor shot may be played (`RejectReason`), and lets it finish a delayed change
before the shot (`BeforeShot`).

The target games derive from `UTargetDrill`. It moves the active cup through `PlaceOnSurface`,
supplies that same cup to the ball, and draws `UTargetRings`: one white ring at the chosen radius (3, 6 or
10 ft) with a flat text label, 6 cm above the ground, clear of the fairway's and green's blades. In primary rough the tallest tips
(66–100 mm) can stand through them.
Each ball is scored where it stops with the pure rules in `Training/TrainingScoring.h`, which Distance
Practice (an open-ended hit tally at a yardage the player can change between shots) and Distance Ladder
(15 to 150 yd, with tries per target) apply. A pin move or a
finished game's result waits `AUOpenGolfGameMode::AddressDelayS`, so the player sees where the ball
stopped. The overhead map always captures the full hole using the original cup. Its live pin and
elevation use the active cup.

### Fast-forward

`UShotFastForward`, a component on the player controller, owns Space. Its tap and hold rules are
`OpenGolfPlay::FOpenGolfFastForward` (OpenGolfCourse `Play/`, real time). While the ball rolls on the ground
(`Rollout`, not in the cup), holding plays the world at 4x and a tap at 60x until rest. It is global time dilation, so the
camera's interpolation, the cup drop, the flag and world timers keep in step. `AOpenFairwayBall::Tick` multiplies its
12-steps-per-frame cap by the dilation, so the speed-up holds at low frame rates, and the fixed 120 Hz step stops the ball
where it would at normal speed. The component sets the world's `MaxGlobalTimeDilation` to at least the skip rate, and
returns it to 1x synchronously on `OnBallAtRest` and `OnBallHoled`, so rest timers start in real time. It also drops to
1x on a new shot number, when the ball leaves `Rollout`, and while the menu or drill dialog is open. Vegetation sway uses
the material `Time` node, so it runs fast during a skip.

### Game mode and player controller

`AUOpenGolfGameMode` runs the shot: it takes a launch-monitor shot, checks it, launches the ball and acts when it stops.
`AUOpenGolfPlayerController` binds the keys and routes them. Each keeps what it does in its own parts:

| Part | Where | What it holds |
| --- | --- | --- |
| `FCourseRound` | game mode | The course, its setup, the hole order and the hole played, the tee set, the group's card and the holes done. |
| `IOpenGolfPlayRules` | game mode | What differs between Training (`FRangeRules`) and a hole (`FHoleRules`): when the ball is at address, which lies are cut, what a stopped shot does, which shots are refused and where the next one is played from. `OpenGolfPlayRules::For` gives the play mode's rules; they keep no state. |
| `UShotRecordingComponent` | game mode | Training's shots saved to files and, signed in, to the online profile. |
| `UShotCameraComponent` | controller | The shot camera: address view, follow, glide back, cup zoom, and the terrain and water clearance. |
| `UBallPlacementComponent` | controller | Placing the ball in Training, from a click, the gamepad or the hole map. |
| `FPlayerAim` | controller | A/D turns, Shift, and the hole map's target. |
| `FPlayerScreens` | controller | The menu, test-shot panel, drill dialog and scorecard on the viewport, at the layers in `HudLayers`. |

The game mode and controller keep their public functions, so most callers did not change. A caller that needs only one
part, such as the hole map placing the ball, uses that part (`GetBallPlacement`, `GetShotCamera`).

### Shared assets

Assets that every world uses, but that no level saves, are loaded once per game. `UOpenGolfSharedAssets`
(OpenGolfCourse, a game-instance subsystem) starts loading them in the background when the game starts and holds them
until it quits, so travelling to a course or back to Training reads none of them again. The course kit adds the water
splash and the ripple simulation; the game (`UCourseLoadingSubsystem::Initialize`) adds the wind indicator widget and the
shot trail and target ring materials. A feature takes its asset with `UOpenGolfSharedAssets::Get<T>(this, Path)`, which
waits for a load still running. A path nothing preloaded is read on first use and then kept. Outside a game, such as in
the editor, `Get` loads the asset as before. A missing asset warns once with `Shared asset ... did not load`, and
`check_package_start.py` fails a package whose log has that line.

The built-in player avatars are the game's own content (`/Game/UOpenGolf/UI/Avatars`), not course art. Saved preferences
keep an avatar's id, not its path. Course downloads and the game updater check files with the `OpenHash` plugin's
SHA-256 (`OpenHash/Sha256.h`), so course packs need nothing from the updater.

### Courses and rounds

Each installed course is a `UGolfCourseDefinition` data asset (primary asset type `GolfCourse`) in its course
plugin, such as `/HunterRanch/Course/DA_HunterRanch`: its display name, a soft reference to its map, a menu preview texture (asset bundle
`Menu`), holes, par, length, the round's fixed wind and its lie rules. `Config/DefaultGame.ini` registers the type with the Asset
Manager and always cooks it. `UGolfCourseSubsystem` (a game-instance subsystem, so it survives level travel) loads every
definition with its preview when the game starts; the main menu's Courses browser (`SCourseBrowser`) lists them.
In the editor, `UGolfCourseSubsystem::ScanCoursePlugins` finds the definitions in every enabled plugin of category
**Golf courses**. A packaged game has none of its own and adds each course as its pack mounts (`AddCourse`). A course
added while the game runs is listed at once; its preview loads in the background and the browser redraws its card when it
arrives (`OnPreviewLoaded`). The Course
Designer's build writes the definition and its preview (see [Adding a course](Development.md#adding-a-course)).

**Play** opens the course's **Club House** (`SRoundSetup`, filling the menu while the browser keeps its selection), and **Start round** travels to the
course's map with `?Course=<definition name>` and the setup's options.
- **The page.** Players / Match / Course tabs (`SChoiceChips` driving an `SWidgetSwitcher`) hold the choices: the
  player card and tees, the Gimmie and its radius, and the green speed slider and holes. A sidebar
  (`UI/Menu/RoundSetupPanels`: `SCourseInformation`, `SCourseConditions`) shows the definition's `Location`,
  `ElevationM`, par, `Designer` and length from the picked tees, and the round's wind. The two columns share a
  `SClubHouseColumns` panel, so the sidebar follows the settings on a narrow window. The tabs and bottom action bar stay visible while the body scrolls.
- **The setup.** `OpenGolfPlay::FOpenGolfRoundSetup` (OpenGolfCourse `Play/`): tee set, green stimp, Gimmie, the holes,
  and the round's wind (whole mph 0–13 and a whole world direction, clockwise from +X as the ball reads it).
  `ToOptions`/`FromOptions` carry it as `?TeeIndex=?Stimp=?WindMph=?WindFrom=?Gimmie=?Holes=1-9,12`.
- **The wind is rolled, not chosen.** `RoundConditions::RollWind` rolls it when the page opens and on **Play again**;
  the GameMode rolls one when the URL carries none (a round started from the command line or the Course Designer).
  Reset to defaults keeps it. The page and the in-round Settings row read it against a tee shot
  (`OpenGolfPlay::RoundWindRelativeFromDeg`).
- **Starting the round.** The GameMode keeps the options from `InitGame` and reads them in `StartPlay`, once the
  preferences are loaded, with `RoundConditions::Defaults` (the Game settings' stimp and Gimmie, the first tees, all holes)
  for anything missing. With a known course it runs a round (Hole mode), and the range holds the setup's wind
  (`AUOpenGolfGameMode::GetRoundWind`) whatever the console or HUD set. Rounds are played in daylight: the map's
  `AOpenGolfEnvironment` gets its Day preset after `Super::StartPlay`, once its own `BeginPlay` reset has run.
- `UGolfCourseSubsystem` remembers each course's last setup for the session, with the Game settings' Gimmie radius it
  was started under; when that setting has changed since, the next setup takes it (`FOpenGolfRoundSetup::WithGimmie`).
  In a round, the Settings row calls `AUOpenGolfGameMode::SetRoundGimmie`. There is no ball placement, recording or
  wind panel in a round. When the last golfer finishes a hole, the GameMode waits `HoleOutDelayS` for the banner.
  It then starts the next picked hole or broadcasts `OnRoundComplete` so the player controller shows the final
  `SCourseScorecard` (**Play again** or **Courses**).
- **Leaving a round.** It opens the game's default map (`GameDefaultMap`) with `?Courses`, which reopens the browser,
  or `?MainMenu`. `UTrainingWindSubsystem` keeps Training's wind across this travel, until the starting wind in
  Settings › Game changes.

**Multi-hole courses.** A definition's `Layout` lists its holes in playing order: par, one tee per published tee set
(`FGolfCourseTee`: set name, position and scorecard yardage), the cup and the aim points between them. The round setup
picks a tee set and the holes; the GameMode keeps one world loaded for the round, plays the picked holes in ascending
order (`HoleOrder`), moves the range's tee and cup to each (`AUOpenGolfRange::SetCourseHole`), opens each hole along its
first aim point, and frames the hole map around the route. Each golfer’s score is stored under the course hole number.
After the last picked hole the scorecard sums each nine played and the total against par. `InBoundsCm` gives the
course's boundary, and the level's water bodies its lakes (see [Water](#water)). A ball at rest outside the boundary or
in the water costs one stroke and is replayed from where it was hit (`OpenGolfPlay::PenaltyAt`), and the HUD says why.
A ball that carries a lake and lands beyond it plays on. A definition with an empty `Layout` plays as a single hole
from the range's own tee and cup.

### Water

Water is a hybrid. Unreal's Water plugin draws it, and its ripple simulation rings it; our code decides where it is,
what it does to the ball and what the rules make of it; Niagara splashes it.

| Part | Who does it |
| --- | --- |
| Surface, shoreline, waves, the view from under it | Water plugin: one `AWaterBodyLake` per filled edge, in a `AWaterZone` |
| Where the water is: the outline, level, fill and carved bed | `AOpenGolfWaterBody` (OpenGolfCourse) |
| What it does to the ball: skip, plunge, wade, sink, current | `OpenFairway::Water` and `UOpenFairwayWaterSubsystem` (OpenFairwayPhysics) |
| Rules: in the water, stroke-and-distance or the Training message | `OpenGolfPlay::PenaltyAt` |
| Splash | `FXS_WaterSplash` (Niagara), spawned by `UOpenGolfWaterEffects` |
| Rings | Water plugin's ripple simulation (`BP_FluidSim_01`), placed and pushed by `UOpenGolfWaterEffects` |

A pond or lake is one spline actor, `AOpenGolfWaterBody`. Its outline is the penalty line, the carved bed and where the
water starts; the water itself fills the ground below its level, so nothing about it is kept twice.

- **Outline and level.** A closed spline is the waterline, and the actor's height is the surface. **Fit Level To
  Banks** puts the surface `FreeboardCm` (8 cm) under the lowest point of the bank. It measures the bank on the terrain
  definition where there is one, and with a trace elsewhere.
- **Fill.** `OpenGolfWaterFill::Flood` fills the hole once, with no fluid simulation, when the water is rebuilt.
  - It floods a 50 cm grid of ground heights (the terrain definition's `HeightAt`, else a trace), starting from the
    corners inside the outline that are below the level.
  - It stops `SpillLimitCm` past the outline and reports a spill.
  - It runs a metre (`ShoreSkirtCm`) on under the bank, then traces the edges with marching squares. Islands leave no
    hole: the ground above the level hides the water there.
  - Where nothing is known of the ground, the outline is the edge.
  - The edges are saved with the level (`FilledEdges`), so a packaged game plays them as built.
- **Surface (the plugin).** `RebuildWater` fits one plugin lake to each filled edge, labelled `<Body>_Lake<N>` in the
  Outliner folder `Water` and attached to the body. It reuses the lakes it made before and removes the ones it no
  longer needs.
  - Each lake's spline is the edge at the level, anticlockwise, with linear points. It does not affect a Landscape
    (`bAffectsLandscape` off): our bed carving shapes the ground, not the plugin's brushes.
  - Its depth reaches the deepest ground, so its collision covers the whole bed.
  - The surface material is `MI_GolfPond`, a child of the plugin's lake material tuned to an irrigation pond. The
    underwater view uses the plugin's post process. A body can set either.
  - `EnsureWaterZone` finds or spawns one `AWaterZone` for the level and sizes it to all the water plus 50 m
    (`ZoneMarginCm`), so its ground texture stays sharp at the shore.
  - The terrain builder gives every generated ground mesh a `UWaterTerrainComponent`, so the zone sees our terrain as
    the ground under the water. That drives the plugin's shore blend and depth colour; Training's outer Landscape is
    included as it is.
- **Lakes are built in the editor.** The plugin makes a lake's mesh only in the editor, so lakes are generated there and
  saved with the map. `SyncWaterBeds` rebuilds every body after carving; `RebuildWater.py --map <map>` rebuilds a
  map's water and its zone. A body that has never been built still refills at `BeginPlay`, for physics only, and warns
  that it has no lakes.
- **Waves.** `UOpenGolfWaterWaves` follows the course wind. Under 0.5 m/s the lakes have no waves and their surface
  ripple is nearly gone, so calm water is a mirror. With wind, each lake gets small Gerstner waves running downwind,
  sized by fetch-limited growth over that lake (`FOpenGolfPondWaves::ForWind`), and the ripple grows to full at 9 m/s.
- **Underwater view.** The plugin sweeps from each view on the `WaterView` trace channel (`Config/DefaultEngine.ini`).
  The lakes' `WaterBodyCollision` profile blocks only that channel, so the ball, camera and ground traces never meet
  the water.
- **Physics.** In play the body registers one `FOpenFairwayWaterVolume` per filled edge with
  `UOpenFairwayWaterSubsystem` (OpenFairwayPhysics), which knows nothing of courses or of the plugin: any actor can
  register water. The edge runs on under the bank, but a ball there sits above the level, so the ground itself sets the
  waterline.
  - Every force follows how deep the ball is in: buoyancy and added mass the submerged cap's volume, drag the submerged
    part of its cross-section. So a ball goes into the water smoothly rather than all at once.
  - A ball that meets the water in flight under the critical angle (about 17° for a golf ball), and fast enough, skips.
    Any other plunges, slows within about a metre and sinks at about 0.4 m/s at most, to the bed or `MaxDepthCm`.
  - A rolling ball that reaches water wades: it keeps rolling on the ground while the water drags it and buoyancy
    lightens it. It stops in the water, rolls out the far side of a puddle slower, or sinks once it is fully under.
  - Drag acts on the ball's speed through the water, so a volume with a current (`FlowAtMps`) carries it. Creeks will
    feed this from the plugin's rivers later.
  - The plugin's buoyancy is not used: it needs a Chaos-simulated body, and the ball is integrated by our physics.
  - The result's `bEnteredWater` says the ball met water during the shot. `bInWater` says it ended in the water:
    sunk, or at rest with any part of it under the surface.
- **Bed.** `UOpenGolfTerrainBuilder::SyncWaterBeds` copies each body's outline, level, `BedDepthCm` and `BankWidthCm`
  into the terrain definition's `WaterBeds`, and `HeightAt` carves them.
  - The bank falls away from the edge and levels out onto the bed.
  - Everything built from the definition follows: Training's boundary surfaces, a course's squares, and where
    vegetation keeps off.
  - In the editor, editing a body regenerates Training's turf, as a boundary edit does.
- **Rules.** `OpenGolfPlay::PenaltyAt` puts out of bounds first, then water. Only a ball in the water (`bInWater`)
  takes the water penalty. A ball at rest dry inside the penalty line is played as it lies.
  - Hole play adds a stroke and replays from the last spot.
  - Training only names the hazard ("Water Hazard") and tees up as usual. A ball in the water never scores in a
    target.
- **Splash.** `UOpenGolfWaterEffects`, a world subsystem in game and play worlds, answers each entry faster than
  1.5 m/s with `FXS_WaterSplash` at the surface under the ball. It sets the shape from the entry's speed and angle
  (`OpenGolfSplash::ShapeFor`, from measured sphere-impact splashes) and the course wind:
  - for a plunge, a crown of lit, glassy mesh drops (`M_WaterDroplet`) and many fine spray streaks (`M_WaterSpray`),
    leaning the way the ball travels, further for a flatter ball. Then the Worthington jet rises as a column from the
    middle. Together the spray reads pale and white from the shot camera, as real spray does;
  - for a fast plunge, a few faint mist puffs that drift with the wind;
  - the froth (`M_WaterFoam`) left where the ball went in: films between bubbles that thin in patches and pop over a
    few seconds, drifting at 3% of the wind, as the surface does;
  - for a skip, a forward spray;
  - every drop vanishes where it falls back through the surface.
  - The shot camera holds above the water, on the entry point, and the trace ends there.
- **Rings.** The rings are the water's own, so they reflect and refract as the pond does and ride on its waves. When
  play begins in a level with water bodies, `UOpenGolfWaterEffects` places the Water plugin's ripple simulation
  (`BP_FluidSim_01`), which hands its surface to every water body's material. It is set up as `OpenGolfRippleSim`
  has it:
  - still, not following the player;
  - a 16 m square at 1.6 cm a cell;
  - stepped 45 times a second on a fixed step. The waves move a fixed share of a cell each step, so the step rate
    sets their speed: about 0.36 m/s, as a ball-sized disturbance's do. They stay real time down to 22 fps;
  - damped to fade over about five seconds, and idle six seconds after the last push (`IdleAfterS`), once they have.
    The plugin counts that in rendered frames, so it is set again at each entry from the frame rate play runs at.

  Each entry, even a ball rolling gently in, moves the square to itself if it is more than 3 m off. A move of more
  than 6 m clears the old rings rather than wrapping them in. The entry then pushes the simulation through its
  `Apply Fluid Force Impulse` function (`OpenGolfSplash::RippleFor`):
  - the hole the ball opens, a few ball radii across;
  - a weaker push downrange where an oblique or skipping ball carries the hole;
  - the plugin's timed drop splashes, landing when and where `FXS_WaterSplash`'s crown and jet drops do
    (`FlightS`, `RangeCm`). Their small rings break up the main ones.

  The plugin allows three pushes at once (`r.Water.ShallowWaterMaxImpulseForces`). A plunge uses up to three: the hole
  and its drops, and the trail when the ball comes in obliquely. A skip's two are gone before the plunge that follows it. The rings are not carried downwind with the surface drift, about 3%
  of the wind: the ripple solver has no current (the froth and mist drift). The plugin's Shallow Water solver could
  carry them, with creeks' currents.

  The plugin's Blueprint is driven by reflection: its fields are named with spaces in the editor and without them in a
  packaged game. `OpenGolfRippleSim::Bind` looks up the function and every field it sets once, when the simulation is
  placed, and `UOpenGolf.Course.Water.Splash` runs the same lookup. If the class is missing or a field has changed, the
  game logs it once (`LogOpenGolfWater`) and splashes without rings. An entry never places the simulation: placed then,
  it would miss the hand-off to the water bodies, so a level whose water appears after play begins has no rings. The
  packaged game's start check (`Assets/Scripts/check_package_start.py`) fails a build that logs either warning, or a
  missing `FXS_WaterSplash`. `Config/DefaultGame.ini` cooks the simulation's Blueprints folder, because nothing
  references it but this C++ path.
- **Building the look.** `course_water.build()` (OpenGolfCourse Scripts) makes `MI_GolfPond`, `M_WaterDroplet`,
  `M_WaterSpray`, `M_WaterFoam` and `FXS_WaterSplash`; `course_water.retire()` deletes the old `M_WaterRipple` once
  nothing uses it. Python cannot set Niagara module inputs, so the splash is assembled through
  `UOpenGolfNiagaraAuthoring` (OpenGolfCourseEditor), a thin wrapper over the engine's Niagara external-edit utilities.
  - The splash is rebuilt in place: deleting a Niagara system and making it again under the same name in one editor
    session saves graph links that break when it next loads.
  - Niagara spawns nothing where nothing can render, so headless tests check the splash's shape and a rendered run
    (`ue.ps1 Test -Rendered`) checks the effect itself. `UOpenGolf.Visual.WaterPond` captures the pond still, a chip's
    splash close up from 0.03 to 5 s, the same from about the shot camera's distance and on the waves of a 9 m/s
    wind, then the pond from above, from under and at the waterline.
- **Authoring.** Place an `OpenGolfWaterBody`, draw its outline and press **Fit Level To Banks**. Label it
  `Water_<Descriptor>`, in the Outliner folder `Water` ([Turf boundaries](TurfBoundaries.md#water-bodies)).
  - An imported course gets one per surveyed lake, `Water_Lake01` and on (`course_water.lake_body`).
  - `MigrateCourseWater.py` converts a course built before water bodies.

### Downloadable courses

A course pack is a content-only plugin (`Plugins/HunterRanch`, `Plugins/CampestreSanJose`; category **Golf courses**) cooked separately
from the base game into `Course.pak`/`.utoc`/`.ucas` by `Assets/Scripts/package_course.py`, which also writes a static
`catalog.json` (course revision, game version, course compatibility, files, sizes and SHA-256) and publishes the course's derived layout data beside
each pack. `UCourseDownloads` reads the catalog from `[CourseDownloads] BaseUrl`, stages each file under
`Saved/InstalledCourses/<id>`, checks its hash, then mounts the pack; `UGolfCourseSubsystem::AddCourse` lists it at
once. A mounted pack stays open for the session. `installed.json` names the version that last opened: it mounted and
its course definition loaded. A download is recorded in `pending.json`. A new course opens at once. An update of a
mounted course opens at the next start, before the installed version. Only once it opens does `pending.json` replace
`installed.json` and the other versions get deleted. An update that does not open is unmounted and deleted, its
version is written to `rejected` (no longer offered), and the installed version is mounted and keeps playing.
Uninstall removes the files at the next start. Reinstall during the same session cancels removal and restores the
course from its local files.
The library folder can move (`FCourseLibraryStorage`, `Saved/CourseLibrary.json`, locked per profile). A move queued
in Settings runs at the next start on a worker thread (`CourseLibrary::RunStartupWork`), and the installed courses open
when it finishes. Each copied file is verified by SHA-256 and committed without replacing anything. A manifest in the
destination (`.uopengolf-manifest-<key>.json`) records what the move wrote. Retries, **Cancel move** and the old
folder's cleanup touch only those files, so a change to the library between starts never strands a move. Any other
folder carries a `.uopengolf-library` marker. When it is missing, **Browse** to a folder with the same marker
reconnects it, and **Default** starts again in the standard folder, which the record stores as `<default>` so it
follows a moved game folder.

Installed courses play offline. In the editor, course plugins are scanned directly, so a course plays without
packaging, and the catalog does not offer it for download (`UCourseDownloads::IsBuiltIn`).
`Assets/Scripts/check_course_install.py` exercises the catalog, install, offline play, two updates that pass their
checksums but do not open, and removal on a packaged build.

Imported courses are built by the Course Designer (**Tools → Golf → Course Designer**) from a site recipe under
`Assets/Data/CourseDesign`; see [Course Designer](CourseDesign/course_designer.md). Their ground is built in 64 m
squares (`OpenGolfTerrainTiles`): each square is triangulated with every surface outline as a constrained edge, so
surface borders follow the outlines exactly and greens keep a finer spacing, and neighbouring squares share identical
edge vertices.

**Lie rules.** A definition's `LieRules` points at a `UOpenGolfLieRules` asset from the OpenGolfCourse plugin
([Lie rules](../Plugins/OpenGolfCourse/Docs/Reference.md#lie-rules)); when it is empty, the round plays the class
default, which is the standard. Courses can share one tuned asset.

- `AUOpenGolfGameMode::GetLieCut` is the one source for the penalty, used by the hole-map header and by the shot.
  - It returns nothing on the tee box (`OpenGolfPlay::TeeBoxRadiusM`) or in the cup. Training, with no course, reads
    the standard rules (`GetLieRules`).
  - Otherwise it reads the ball's surface, its distance to the cup, and the selected club's group
    (`CourseClubs::Group`).
- `HandleShot` passes the measured launch through `OpenGolfPlay::ApplyLieCut` just before `Launch`. The recorders keep
  the raw `FLaunchMonitorShot`.
- `SelectClubForLie` runs when Auto club is on, in two places: on the tee, and in `AddressNextShot`, the timer that
  turns the ball to the cup. It never runs as a shot arrives, so a shot keeps the club in hand.
  - It sets the club picked by `CourseClubs::Recommend`, which works from tour-average carries less the lie's
    ball-speed cut.

### Hole map

The HUD's hole map (`SHoleMapPanel`, bottom left) shows a top-down picture of the hole that the range captures
itself. `AUOpenGolfRange` frames the tee and cup in an `FHoleMapFrame`, with map up from tee to cup. It renders an
orthographic `USceneCaptureComponent2D` once into a 1280×2048 render target, which leaves room to zoom.

The capture is set up as a map, not the game view: no fog, clouds or cloud shadows, and no motion blur, depth of
field, bloom, lens flares, vignette or grain. It adds a slight saturation and contrast lift. Exposure still comes from
the range's post-process volume.

`UOpenGolfRangeHoleMap.cpp` finishes the picture on the CPU, once per capture, without holding up the game thread. A
hole change builds a new map while the camera moves to the next tee, so no step of the build may stall a frame:

1. On the game thread, the range frames the hole, samples its heights (about 1 ms), copies the play regions near the
   frame into an `FOpenGolfPlayDistance`, renders the capture and queues a GPU copy of it (`FHoleMapReadback`).
2. A frame or two later the copy has landed. A worker task (`UE::Tasks`) then samples the distance from play and
   finishes the picture. It works only on copies, so the range can drop it at any time.
3. The range creates the texture and publishes the picture, frame and heights together. Until then the minimap keeps
   the previous map, so it never mixes two holes. A map that `InvalidateHoleMap` made stale while it was being built
   is dropped.

The log line `Hole map published …` gives each step's time and the longest game-thread step
(`GetHoleMapGameThreadMs`). The finishing uses two `FHoleMapField` grids sampled every 3 m over the frame:

- **Ground height:** read from the terrain definition's `HeightAt`, the analytic ground that the Landscape and
  detail mesh are built from. It is sampled in parallel. A course without a definition falls back to
  `AOpenGolfTerrainArea::GroundAt` traces on the ball's contact channel, on the game thread. The field drives the
  hillshade (lit from the map's top left), the contour lines (1 m apart, wider on steep ground, every fifth darker)
  and the elevation labels.
- **Distance from play:** from the terrain definition's regions that are not rough, also in parallel. Ground farther
  than about 25 m from play is desaturated and darkened, fully from 60 m, so the hole stands out.
  `FOpenGolfPlayDistance` skips regions by their bounds and stops at 66 m (`HoleMapLook::PlayDistanceCapCm`): beyond
  that every pixel is fully dimmed anyway, so the picture does not change. On Hunter Ranch's 228 regions the uncapped
  scan of every region took 0.6–1.3 s per hole.

`HoleMapCompositor` builds a mip chain averaged in linear light and uploads it as a transient trilinear `UTexture2D`,
so zoomed-out views do not alias. The ground is sampled again only when the frame changes. Look constants are in
`HoleMap/HoleMapLook.h`.

The range captures again only when the grass switch, the layout or the environment settings change, so the capture
costs nothing per frame. Each capture waits until the scene is ready: nothing still loading and, in editor builds (the
editor and `-game` runs of it), no textures, meshes or shaders still compiling. After level travel, those assets are
reloaded and rebuilt; until then the renderer draws checkerboard placeholders, which a one-off picture would keep.

The panel stays hidden while the range waits. It uses `Hidden`, not `Collapsed`, because `SScaleBox` stops updating a
collapsed child, so it would never reappear. After `AUOpenGolfRange::HoleMapReadyTimeoutS` (10 s) the range captures
anyway, then again once the scene is ready. The ball, its tracer and the gimmie ring set `bHiddenInSceneCapture`, so
only the course shows.

The map (`SHoleMinimap`) shows part of the picture through the brush's UV region:

- **View:** `FHoleMapFrame::Fit` frames the ball and the cup with a 25 m margin, at least
  `MapMinimumViewLength` long. The view eases to a new framing in about 0.4 s and holds still during flight. Reduced
  motion snaps it instead.
- **Overlays**, drawn over the picture with `FHudPen` and `HoleMapOverlay`:
  - the tee;
  - the pin, with a chip showing its distance;
  - the ball;
  - at address, the aim line to a target ring with its own chip, and a thin line on to the pin.
- **Clicks:** the same view converts a click back to the world. There, `AimToward` turns the aim and puts the target
  at the clicked distance. The target keeps that distance while the ball stays on the same lie, re-tees included.
  Otherwise it sits at the cup's distance.

The panel's header names the lie. It also shows `GetLieCut`:
- the speed cut beside the lie (`HoleMapLieCut`);
- the spin cut on the right (`HoleMapSpinCut`).

The hole and par are only in the course heading. The header never names the ball's motion: in the air it keeps the lie
and cuts the shot was hit with, and from the first bounce it names the surface under the ball. Its footer shows the pin's elevation above or below the ball in feet
and inches (`▲ 3"`, `▼ 5' 1"`, or Level). Elevations are measured on the height field at both ends, so a level target
reads level (`AUOpenGolfRange::GetHeightChangeM`). The marker over the flag (`SPinMarker`) takes its elevation from the
same call and shows it rounded to one unit. Framing is set on the range actor (**UOpenGolf › Minimap**: end margin,
minimum width, side offset, minimum view length).

**Map tools.** Small toggles sit in a column on the map's left edge, top first (`SHoleMapPanel::MakeMapTool`). Each is
a 24 px button with an `SHudStatusGlyph` icon, faint (`HudStyle::MapToolColor`) until hovered, and in the accent colour
while on. Clicks between and below the tools reach the map. The tools are the green grid, then the green heat map.

**Green grid.** `AGreenGrid` (`Private/GreenGrid/`) lays a 1 m grid over the current hole's green. Its lines are a
height map of the green: red on its lowest ground, yellow halfway up, blue on its highest, and white where it is flat.
A short white glow runs down every sloping edge.
- **Layout.** `GreenGrid::Build` is pure. It takes the cup, a direction and two callbacks: whether a point is on the
  green, and the ground's height there.
  - It fills the grid outwards from the cup's node across points on the green, within 40 m and 4,000 points, so
    neighbouring greens stay bare. Lines stop at the green's edge.
  - Each line point takes its colour from its height within the green's range, from the lowest to the highest point
    the lines cross (`GreenGrid::HeightColor`). The colour blends in sRGB from red through orange and yellow to blue.
    Where the ground is flatter than 0.75 % it pales towards white, and it is all white below 0.3 %. The colours belong
    to the green, so they are the same from any view and for any putt.
  - The line mesh carries them as vertex colours, linear and computed once per layout on the worker. On the lines they
    are paled 40 % toward white (in sRGB) and drawn half opaque, so the grid sits softly on the turf; the hole map's
    heat map keeps the full colours. `M_TargetRingLine` multiplies its `Color` by the vertex colour; the grid sets
    `Color` to white.
  - Every 1 m edge that falls at least 0.3 % gets one glow, a 10 cm stretch of line. The glow slides in at the edge's
    high end, runs to its low end, slides out and starts again (`GreenGrid::GlowSpan`). Its speed rises with the edge's
    grade along a quadratic curve (`GreenGrid::GlowSpeed`): from still at 0.3 % to full speed at 4 %.
  - The look constants are in `GreenGrid/GreenGridLook.h`.
- **Where.** The game mode updates the grid ten times a second with the hole's own cup (`GetOriginalCup`), so a
  Training drill's target out on the range leaves it on the green. One line passes through the cup. While the ball
  waits at address, the lines run along and across the putt. They turn again only when that line turns more than 3°,
  so a ball that crosses to the other side of the cup keeps the lines as they are.
- **Sampling.** A new green or line starts a layout:
  - The game thread cuts the terrain definition down to the cup's surroundings (`MakeWindow`).
  - A `UE::Tasks` worker samples `SurfaceAt` and `HeightAt` in that window, as the hole map does, and builds the meshes.
  - The log line `Green grid published …` gives the worker's time and each game-thread step.
  - A terrain without a definition gets no grid.
- **Drawing.** Lines and glows are two procedural meshes with `M_TargetRingLine`, which keeps thin lines at least two
  pixels wide. The glows use the same material, so they draw in the same pass and sort above the lines.
  - The grid is drawn at full strength while the camera or the ball waiting at address is within 100 ft (30.5 m) of
    the cup, and fades out over the next 10 ft. The ball counts because the camera stands back from it. The layout
    still builds farther out, so it is ready on arrival.
  - A glow is a ribbon along its edge, as wide as a line (2 cm, at least 2 px on screen), so it stays inside it. It
    fades into the line all round, so it has no hard edge. Along its length, its vertex alpha is a sin² bell, nothing
    at both ends and full only in the middle, and the material multiplies that into its opacity. Across it, the glows'
    `Softness` of 1 fades it from its middle. Each tick moves only its vertices.
  - A glow on a line running away from the camera would be foreshortened to a dot. Each tick lengthens it by 1 / sin
    of the angle between its edge and the view, up to 5× (`GreenGrid::GlowStretch`). It then looks about as long as
    one on a line across the view. It keeps its pass's time, so a stretched glow runs a little faster.
  - Glows move on real time, so fast-forward does not hurry them.
  - Neither mesh is in the hole map's scene capture.
- **Switch.** The map tool calls `AUOpenGolfGameMode::SetGreenGridShown`. The grid is on in every new world and the
  choice is not saved.
- **Ground.** `GreenGrid::FTerrainGround` (`GreenGrid/GreenGround.h`) reads whether a point is on the green and its
  height from a terrain definition window. The grid and the heat map both sample through it.

**Green heat map.** The minimap fills the hole's green with the grid's height colours. It is HUD only: nothing is drawn
on the course.
- **Picture.** `GreenHeatMap::Build` (`GreenGrid/GreenHeatMap.h`) is pure, like `GreenGrid::Build`.
  - It fills 25 cm cells outwards from the cup's cell across cells whose centres are on the green, within 40 m, so a
    neighbouring green stays out.
  - The cells line up with the hole map's up, so the picture draws as a plain box. Each takes
    `GreenGrid::HeightColor` at full colour for its height within the green's range, with no white for flat ground.
  - Cells off the green are clear but carry their nearest green cell's colour, so filtering and mips fade the edge
    to clear rather than to black.
- **Owner.** `FHoleMapHeatMap` (`UI/Hud/HoleMapHeatMap.h`) belongs to `SHoleMinimap`, which updates it every tick
  while the heat map is shown.
  - A new green, terrain or map direction cuts a terrain window and starts a `UE::Tasks` worker, which builds the
    picture and its mips (`HoleMapCompositor::BuildMips`).
  - The game thread then makes the texture (`HoleMapCompositor::MakeTexture`), and the log line `Green heat map: …`
    gives the worker's time. A cup off the green, or a terrain without a definition, gets no picture.
- **Drawing.** The minimap draws the picture at 70 % over the aerial picture, under the tee, pin, aim and ball marks.
- **Switch.** `GreenHeatMap::FAutoSwitch` turns it on when the ball comes to rest within 150 yd of the hole's own cup
  and off when it comes to rest beyond.
  - A new cup starts from the ball's distance.
  - In between, the map tool (`SHoleMinimap::SetHeatMapShown`) decides. The choice is not saved.

**Placing from the map.** While placing the ball, a left click on the minimap calls
`UBallPlacementComponent::PlaceOnMap` with the clicked world point.
- It traces for the ground from the hole map's sampled height there. The same test as a world click applies: through
  trees, at most about 45°, and `CanPlaceBallAt`.
- It then places the ball with `PlaceBallAt` and ends placement. A spot the ball cannot take leaves placement on.
- The minimap registers with the placement component (`SetHoleMap`). While the pointer is over it, `GetPreview` and
  `PlaceAtPointer` use the map's point instead of the world behind the panel. So the
  faint ball under the crosshair, the flag's marker and the gamepad's **A** all match the map.
- The map and its panel also take double-clicks. Slate sends a double-click's second click as its own event, and the
  game viewport would read it as a press in the world.

A shot result includes `TerminationReason` (`None`, `Rest`, or `SafetyStop`). A safety stop
still ends motion and schedules a re-tee, but the HUD labels it interrupted and does not show
completed total/roll or invent a carry without landing. Recordings add the reason and use null
for unavailable completed distances; existing fields and normal shot behavior are retained.

Shot recording is a game-owned service, independent of Slate and the world. It tracks
measured shot IDs separately from simulation IDs, accepts club data after ball rest,
and closes the club-data window three seconds after receipt. Completed records use
same-directory temporary writes followed by a rename. Failed saves retain their
session and file index in memory and retry during Play, even after recording is
switched off; shutdown makes a final attempt. This queue does not recover across
Play sessions or application restarts. The HUD exposes its saved count and failures.

The range builds from the `OpenGolfCourse` plugin, the course/surface layer. A surface is
declared by the physical material on the terrain's surface meshes (`PM_Fairway`, `PM_Green`,
`PM_Sand`, `PM_Rough` and the other `UOpenFairwayPhysicalMaterial` assets), and the ball reads
the contact's physical material. Component or actor `OpenFairway.Surface.*` tags remain an
explicit override. No replay-specific surface override is used.

The course kit owns the CC0 grass textures, golf ball, waving flagstick and turf
materials, with editable Blender sources (see the
[OpenGolfCourse README](../Plugins/OpenGolfCourse/README.md)). The game keeps the tracer
material in `Content/UOpenGolf/Effects/`. The ball subclass
normalizes the visual mesh's actual bounds to a 42.67 mm diameter and owns a
collision-free procedural ribbon with a translucent material. It samples the
simulated path on the physics steps (`OnSimulationStep`, at least 25 cm apart) and ends at
the ball as shown. Contacts turn the samples sharply, so the ribbon is drawn along a rounded
copy (`ShotTrailPath`): neighbour-averaging passes, then any corner still sharper than
10 degrees is split until it isn't. Only the changed end of the path is recomputed each frame. The
ribbon's lower edge is kept no lower than the ball's, so it never sinks into the turf at a
contact. The ribbon fades during rollout; launch/reset clears it. In Training the finished
shot stays as a history tracer; a course round keeps none. Vertex buffers
are reused, topology is recreated only when the drawn point count changes, and camera-facing
vertices update an existing section otherwise. Unchanged geometry, opacity and
visibility updates are skipped. The inherited debug tracer is disabled on the game ball. Ground collision comes from the terrain's
generated surface meshes and outer landscapes, which reach beyond the ball's 1,000 m safety envelope.
The game ball sweeps and probes on its own trace channel, `GolfBall` (`AUOpenGolfBall::ContactChannel`,
set in `Config/DefaultEngine.ini`), rather than Visibility: every collision profile answers it as it
answers Visibility, except 3D UI widgets, which the ball ignores. The range's ground queries use the
same channel; the physics plugin's own default stays Visibility.
The terrain's 3D grass and ground cover are collision-free instances; `uopengolf.Grass3D` hides or
shows them at runtime. The physics plugin has no
dependency on these assets or on the game module; the course kit depends on the physics
plugin for the surface type, and the game depends on both.

The saved range exposes `WindSpeedMph`, `WindFromDeg` and `bPreviewWindInEditor` under
UOpenGolf → Wind in Details. Before Play, the range's wind drives the flag preview when
Realtime is enabled; it uses the default air density. During Play, authored settings
initialize the ball, and the range sends the ball's wind at flag height and air density to the cloth.
Changed `uopengolf.WindMph` and `uopengolf.WindFromDeg` commands update the Play-world
range controls. Console values left from a previous Play session do not replace the
map's settings on startup. A moving shot retains its launch environment, so the flag
keeps showing that wind until the shot ends. Default wind is zero.
`WindDirectionalSource` is not connected. See the
[wind validation steps](RangeAssets.md#validate-wind-and-flag-movement).

Wind has one owner per world:
- **Ball.** The range's controls set the ball's wind, and the ball is authoritative because its
  physics uses that wind. Its speed is the 10 m reading, which the log profile slows near the
  ground.
- **Scenery.** Every frame the range copies the ball's wind, air density and height profile to the
  world's `UOpenGolfWindSubsystem` (course kit). Before there is a ball, it copies the saved
  controls.
- **Vegetation.** The subsystem writes `MPC_Wind`. Vegetation materials read it through
  `MF_VegetationWind`, so trees and tall grass need no actor of their own. In the editor they see
  wind only while **Preview Wind in Editor** is on.
- **Flag.** The range gives the cloth the same wind, slowed to the flag's centre height.

A moving shot keeps its launch environment, so the ball, flag and vegetation all keep that wind
until the shot ends. `uopengolf.WindDebug 1` shows the wind at each height against the Beaufort
scale.

Green speed is the ball's `GreenStimpFeet` (8–15, default 10); during Play,
`uopengolf.GreenStimp` changes it from the next shot. OpenFairway solves the green's rolling
friction from the stimp together with the green's grass drag, so the range supplies only the
setting and no green formula. See
[Surfaces](../Plugins/OpenFairwayPhysics/Docs/Reference.md#surfaces).

The `OpenLaunchMonitor` runtime plugin is the launch-monitor adapter:

| Layer | Location (`Plugins/OpenLaunchMonitor/Source/OpenLaunchMonitor/`) | Notes |
| --- | --- | --- |
| Game boundary | `Public/OpenLaunchMonitorSubsystem.h`, `Public/LaunchMonitorTypes.h` | Game-instance subsystem; Blueprint and C++ events for state, ball ready, battery, shots, club data and errors; replay input |
| Square session | `Private/Square/SquareSession.*` | Game-thread state machine: scan, handshake, heartbeat, arming, duplicate filtering, late club data, link loss |
| Square protocol | `Private/Square/SquareProtocol.*` | Frame decoding and commands; depends only on Core (and Json for firmware text) |
| Transport | `Private/Bluetooth/GattTransport.h`, `Private/Windows/`, `Private/Linux/` | Bluetooth LE GATT interface; C++/WinRT on Windows, BlueZ over runtime-loaded sd-bus on Linux (`Private/Bluetooth/BlueZModel.*` holds its platform-neutral mapping logic) |
| Open Connect | `Private/OpenConnect/OpenConnectServer.*`, `Private/OpenConnect/OpenConnectProtocol.*` | The second provider: a TCP listener (default port 4921, this computer only unless LAN is allowed) for connector apps that send Open Connect v1 JSON; one connector at a time, rate and size limited. See the plugin's [Open Connect](../Plugins/OpenLaunchMonitor/Docs/Reference.md#open-connect) |

The provider is chosen in **Settings › Launch Monitor**. **C** connects to a Square Home or, with Open Connect, starts
listening; **T** disconnects or stops listening.

Both transports run every Bluetooth call on one worker thread and bound waits to ten
seconds per operation and thirty seconds for device opening/service discovery, checking
cancellation at most every 25 ms while waiting. Disconnect invalidates queued work and
old callbacks, and doesn't wait for the device to answer; shutdown cooperatively stops
the worker. Synchronous OS/driver cleanup is outside those wait limits. See the [launch-monitor reference](../Plugins/OpenLaunchMonitor/Docs/Reference.md) for contracts
and remaining hardware verification.

The `OpenFairwayPhysics` runtime plugin is the physics core and its Unreal wrapper:

| Layer | Location (`Plugins/OpenFairwayPhysics/Source/OpenFairwayPhysics/`) | Notes |
| --- | --- | --- |
| OpenFairway core | `Public/OpenFairway/`, `Private/OpenFairway/` | Air, the fitted flight table and RK4 flight, impact, ground roll and rest, the surface catalog and green speed, the ball profile and landing buckets, cup capture, obstacles and canopy, the steps shared by the simulator and the actor (`ShotStep`), and the headless `ShotSimulator`; depends only on Core, SI units in its own right-handed frame |
| Unreal wrapper | `Public/OpenFairwayBall.h`, `Public/OpenFairwayTypes.h`, `Public/OpenFairwayPhysicalMaterial.h` | Ball actor stepping the core at 120 Hz (`Private/OpenFairwayBall*.cpp`, split into lifecycle, motion, surfaces, cups and presentation); Chaos sphere sweeps and line traces for contacts; surfaces from physical materials or tags; presentation-only visual roll; Blueprint launch, results and events |

Chaos only answers contact queries; the ball never simulates as a Chaos rigid body, so
OpenFairway owns the motion. See the [plugin README](../Plugins/OpenFairwayPhysics/README.md).
The launch-monitor and physics plugins do not depend on each other; the game module converts
shots to launches. Of the project's plugins, `OpenGolfCourse` (the course kit)
depends only on the physics plugin; it also enables the engine's Water, Niagara, PCG and Procedural Mesh Component plugins.
The ball actor retains a 120 Hz fixed step and a twelve-step frame cap. Long stalls
discard excess catch-up time, so sustained frame rates below about 10 FPS slow
simulation relative to wall time. The game tests cover frame-rate/hitch equivalence;
rendered CPU timing instructions and their limits are in
[Range assets](RangeAssets.md).

The game's Slate UI lives in feature folders under `Source/UOpenGolf/Private/UI/`, included
by path from `Private` (`#include "UI/Club/ClubPicker.h"`):

| Folder | Contents |
| --- | --- |
| `Common/` | Styles and shared widgets: `HudStyle`, `MenuStyle`, `HudScale`, `HudLayers`, `FHudPen` (outlined lines for self-drawn widgets), `DistanceMarker` (the callout with a distance, a line and an elevation), `HudProjection` (world points to widget units), icon button, slider, switch, choice chips (`SChoiceChips`), status glyph, HUD tooltip, page header, and `FolderPicker` (the system's folder chooser: the shell dialog on Windows, SDL's portal or zenity chooser on Linux) |
| `Hud/` | The play HUD: `SRangeHud` (shot tiles and course header), club and play toolbar, recording, and hole tiles, the hole map (`SHoleMapPanel`, `SHoleMinimap`, `HoleMapOverlay`), shot formatting, ball-ready glow, flag marker (`SPinMarker`), test-shot list, keyboard/gamepad navigation (`FHudNavigation`) |
| `Club/` | Club picker and club-face glyph |
| `Wind/` | Wind indicator, its controls and readout, the `uopengolf.WindDebug` overlay, and the UMG wrapper `UOpenGolfWindIndicator` (its UCLASS header stays in `Public/`) |
| `Menu/` | `SMainMenu` (home with its launch buttons, pause, Settings, Shot history, dialogs, the final scorecard; each Settings page has its builder, such as `MainMenuGame.cpp` for Settings › Game), the Courses browser (`SCourseBrowser`), the Club House (`SRoundSetup`) and display-mode options |

A widget used by more than one area goes in `Common/`; a new screen or HUD feature gets its
own folder. Raw-pointer Slate arguments always get a `nullptr` default, which
`UOpenGolf.UI.ArgumentDefaults` checks.

Settings has no Apply: every row's setter changes `SMainMenu::Prefs` or its video values and calls `SaveNow`, which
saves through `GolfSettings::Commit`. Only a new window mode or screen size waits, for Keep or Revert, and goes back
by itself after 15 s. Folders are picked with `FolderPicker`, never typed, and the display name saves when its field
commits.

Game and editor targets use UnrealBuildTool's standard C# configuration files.
Gameplay remains native C++. Python is used only by developer utilities.

## Responsibilities

| Component | Owns | Must remain separate from |
| --- | --- | --- |
| Game/session layer | Shot orchestration, measured shot records, sessions, UI and Blueprint events | Device protocol details and numerical integration |
| Launch-monitor adapter | `open-lm-connector` integration, connection state, device configuration, measured ball and optional club data | Course rules and physics tuning |
| OpenFairway C++ core | Flight, spin, impact, roll and rest calculations | Unreal worlds, rendering, device transports and UI |
| Unreal physics wrapper | Scheduling, collision/contact queries, native core adaptation, Blueprint controls/events | Monitor-specific packets |
| Course/surface layer | Geometry, collision, lies, contact surface resolution and green configuration | Duplicate impact/rollout formulas |
| Presentation/content | Ball visuals, HUD, camera and optional content packs | Authoritative simulation calculations |
| Game updates | The OpenGameUpdate plugin: release check, verified installer download and start | Menus and screens, which the game draws from its state |
| File hashes | The OpenHash plugin: SHA-256 of a file or bytes, for course downloads and game updates | Either feature's rules |

These are architectural responsibilities, not frozen APIs. The launch-monitor
adapter, OpenFairway core and Unreal physics wrapper now exist as the two plugins
above; the game/session layer is the range mode in `UOpenGolf`. The course/surface
layer is the OpenGolfCourse plugin (surface materials, flagstick, ball, turf), the shared art
in OpenGolfSavanna, and the saved Training and course maps.

```mermaid
flowchart LR
    Square[Square Home] --> Connector[open-lm-connector integration]
    Connector --> Shots[Game shot orchestration]
    Mock[Mock / replay input] --> Shots
    Shots --> Physics[OpenFairway C++ through Unreal wrapper]
    Course[Course geometry and surfaces] --> Physics
    Physics --> View[Ball presentation and UI]
    Shots --> View
```

Every node exists in a first form: replay is built in, physics is the OpenFairway
plugin, course geometry is the saved terrain built from the OpenGolfCourse kit, and presentation
is the ball, tracer, shot camera and Slate HUD (shot tiles, course header, and play controls).

No view goes under the terrain. `AUOpenGolfCameraManager` raises the final view of any camera to at least 10 cm above it,
so a new camera needs no check of its own. The shot camera keeps 60 cm, and is lifted before it aims, so the ball stays in
frame. Both use `AOpenGolfTerrainArea::KeepAbove`, which looks through roofs, bridges and trees. `UOpenGolf.Camera.AboveTerrain`
tests it.

## Reference projects

- `open-lm-connector`: Godot-facing C# entry points wrap Square session/protocol code
  and Bluetooth abstractions. Windows uses WinRT; Linux uses BlueZ. Its protocol,
  session and both transports were ported natively to C++ from pinned revisions;
  no .NET runtime or bridge process is used.
- `ogolf-physics`: the maintained C# golf physics (a successor of `openfairway`'s
  addon). Its impact, ground, rest, surface and cup-capture equations and headless shot
  loop were ported to C++ from revision `e6d793a`; the port no longer tracks it.
- `openfairway`: the earlier C# physics; superseded by `ogolf-physics` and not ported.
- `ogolf`: reference for contour/height data shared by rendering and collision, lie
  mapping, and resolving surfaces at actual contact points. Physics calculations
  belong to OpenFairway.

Since the port, the physics has its own flight (drag and lift fitted against spin ratio, integrated
with RK4), speed-dependent spin decay, contact that reads only the backspin across the ball's travel,
a coupled ground step with air drag on the rolling ball, a turf landing loss read from the impact
itself, a struck-along-the-ground grass drag for topped shots, wind that grows with height, and
humid air. The turf is fitted to launch-monitor roll-out, and the flight to reference flights (tour
averages, a launch-monitor export and a trajectory calculator); the data stays outside the
repository. `UOpenGolf.Physics.GameplayPins` pins the resulting shots. See the
[physics reference](../Plugins/OpenFairwayPhysics/Docs/Reference.md) and
[accuracy](../Plugins/OpenFairwayPhysics/Docs/Accuracy.md).

The sibling repositories are not required, modified, or linked by the build. The
connector port is described in the [launch-monitor reference](../Plugins/OpenLaunchMonitor/Docs/Reference.md);
the physics in the [OpenFairway Physics README](../Plugins/OpenFairwayPhysics/README.md).

## Data and simulation contracts

[The launch-monitor reference](../Plugins/OpenLaunchMonitor/Docs/Reference.md#shot-and-club-data) defines device units, optional
measurements, signs, threading and shot association. The [physics reference](../Plugins/OpenFairwayPhysics/Docs/Reference.md#units-and-frames)
defines coordinate conversion and fixed-step ownership. Preserve measured input separately
from game-side lie adjustments: a course lie's penalty is applied to the launch given to physics, never to the
`FLaunchMonitorShot` that recorders and the shot tiles' raw values read. The physics pins and parity tests check that the physics is
unchanged and consistent; accuracy is measured against reference shots
([Accuracy](../Plugins/OpenFairwayPhysics/Docs/Accuracy.md)).

## Windows and Linux

Both are supported targets. Shared game and physics code must stay portable;
Bluetooth/platform dependencies belong behind the connector boundary. Case-correct
paths, explicit engine locations, and equivalent Bash/PowerShell workflows are required.
Replay input supports development without hardware.

Track actual validation independently for each OS in [phase status](PhasesStatus.md).
A build or test run on one OS does not establish compiler, rendering, Bluetooth or
packaged-game behavior on the other. `ue.sh package` / `ue.ps1 Package` give both a
package and start check from one command.

## Content boundary

Maps, code and defaults reference only distributable project content or engine resources.
Restricted packs are never committed.

The game mode's editable `RangeClass` defaults to the native range; a map's game-mode subclass can
choose a range subclass.

### Before publishing

The repository is public, so machine and account details stay out of it:

- The editor's per-user folders (`Content/Developers/<account>/`) are ignored.
- Machine-specific settings, such as paths in editor terminal startup commands, go in the
  ignored per-user layer (`Saved/Config/<Platform>Editor/`) or `Config/User*.ini`, never in
  `Config/Default*.ini`.
- An imported asset records the path of its source file, which includes the importing
  account's home folder. Existing assets carry such paths; they grant no access.
- No credential belongs in the tree. The Auth0 client ID in `Config/DefaultGame.ini` is a
  public native-application identifier, and there is no client secret.

### Course atmosphere

`OpenGolfEnvironment` owns the sun, sky atmosphere, skylight, clouds and morning height fog. It depends only on Unreal Engine. A map places one `AOpenGolfEnvironment` and references a reusable `UOpenGolfEnvironmentProfile`; per-map starting settings can override the profile. The range retains its view settings, wind and gameplay responsibilities. New fallback layouts create an environment only when the world has none.

The Environment settings page uses the plugin's shared settings API. Changes affect only the current world and never write back to the profile or map. Automatic daylight stops at sunset; clouds have their own motion speed. The range listens for committed manual changes to refresh the minimap, without recapturing it every animation frame. See the [plugin setup guide](../Plugins/OpenGolfEnvironment/README.md).

### Reusing the course scorecard

The game mode owns one `OpenGolfPlay::FCourseCard` for a course round. Seat indices identify golfers for the lifetime of that round. For each selected hole, call `StartHole` with its course number, par and tee location. Count the stroke with the active seat’s `FOpenGolfHoleRound`, then call `RecordLie` with launch and rest positions in Unreal centimetres. Apply any penalty or gimmie before asking `NextPlayer` for the next seat: after the tee shots it names the farthest ball off the green, and once every unfinished ball is on the green, the farthest putt. An empty next seat (`INDEX_NONE`) ends the group hole. A future format can choose a different turn order and still use `Figures`, `ScoreMark` (a hole's circle or square) and the `SCourseScorecard` widget. Pass the widget a card, the selected hole numbers and pars, the current hole, and the final-round flag.

The group itself is `FOpenGolfRoundSetup::Players`, one `FOpenGolfRoundPlayer` per seat: the name, a QR-joined account's profile id and https picture, and `bAccount` for the seat of the account signed in on this computer. The URL options carry only the round's choices, so the Club House hands the group to `UGolfCourseSubsystem::TravelRoster` before level travel. The card's seats follow the group's, so `FCourseCard::Active` is also an index into `Players`; `AUOpenGolfGameMode::GetActiveGolfer` returns that golfer for the HUD's `SPlayerBadge`. A round started without a group (the Course Designer, the command line, tests) gets one golfer: the signed-in account, or a guest.

If a launch-monitor shot arrives while the ball is moving, a single golfer's swing counts the interrupted stroke and launches again from the interruption point. In a group, `HandleShot` rejects it ("Wait for the ball to stop"): the moving shot belongs to the golfer who hit it, and the turn passes only after it stops.
After an ordinary stop or penalty, a group has a two-second `AddressDelayS` before the next turn. A shot during that wait calls `HandOff(false)` first so the next golfer plays from their own lie with the selected club.
Holing out or conceding a putt starts the five-second `HoleOutDelayS` banner. `HandleShot` rejects swings during this wait. When the timer expires, `FinishRound` hands off to an unfinished golfer or completes the hole.

A QR join (`UOpenGolfOnlineSubsystem::BeginSeatJoin`) reads the golfer's `/userinfo` with their own token, as the host's sign-in does, then calls `/sync` with that name as `display_name_hint`. The seat uses the profile’s saved display name and the sign-in’s HTTPS picture. The online subsystem keeps QR guests and their credentials in memory across courses. A name change uses the guest’s own token to update their profile. Removing the guest or closing the game clears their local session.
