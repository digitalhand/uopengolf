# Range assets

## Playing and performance

The public range is the savanna course: cut turf on the fairway, green and the fringe around it,
taller, varied rough that tapers at the fairway, jacaranda trees and understory, a dimpled and marked golf ball, and a red target
flagstick on the green whose cloth flag flies in the wind. Open the project, press Play, and press
**H** for a replay shot. The imported `.uasset` files are included; players need
neither a network connection nor Blender to use them.

Use the Unreal console (**~**) during play:

| Command | Effect |
| --- | --- |
| `uopengolf.Grass3D 0` | Clears all decorative grass instances |
| `uopengolf.Grass3D 1` | Recreates the same deterministic grass population (default) |
| `uopengolf.WindMph 10` | Sets 10 mph wind (at 10 m) for the ball, flag, trees and tall grass; default is 0 (calm) |
| `uopengolf.WindFromDeg 90` | Wind from the right; 0 is headwind, 180 tailwind, 270 from the left |
| `uopengolf.WindDebug 1` | Shows the wind against the Beaufort scale and the flag's measured droop and flap rate |
| `uopengolf.GreenStimp 8`–`15` | Green speed as a stimp reading in feet (default 10), from the next shot |

The terrain area holds baked fairway, collar, fringe and rough grass. These meshes have no collision. The fairway
texture, mowing bands and physical ground remain when grass is off. The first-cut and rough materials use a fixed
blade offset to trim the cut edges. The grass under the trees and the jacarandas move in the wind.

The flag is simulated cloth: gravity drops it, and the wind flies and flaps it (see the
[kit README](../Plugins/OpenGolfCourse/Docs/Reference.md#flagstick)). Its pole is 213.36 cm above ground,
1.27 cm in diameter, with a 35.56 by 50.8 cm flag. These are conventional flag dimensions, not ones
prescribed by a tour. The ball is rendered at 42.67 mm diameter, matching the
[USGA minimum](https://www.usga.org/equipment-standards/equipment-rules-2019/equipment-rules/part-4-rule-4.html).
The pole dimensions meet the [flagstick dimensional constraints](https://www.usga.org/content/usga/home-page/equipment-standards/equipment-rules-2019/equipment-rules/part-8-rule-2.html).
The ball carries a dark alignment line and a blue dot; it turns as it rolls along the
ground and re-tees with the line toward the target. It shows no spin in flight.

The ground is the terrain area's generated surfaces and outer landscapes; each surface plays
through its physical material (fairway, fringe, green, sand and rough). The flag stands on the
green 400 yards out (`AUOpenGolfRange::HoleDistanceM`). The green has no mowing stripes; its
mowing contrast is fixed at zero. It plays at stimp 10;
`uopengolf.GreenStimp` changes the speed from the next shot.

Select **RangeSettings** in the Outliner and open **Details → UOpenGolf → Wind** to edit
**Wind Speed (mph)** and **Wind From (degrees)**. These settings save with the map and
drive the ball, flag, trees and tall grass during Play. The speed is the 10 m reading, as in a
weather report: the ball meets the wind at its own height, and the flag, about 2 m up, flies at
about 72% of it. The wind display shows the authored speed. **Preview Wind in Editor** enables
cloth and vegetation animation before Play when the viewport has Realtime enabled. Default wind is 0 mph, so a hanging
flag at rest is expected. See [Validate wind and flag movement](#validate-wind-and-flag-movement).
The pole mesh contains no flag faces, and the cloth material has no vertex deformation.

Open `L_TrainingRange` to see the turf in the level viewport with Play stopped. It shows the
[Training turf sample](TurfWorkflow.md#training-turf-sample--2026-11-30) (2026-11-30):
- **Palette.** Fairway passes use `#4A6330` and `#41572A`, the first cut uses `#334520`, and primary rough uses
  `#344721`. See [the full Training palette](TurfWorkflow.md#current-turf-palette).
- **Fairway.** 3.2 m light and dark mowing passes along the tee-to-pin line.
- **First cut.** A 1.5 m band of 34 mm grass beside the 15 mm fairway. Its 32–36 mm tips and rough-like color
  give the edge a visible height step. The separate fringe around the green uses 20 mm grass.
- **Rough.** The [rough kit](TurfWorkflow.md#rough-kit--2026-11-30)'s primary rough: PGA-height tufted rough,
  66–100 mm, rising out of the first cut, with scattered tufts at its mowing height. It has no mow lines; rough
  never does. The kit's deep rough (80–150 mm, with taller tufts) can be placed instead by setting
  `training_turf.ROUGH = 'Deep'`, then running `--placement` and `--palette`.
- **Passes.** They switch as you look from the opposite end and fade when you look across the cut or when they span
  too few pixels on screen. The tee and green have no passes, and green stripe contrast stays zero.
- **Mowing lines.** Blades are folded where they grow outside their cut, so the lines follow the course outlines.
- **Contact shadows.** The Training sun casts contact shadows from the grass; they draw the step at the foot of the
  first cut and the rough.

Sample controls, run with Play stopped:
- `ApplyTrainingTurf.py --gate off|on` compares the sample with the maintained palette and blade shading.
- `--light reference|day` sets the reference screenshot's late sun in the editor only.
- `--grade on|off` adds or removes a matching colour grade.
- `--contact-shadows on|off` sets the sun's contact shadows and saves the map.

In Play, **Settings → Environment → Sunset** uses the same brighter late sun as `--light reference`.

The maintained blades use upward shading normals on both faces, matching the turf's lighting direction. This reduces
the dark blade edges that flicker as Unreal combines successive frames. The Training sample's rough blades partly
use their own normals and a light sheen, so blades catch the light one by one. See the
[Sunset shimmer measurements](PhasesStatus.md#training-turf-approval-and-brighter-sunset--2026-11-30).
The blade material shares the turf's mowing bands and palette and explicitly
enables instanced static mesh support.

### Golf bag

Training stands a white stand bag beside the tee. It is a **TrainingGolfBag** actor in `L_TrainingRange` (Outliner
folder `Range/Props`), so you can see it in the editor and move it like any other actor:

1. Select **TrainingGolfBag** in the Outliner, or click the bag in the viewport.
2. Move and turn it with the gizmo, then press **End** to drop it onto the ground.
3. Save the map.

On the Training range it stands 3.4 m left of the target line, where `PlacePracticeProps.py` puts it and the two tee
rocks again after a [rebuild](CourseDesign/training_range.md#rebuild-it).

**Stand Beside Tee** (Details → **Golf Bag**) puts it back at its default spot: 0.6 m ahead of the ball and 2.7 m right
of the target line, outside the right tee marker, turned three-quarter to the tee camera, and resting on the ground
under its base and both feet. To add a bag to another range map, drag **Training Golf Bag** in from **Place Actors**.

In play, the bag shows only in Training: the Training session (`ATrainingSession`) shows it, and it hides itself
otherwise, so a course round on the same map never shows it (`Source/UOpenGolf/Private/Training/TrainingGolfBag.cpp`).
It is decoration only: it has no collision, so it never stops a ball or blocks the camera, and the hole map leaves it
out.

## Validate wind and flag movement

1. Select **RangeSettings** in the Outliner. In Details, expand **UOpenGolf → Wind**
   or search for `Wind`.
2. Set **Wind Speed (mph)** to **10** and **Wind From (degrees)** to **90** (from the right).
   Keep **Preview Wind in Editor** enabled and turn on viewport **Realtime** with **Ctrl+R**
   if it is off. Select `Flagstick` and press **F** to frame the flag.
3. Wait about 5–10 seconds. One flag should lift downwind and flap, without starting Play.
   Disable the preview checkbox to freeze editor animation; this does not disable wind
   during Play.
4. Set speed to **20** to check that stronger wind holds it farther out. Set direction to
   **270** to check that it turns the other way. Allow time to settle after each change.
   **0** is headwind and **180** is tailwind.
5. Set the wind you want and save the map before Play. Play uses those authored settings
   even if console values remain from an earlier session. Setting speed to **0** restores
   calm air; the cloth falls beside the pole and settles.

During Play, edit the same controls on the Play-world copy of **RangeSettings**. Those
runtime edits do not save back to the source map. The spawned ball also exposes
**OpenFairway → Air → Wind Speed Mph** and **Wind From Deg** for direct runtime inspection.
A shot already in motion keeps the wind captured at launch, and the flag shows that same
wind until the shot finishes. New wind then affects the flag and subsequent shots.

The console commands remain available during Play: enter `uopengolf.WindFromDeg 90` and
`uopengolf.WindMph 10` separately in Output Log → Cmd. A console change updates the
Play-world range controls and the ball; editing the range controls can change them again.
Console values can remain between Play sessions, but starting Play reapplies the map's wind.

An Unreal `WindDirectionalSource` actor is not connected to this flag or the vegetation; the range
publishes its wind through `UOpenGolfWindSubsystem` and `MPC_Wind`. Editing a material's old droop
parameters does not drive the cloth either. If nothing moves, check that wind
speed is above zero, editor preview and Realtime are enabled (or Play is running unpaused),
and the editor has rebuilt the current game modules. Rebuild and restart DebugGame if that
is your editor configuration; a Development build does not update its modules. The expected
scene is one pole and one cloth surface.

### Judge the wind against the Beaufort scale

The reference for realistic wind is the Beaufort land scale, which, like the range's controls,
reads the wind at 10 m. Enter `uopengolf.WindDebug 1` during Play: the overlay shows the authored
wind, its Beaufort force and land description, the wind at grass, flag and crown height, and the
flag's measured droop (mean angle below horizontal of its middle row) and flaps per second beside
the band expected at that force. `UOpenGolf.Course.FlagBeaufort` checks the same bands across
0–40 mph, and a 60 mph gale, without rendering and writes `Saved/Automation/FlagWind/sweep.csv`.

| 10 m wind | Force | Land | Flag | Trees and tall grass |
| --- | --- | --- | --- | --- |
| 0–3 mph | 0–1 | Smoke drifts | Hangs, at least 60° down | Still; calm is exactly still |
| 4–7 mph | 2 | Leaves rustle | Stirs and lifts, 30–75° | Leaves begin to flutter; grass begins to lean |
| 8–12 mph | 3 | Leaves and twigs in constant motion | Extended, 35° or less | Leaves in constant flutter; grass leans and waves in gusts |
| 13–17 mph | 4 | Small branches move | Flaps along its length, 20° or less | Branches move |
| 18–24 mph | 5 | Small trees sway | Flies out, 15° or less | Whole trees sway |
| 25+ mph | 6+ | Large branches, then whole trees | Straight out, snapping, 12° or less | Large sway; grass near its full lean |

The flag bands are this project's reading of the descriptions for a light golf flag; they live in
`OpenGolfBeaufort.h`. The flap rate rises in proportion to the wind (a near-constant Strouhal
number, as measured on flapping flags), at about 3 flaps per second at 10 mph.

### Wind on trees and grass

The jacarandas and the Nature Essentials grasses move with World Position
Offset from the course kit's `MF_VegetationWind`, driven by `MPC_Wind`. Leaves flutter, branches
sway and the whole plant leans and sways about its base, each from its Beaufort force upward; gusts
roll downwind at the wind's speed. Trees hold still beyond 150 m and grass where it fades out, so
distant shadows stay cached. Cut turf (including the 50 mm rough), litter, moss, rocks and seedlings
stay still. The Grass Medium rough keeps its wind assignment but is no longer placed on the range. To add wind to
other vegetation, see the [kit README](../Plugins/OpenGolfCourse/Docs/Reference.md#vegetation-wind).

## Sources and regeneration

The flagstick, ball, turf, grass and their materials belong to the
[OpenGolfCourse plugin](../Plugins/OpenGolfCourse/README.md), which documents the CC0
sources, conversions, checksums, the editable Blender sources and the rebuild steps. See
[third-party notices](../THIRD_PARTY_NOTICES.md) for asset licenses and authors.

The golf bag (`/OpenGolfCourse/GolfBag`: `SM_GolfBag`, `M_GolfBag`, `MI_GolfBag_*` and the `T_GolfBag_*` detail
textures) is modelled for this project. Its editable `SM_GolfBag.blend`, textures and scripts live outside the
repository in `~/Code/Blender/golfbag`, where `scripts/golf_bag_spec.py` holds its dimensions, its material slots and
where it stands. To rebuild it:
1. Run `~/Code/Blender/golfbag/scripts/PrepareGolfBag.py` in Blender. It writes the FBX and textures to
   `Saved/AssetImport/Prepared`.
2. Run `~/Code/Blender/golfbag/scripts/BuildGolfBag.py` through Unreal Python (`-ExecutePythonScript`, or `py <path>`
   in the editor). It is not in this repository. It edits no map: the bag in `L_TrainingRange` picks up the rebuilt mesh.

`TrainingGolfBag.h` mirrors the spec's placement numbers for **Stand Beside Tee**, so change them in both places.

The game keeps only the tracer material. Run `Assets/Scripts/UpdateRangePresentation.py` through
Unreal Python (`-ExecutePythonScript`, or `py` in the editor) to regenerate `M_ShotTrail`.
The game-owned ribbon uses a two-sided unlit translucent material with feathered
edges and a `Color` parameter (white by default) that tints the history tracers
orange. Defaults are 3 cm width (at least 0.004 × camera distance, about
2 px at 1080p, so the far arc doesn't thin below a pixel), 0.35 opacity (0.55 for history tracers) and
rollout fading below 5 m/s; these are editable game-ball presentation properties.
Because the game ball loads `M_ShotTrail` at startup, the script can't delete its
graph nodes (`!IsRooted` assertion). On an existing material it rewires emissive to
`Color` and leaves the old white constant disconnected. The ribbon reuses its vertex
buffers, recreates topology only when the drawn point count changes, and updates existing
vertices for camera motion. It skips unchanged geometry, opacity and visibility.
These are game-side presentation changes; physics still runs at 120 Hz.

The ribbon is always drawn round. Its samples come from the 120 Hz physics steps, at
least 25 cm apart, so fast-forward and low frame rates no longer coarsen it. Bounces, rollout
hops, deflections and ground-recovery snaps turn those samples sharply. The drawn path
therefore takes `TrailRoundingPasses` (8) neighbour-averaging passes, then splits any corner
that still turns more than `TrailMaxTurnDeg` (10 degrees). A bounce comes out as a dip about a metre
long that stays above its contact, and a flight arc moves by millimetres. The ribbon's
lower edge stays above the ball's lowest point, so seen from the side it is not cut by the
turf at a contact. Training keeps the last two finished shots as orange history tracers.
A course round keeps none: the tracer fades as the ball slows and is gone at rest.

The training target's selected 3 ft, 6 ft, or 10 ft ring uses `M_TargetRingLine`, generated by
`Assets/Scripts/UpdateTrainingRings.py` (run it the same way, before a drill has loaded the material in
that editor session). From the tee camera the 5 cm edges are thinner than a pixel, and as translucency
TSR does not average them, so a still camera showed their far arcs as flickering dashes. In the vertex
shader the material grows each edge, across the drawn line and away from the ground, to at least
`MinPixels` (2) on screen; the pixel shader fades it to zero at both rows. `Softness` (0) sets how: at 0
it fades within a pixel each side, a hard edge; at 1 it fades from the band's middle. `MinOpacityScale` (0.6)
dims an edge drawn wider than it is. Its colour is `Color` times the vertex colour, and its opacity is also scaled
by the vertex alpha. The rings pass no colours (opaque white). The green grid's lines carry their height colours that
way, and its moving glows fade out at both ends through the alpha and set `Softness` to 1. The fill and the putting-green
gimme ring keep `M_ShotTrail`.
`UTargetRingMesh` pads the ring mesh's bounds by 1 m so the grown edges are never culled as hidden
behind the ground; with flat bounds a 150 yd target blinked on and off.
`Assets/Scripts/ring_stability.py` measures the `UOpenGolf.Visual.TrainingTarget` sequences.

## Validation

Build and run Smoke, `UOpenGolf.Physics`, `UOpenGolf.Course` and `UOpenGolf.Range` with the
project scripts. `UOpenGolf.Range.Presentation` checks the imported ball's source diameter,
non-colliding visuals, the course-kit flagstick, its hanging cloth flag, the wind console
variables reaching the ball and the flag, the green-stimp console variable reaching the ball, and
the 3D grass switch hiding and restoring the terrain's grass. `UOpenGolf.Range.EditableLayout`
checks the saved range actors, the flag on the green and rough around the course.
`UOpenGolf.Range.RolloutSurfaces` builds flat test ground in a transient world, independent of
the map: the live ball must match the headless prediction on fairway, roll farther over a green
than over the same path tagged fairway, and read lies from physical materials. `UOpenGolf.Course.FlagCloth` checks how the
cloth hangs, flies and flaps across wind speeds; `UOpenGolf.Course.FlagBeaufort` holds it to the
Beaufort bands above. `UOpenGolf.Course.WindSubsystem` checks the world wind, its height profile and
`MPC_Wind`; `UOpenGolf.Range.WindDebug` checks the overlay's text.
`UOpenGolf.Range.WindSettings` checks saved editor controls, editor cloth preview,
Play-world wind reaching the ball, flag and vegetation, active-shot wind retention and console overrides.

For rendered inspection and a same-camera grass comparison:

```powershell
& "$env:UE_ROOT/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" "$PWD/UOpenGolf.uproject" `
  -unattended -nosound -RenderOffscreen -ResX=1280 -ResY=720 -DDC=UOpenGolfSmoke `
  '-ExecCmds=Automation RunTests UOpenGolf.Visual.RangeAssets' `
  '-TestExit=Automation Test Queue Empty' `
  "-ReportExportPath=$PWD/Saved/Automation/RangeAssets"
```

Captures are written under `Saved/Screenshots/RangeAssets/`. They include the flag in calm
air (`Flag`) and a 10 mph crosswind (`FlagWind10mph`), alongside the tee, ball and grass views.
The test records mean
editor frame intervals with grass on and off after a settling period. These
include editor and automation overhead and are not standalone-game benchmarks.
Run only one editor at a time, and check again before measuring. Another editor shares
GPU time and shader-working files, so its presence invalidates a controlled FPS comparison.
The first rendered run using the project-local cache may spend several minutes
compiling shaders.
For terrain and vegetation shimmer, use `UOpenGolf.Visual.RangeTerrain` in Play
and `Assets/Scripts/grass_stability.py --profile terrain`. The older RangeAssets views above
remain useful for the ball and flag; they are not the coastal shimmer baseline.
Compare equal-sized sequences at fixed cameras and AA settings, including grass on/off
and slow camera motion. See [phase status](PhasesStatus.md)
for later stability measurements and remaining checks.

`UOpenGolf.Range.ShotTrail`
checks path creation, monotonic rollout fade, disappearance at rest and reset for
driver, iron and slow shots. Use `check_range_render.py --map <map>
--shot-trail` for matching moving captures under `Saved/Screenshots/ShotTrail/`.
For CPU measurements without screenshot encoding, set `UE_ROOT`, build the editor,
and run on an otherwise idle machine:

```powershell
python Assets/Scripts/check_range_render.py --map /TrainingRange/Course/L_TrainingRange --shot-trail --trail-timing
```

Timing mode sets and checks a 1280x720 render
target, disables VSync, caps at 120 FPS and waits ten seconds after shaders finish.
The report's `Editor.log` includes mean/max tracer and ball CPU times, mean HUD CPU
time, and whole-frame intervals for each shot. These means cover actor/widget ticks,
not individual 120 Hz physics substeps. The game also exposes CPU trace scopes
`UOpenGolf_BallPhysics`, `UOpenGolf_ShotTrail` and `UOpenGolf_HudRefresh`.

Historical tracer comparisons reported decreased CPU work without establishing an
FPS gain. The retired implementation is available in Git history for reproducing
those comparisons. Record new measurements and platform limits in
[phase status](PhasesStatus.md).

## Targeted green and flag repair

Export the existing Blender sources with `PrepareCourseAssets.py`, then run
`Plugins/OpenGolfCourse/Scripts/FixGreenAndFlag.py` in the editor. This changes only the
green's stripe contrast, the pole mesh, and the flag material. It does not rebuild rough,
fairway, grass, ball, or source textures. The full `BuildCourseAssets.py` generator remains a
separate maintainer operation and reapplies defaults throughout the kit.

The saved map exposes the layout in the Outliner before Play. Use **Build Default Layout**
only to populate an empty controller, and **Refresh Presentation** after changing global
range presentation settings. Daylight sky capture is refreshed during setup rather than
every frame.

## Adjust daylight and clouds

Select **Environment_Daylight** in the Outliner. Its profile holds the sun path and morning fog. Enable **Override Starting Settings** to save a different starting time or cloud coverage for the map. **Preview Animation in Editor** needs Realtime and does not save its elapsed time.

During play, open **Settings → Environment** for Morning, Day and Sunset presets, time, cloud coverage and
movement. Sunset uses the brighter late-day light at 0.8. The time slider and automatic daylight can reach
twilight, where the automatic cycle holds. Changes apply immediately for the current visit. **Reset to course
defaults** restores the authored settings. Gameplay wind has its own controls.
