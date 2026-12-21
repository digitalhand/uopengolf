# OpenFairway Physics

Native C++ golf-ball physics for Unreal Engine 5.9, and an Unreal ball actor that uses Chaos only for
contact queries. Paths are relative to the plugin root unless stated otherwise. How well it matches
reference shots is in [Accuracy](Accuracy.md); validation runs are in the
[phase status](../../../Docs/PhasesStatus.md).

## Contents

- [Overview](#overview)
- [Quick start](#quick-start)
- [Units and frames](#units-and-frames)
- [Launch](#launch)
- [Air and wind](#air-and-wind)
- [Flight](#flight)
- [Impact](#impact)
- [Ground roll and rest](#ground-roll-and-rest)
- [Surfaces](#surfaces)
- [Greens](#greens)
- [Cup and hole-out](#cup-and-hole-out)
- [Obstacles, canopy and walls](#obstacles-canopy-and-walls)
- [Water](#water)
- [The ball actor in Unreal](#the-ball-actor-in-unreal)
- [Shot results](#shot-results)
- [Tests](#tests)
- [Calibration](#calibration)
- [Known gaps](#known-gaps)
- [Plugin structure](#plugin-structure)
- [References](#references)

## Overview

Every shot runs the same pipeline, in the headless simulator (`OpenFairway::ShotSimulator`) and in the ball
actor (`AOpenFairwayBall`), at 120 Hz:

```text
launch data ── spin parsing, launch vectors, air and landing response (FResolvedShotParams::Resolve)
     │
     ├─ in flight: RK4 step with gravity, drag, Magnus lift and spin decay ── contact? ──┐
     │                                                                                   ▼
     │                                    impact: restitution, friction, landing loss, bounce or settle
     │                                                                                   │
     └─ on the ground: rolling resistance, grass and air drag, slope, contact friction ◄─┘
                                      │
                               rest, or the cup (actor only)
```

- **The core** (`Public/OpenFairway/`, `Private/OpenFairway/`) is plain C++ on Unreal's `Core` module, in SI
  units, with no worlds or UObjects. It holds the equations, the surface catalog, the ball profile and the
  headless simulator.
- **The flight** is a fitted table of drag and lift against spin ratio, with a measured low-Reynolds drag rise,
  integrated with coupled RK4. Nothing about the club or the launch reaches it.
- **Contact and roll** were originally ported from the maintainer's
  [ogolf-physics](https://github.com/digitalhand/ogolf-physics) (MIT). The turf surfaces now read their landing
  loss from the impact itself and are fitted to launch-monitor roll-out.
- **The ball actor** finds contacts, normals and surfaces with Chaos sphere sweeps and line traces, and never
  simulates as a Chaos rigid body, so Chaos never competes with the equations for the ball's motion.
- **Shared steps** (`OpenFairway/ShotStep.h`): the impact and bounce test, settling, the flight to a contact
  and the landing angle are one implementation for both, so live and headless shots agree.

## Quick start

The plugin is enabled in `UOpenGolf.uproject`. To use it elsewhere, copy `Plugins/OpenFairwayPhysics/` into that
project's `Plugins/`, add `{"Name": "OpenFairwayPhysics", "Enabled": true}` to its `.uproject` and
`"OpenFairwayPhysics"` to the dependent module's `Build.cs`. It needs only the engine's `Core`, `CoreUObject`
and `Engine` modules.

### Blueprint

1. Place an **Open Fairway Ball** above ground that blocks the **Visibility** channel. It settles onto the
   ground at Begin Play.
2. Give the ground a material whose physical material is an **Open Fairway Physical Material** (the
   OpenGolfCourse plugin ships `PM_*`), or tag the ground (or its actor), such as `OpenFairway.Surface.Green`.
   Undeclared ground plays as the ball's **Default Surface**.
3. Make an **Open Fairway Launch**: ball speed (mph), vertical and horizontal launch (degrees), and the spin
   values you have, with their **Has** flags set.
4. Call **Launch**. Bind **On Ball Landed**, **On Ball At Rest** and **On Ball Holed**, or read
   **Get Shot Result** every frame.

### C++ ball actor

```cpp
#include "OpenFairwayBall.h"

AOpenFairwayBall* Ball = World->SpawnActor<AOpenFairwayBall>(TeeLocation, FRotator::ZeroRotator);

FOpenFairwayLaunch Launch;
Launch.BallSpeedMph = 150.0f;
Launch.VerticalLaunchDeg = 12.5f;
Launch.HorizontalLaunchDeg = 1.5f;
Launch.bHasTotalSpin = true;
Launch.TotalSpinRpm = 2335.0f;
Launch.bHasSpinAxis = true;
Launch.SpinAxisDeg = -9.9f;
Ball->Launch(Launch);

Ball->OnBallAtRest.AddDynamic(this, &AMyRange::HandleBallAtRest);
```

`PlaceAt(Location)` stops the ball and sets it on the ground, facing the aim line. `AimYawDeg` turns launches
clockwise from the world +X target line. The **OpenFairway|Air** properties (`TemperatureF`, `AltitudeFt`,
`RelativeHumidity` 0–1, `PressurePa` with 0 deriving it from altitude, `WindSpeedMph`, `WindFromDeg`) and
`GreenStimpFeet` apply from the next launch. `GetWindVelocityMps()`, `GetWindVelocityAtHeightMps(HeightM)`,
`GetAirDensityKgM3()`, `GetWindReferenceHeightM()` and `GetWindRoughnessM()` report the air a moving shot flies
through (the settings at rest), so scenery can show it. `PredictShot` plays the launch headless on flat ground
of one surface with the ball's air and profile.

### C++ headless simulation

```cpp
#include "OpenFairway/ShotSimulator.h"

OpenFairway::FLaunchData Launch;
Launch.SpeedMph = 114.46f;
Launch.VerticalLaunchDeg = 6.95f;
Launch.HorizontalLaunchDeg = -0.63f;
Launch.BackSpinRpm = 1931.9f;
Launch.SideSpinRpm = -47.8f;

const OpenFairway::FShotSimulationResult Result =
    OpenFairway::ShotSimulator::Simulate(Launch, OpenFairway::ESurface::Fairway);
// Result.CarryM, TotalM, LateralM, ApexM, HangTimeS, LandingAngleDeg, LandingSpinRpm, bAtRest ...

OpenFairway::FAirConditions Air;  // 75 F, sea level, dry and calm by default
Air.RelativeHumidity = 0.5f;
Air.WindSpeedMph = 10.0f;
Air.WindFromDeg = 0.0f;  // headwind
const auto IntoWind = OpenFairway::ShotSimulator::Simulate(
    Launch, OpenFairway::ESurface::Fairway, OpenFairway::FBallPhysicsProfile(), Air);
```

`Simulate` also takes a time limit, a `GroundNormal` for a planar slope through the launch point, and
`FShotSimulationOptions` (step size, a per-step `Trace` callback, a surface override for calibration). Check
`bAtRest` before treating `TotalM` as final; false means the time limit (`DefaultMaxTimeSeconds`, 120 s) ran out.
The core functions (`GolfPhysics::StepFlight`, `ResolveImpact`, `StepGround`, `CanRest`) can be called directly
with an `FBallState` in SI units; build their `FFlightEnvironment` with `FResolvedShotParams::Resolve` or
`FAirConditions::ToEnvironment`.

## Units and frames

- **Launch input:** mph, degrees and rpm. Positive horizontal launch, spin axis and side spin are to the right.
- **Core:** SI units (m, m/s, rad/s) in the OpenFairway frame: +X downrange, +Y up, +Z right (right-handed).
  Unit factors are in `OpenFairway/Units.h`; spin is `GolfPhysics::RadPerRpm` (0.10472).
- **Unreal:** centimeters, +X forward, +Y right, +Z up. The actor converts positions and directions at its
  boundary; spin stays in the core frame, so cross products keep their physical meaning.
- **Wind:** `WindFromDeg` is the direction the wind blows from, clockwise seen from above from the +X target line:
  0 is a headwind, 90 comes from the right, 180 is a tailwind. It is fixed to the world and does not turn with
  `AimYawDeg`.
- **The ball:** mass 45.93 g, radius 21.335 mm, moment of inertia `0.4 m r²` (`GolfPhysics`).

## Launch

- **Spin** (`ShotSetup::ParseSpin`): back and side spin, or total spin and spin axis, whichever is given; the
  missing ones are derived. When measured back, side and total spin disagree by more than 1 rpm, the components
  win and total and axis are recomputed (launch monitors measure the components).
- **Launch vectors** (`ShotSetup::BuildLaunchVectors`): the velocity is pitched up by the vertical launch and
  turned by the horizontal launch; the spin, `(0, −side, back)` rad/s, turns with it. A putt with no measured
  spin leaves the face sliding, with `PuttLaunchRollShare` (5%) of its rolling spin (`GolfPhysics::LaunchSpin`),
  faded out by launch speed over 12–18 m/s so a topped full shot has none. The green's grip turns it over in its
  first few tenths of a metre, and it rolls on at about 0.73 of its launch pace, so it goes 0.54–0.57 of the way a
  ball already rolling at that speed would. A measured 12 ft tour putt on stimp 11 left the face at 6.16 mph, and the
  same launch goes 13.1 ft here (see [Known gaps](#known-gaps)). A launch monitor measures the
  pace off the face; a stimpmeter ball, by contrast, is already rolling, and the green's stimp is calibrated for it.
  Measured spin is used as given, so a putt with a few rpm measured plays like one with none, and no shot with
  measured spin is touched. With none measured, only a launch that meets the ground at under 2 m/s (the bounce
  profile's 0.75–2 m/s landing ramp) and under 18 m/s starts this way: putts from any surface and low bump-and-runs.
  A lofted chip with no measured spin has none at launch. `UOpenGolf.Physics.GreenPlay` checks the scope, and
  `GameplayPins` pins a no-spin fringe putt, low bump and lofted chip.
- **Into the ground:** a launch whose velocity points into or along the ground contacts it at t = 0. It has no
  carry and never flies (see [Topped shots](#topped-shots)).
- **Landing bucket** (`LandingBucket::Classify`), from the launch's backspin and vertical angle: **Run** below
  4000 rpm, **Release** below 5500, **Check** below 7500, and above that Check under 18° and **Spinback** from
  18°. Each bucket has a first-impact bite (`FBallPhysicsProfile::LandingResponses`):

  | Bucket | Bite scale | Largest spin-back, m/s |
  | --- | ---: | ---: |
  | Run | 0 | 0 |
  | Release | 0.50 | 0 |
  | Check | 0.85 | 0 |
  | Spinback | 1.00 | 1.20 |

  The response a shot gets is blended between neighbouring launch angles (5, 14, 21.5, 27.5, 31.5, 36.5°) and
  spins (1250, 3250, 4750, 6500, 8500 rpm), so there is no step at a bucket edge; the bucket itself is a label.
  The bite fades in over 8–20 m/s of impact speed and acts only on green and sand: turf has its own landing law.

## Air and wind

`FAirConditions` gives the air (defaults 75 °F, sea level, dry, calm):

- **Density:** the barometric formula from `AltitudeFt` at the air temperature, or a measured station pressure
  (`PressurePa`). Dry air is `p / (R T)`; humid air adds water vapour at its Tetens saturation pressure, the dry
  air keeping only its partial pressure, so humid air is lighter. 75 °F at sea level is 1.188 kg/m³.
- **Viscosity:** Sutherland's law.

Wind is slowed by the ground: it is about zero at the grass and grows with height by the neutral log profile,
`wind(h) = wind_ref · ln(h / z0) / ln(h_ref / z0)` (`WindProfile`):

| Setting | Default | Meaning |
| --- | --- | --- |
| `WindReferenceHeightM` | 10 m | Height of the authored `WindSpeedMph`, as in weather reports; 0 keeps the wind uniform |
| `WindRoughnessM` | 0.03 m | Roughness length of open short grass (WMO class "open", after Davenport and Wieringa) |

| Height | 1 m | 2 m (the flag) | 5 m | 10 m | 30 m |
| --- | ---: | ---: | ---: | ---: | ---: |
| Share of the authored wind | 60% | 72% | 88% | 100% | 119% |

- In flight the height is the ball centre's height above the launch ground (the core has no world access); a ball
  below its launch ground gets no wind. A ball on the ground meets the wind one radius above its own lie, wherever
  that lie is, which under the profile is none.
- The share is 0 at or below the roughness length and stops growing above 100 m. Settings that cannot describe a
  profile (non-finite, or a reference height inside the roughness) fall back to uniform wind.
- There are no gusts.

## Flight

Each 120 Hz step is one coupled RK4 step (`GolfPhysics::StepFlight`) of position, velocity and spin. At every
stage the wind is read at the stage's height and the aerodynamics are resampled:

- **Forces:** gravity (9.81 m/s²), drag `½ ρ A Cd v_air²` against the air-relative velocity, and Magnus lift
  `½ ρ A Cl v_air²` along `ω × v_air`. Below 0.5 m/s of air speed there are no aerodynamic forces, and lift needs
  more than 0.1 rad/s of spin.
- **Spin decay** (Smits and Smith): `dω/dt = −2×10⁻⁵ · v_air / R · ω`. A typical drive keeps most of its spin.
- **Coefficients** (`FlightAerodynamics::Sample`): functions of the spin ratio `W = |ω| R / v_air` and the
  Reynolds number `Re = ρ v_air 2R / μ` only, from the table in `Private/OpenFairway/SpinRatioData.h`:

  | W | 0.06 | 0.08 | 0.10 | 0.12 | 0.15 | 0.16 | 0.22 | 0.32 | 0.50 | 0.80 |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
  | Drag | 0.190 | 0.207 | 0.225 | 0.238 | 0.246 | 0.279 | 0.299 | 0.324 | 0.361 | 0.361 |
  | Lift | 0.130 | 0.145 | 0.179 | 0.198 | 0.225 | 0.239 | 0.285 | 0.332 | 0.353 | 0.413 |

  Both are piecewise linear in W and held at the ends; lift rises linearly from zero at no spin to the first knot.
  Below Re 100k, drag adds 0.6838 of the measured rise of a modern ball's drag over its Re 100k value (the drag
  crisis, `BallData.h`: 0.49 at Re 50k, 0.33 at 65k, 0.25 at 75k, 0.215 at 100k).
- **Coverage:** the table was fitted over Re 35k–215k and W 0.06–0.8 (about 36–175 mph ball speed). Outside it
  `FFlightAerodynamicsSample::bOutsideMeasuredCoverage` is set and the replay reports the time spent there.
- **Contact:** when a step ends below the ground, `ShotStep::FlyToContact` bisects the step (20 halvings) for the
  moment the ball meets the ground plane and flies to it, so a very low launch whose whole flight fits in one step
  still carries.

How the table was fitted, and how far each reference is from it, is in [Accuracy](Accuracy.md).

## Impact

An impact (`GolfPhysics::ResolveImpact`, through `ShotStep::Impact`) reads the incoming normal speed `vn` and the
**backspin across the ball's travel**: sidespin and spin about the contact normal cannot check a ball. In order:

1. **Restitution** `e`: a base curve `0.45 − 0.01 vn + 0.0002 vn²` (0.25 above 20 m/s), reduced by spin (up to
   30% by 1500 rpm, 70% by 3000 rpm), and that reduction scaled by impact speed (none of it at 0, half at 12 m/s,
   all from 25 m/s).
   An impact slower than 2 m/s (4 m/s for a later bounce) does not rebound; a later bounce keeps half its
   restitution. The surface scales it (sand 0.60) and sand has its own thresholds.
2. **Normal impulse** `m (1 + e) vn`.
3. **Friction impulse:** `−(2/7) m · slip` at the contact point, capped by kinetic friction times the normal
   impulse (the Coulomb limit). On a surface with a spin-back response above 1 (the green), the first impact's
   cap grows with the response once the landing is steeper than the critical angle, which a high-spin, fast
   landing raises (see [Greens](#greens)).
4. **Tangential loss.** On turf (any surface with `LandingAngleLoss` or `LandingSpinLoss`), the impact keeps
   `exp(−k · vn/vt) · max(0, 1 − min(c · R ωb, G) / vt)` of its tangential velocity and contact-plane spin, with
   `vt` the incoming tangential speed, `ωb` the backspin, k = 0.665, c = 0.464, and `G` the Coulomb bound per unit
   mass. A steeper landing digs in and keeps less; backspin grips, but only with load, so a ball skimming the turf
   keeps nearly all its pace. Elsewhere a first impact keeps `0.55 · clamp(1 − rpm/8000, 0.4, 1)`, faded in over
   0.75–2 m/s of normal speed, and a later bounce 0.70–0.85 by spin ratio. A grazing contact also spends less
   energy pushing into the surface (`ImpactRetentionScale`, sand 0.25).
5. **Sand plow:** each sand impact removes `SandPlowRatio` (2.5) times `vn` of forward speed, so a shallow
   full-shot landing stays near its pitch mark.
6. **Landing bite** (green and sand, first impact): Penner's `2Rω/7` check, times the bucket's bite scale and the
   surface's spin-back response, faded in by how far the landing is steeper than the critical angle and by impact
   speed (8–20 m/s). It removes forward speed down to zero, or down to the bucket's spin-back speed on a spin-back
   surface, and never adds energy.

After the impact the ball **bounces** if it leaves fast enough to rise 0.25/(2g) m (about 0.5 m/s on level
ground; sand 1 mm); otherwise it **settles** on the surface (its normal velocity removed) and rolls.

## Ground roll and rest

Each ground step (`GolfPhysics::StepGround`) solves resistance and contact together:

- **Grass drag:** linear `6π R η v` (η the surface's grass viscosity) integrated exactly over the step, and a
  speed-squared form drag `c_f v²` for blades the ball pushes through.
- **Air drag:** the ball on the ground still meets the air: a drag polynomial in Re times a spin-drag multiplier
  (`FlightAerodynamics::GroundDragCoefficient`, the model the turf and the green speed were calibrated with),
  scaled by `FBallPhysicsProfile::GroundDragScale` (1.01), against the wind one radius above the lie.
- **Rolling resistance:** `μr · N`. On green and turf it is the surface's own; on sand a landing's impact spin
  multiplies it (`SpinFrictionMultiplier`, up to 2.5 at 2750 rpm, less at low ground speed). The same multiplier
  scales the sliding friction of the contact on green and sand; turf takes neither.
- **Slope:** gravity's component along the ground drives the ball; the turf resists the drive up to
  `μr × 1.6` (`FRolloutProfile::SlopeResistanceRatio`) of the normal load, so a slope holds a resting ball up to
  `atan(1.6 μr)`.
- **Contact:** a Coulomb-capped impulse `−(2/7) m · slip` that turns sliding into rolling each step; spin decays
  in the grass and spin about the normal is resisted.
- **Stop and rest:** below 0.05 m/s with little contact-plane spin, on a slope the surface holds, the ball stops;
  `CanRest` then ends the shot. A ball that only pivots about the normal can rest.

### Topped shots

A full shot struck into or along the ground (it contacts the ground at t = 0) rolls for the rest of its shot with
its own share of the grass drag, on every surface it rolls over (`GolfPhysics::StruckAlongGround`): the turf's
linear grass drag times `StruckViscosityScale` (0.26) and its form drag times `StruckFormDragScale` (0.69). This is
the one rule in the roll that reads how the shot started. Launch-monitor exports roll topped shots about 1.2 yd per
mph, far farther than a ball that lands from a short, low flight in nearly the same state, and no rule that reads
only the ball's state fits both.

- The share fades in with launch speed over 12–18 m/s (27–40 mph), the same ramp that tells a putt from a topped
  shot, so putts and Texas wedges roll as before and stay continuous across 0°.
- At full speed, total distance steps at 0°: at 60 mph and 2000 rpm a ball struck along the ground goes much
  farther than one launched at 0.1°. The references step the same way. On each side of 0° the total changes by at
  most 15% per degree and 3% per 0.1° (`UOpenGolf.Physics.RolloutRegression`).
- Green and sand have no struck drag (scales 1).

## Surfaces

Declare a surface with an `UOpenFairwayPhysicalMaterial` (its **Surface** property) on the ground's material,
material instance or Landscape layer, so a mesh drawn with that material plays as that surface. Contact sweeps and
ground probes return the hit's physical material, so complex collision (Landscape layers, per-face materials)
resolves per contact. Engine physical-material friction does not affect the ball.

`AOpenFairwayBall::ResolveSurface` takes the first match:

1. An `OpenFairway.Surface.<Name>` tag on the hit component (`GetSurfaceTag(Surface)` returns it).
2. An `UOpenFairwayPhysicalMaterial`: the hit's, else the component's simple-collision material.
3. An `OpenFairway.Surface.<Name>` tag on the component's actor.
4. The ball's **Default Surface** (Fairway).

The catalog (`SurfaceCatalog`, `Private/OpenFairway/Surfaces.cpp`):

| Surface | Kinetic friction | Rolling friction | Grass drag η | Form drag, 1/m | Critical angle, rad | Stimpmeter |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| Fairway | 0.50 | from the setting (0.1345 at 4.0 ft) | 0.0242 | 0.0086 | 0.29 | 4.0 ft (setting, 2.5–6.0) |
| Soft fairway | 0.56 | 0.0657 | 0.0342 | 0.0121 | 0.32 | |
| Rough | 0.62 | 0.6665 | 0.0456 | 0.0162 | 0.35 | 1.0 ft (fixed) |
| Firm | 0.30 | 0.0281 | 0.0142 | 0.0051 | 0.25 | |
| Fringe | 0.56 | 0.1100 | 0.0349 | 0.0124 | 0.29 | 4.0 ft (fixed) |
| Green | 0.58 | from the stimp (0.0747 at 10 ft) | 0.0009 | 0 | 0.36 | the stimp |
| Sand | 0.65 | 0.45 (`SandRollingFriction`) | 0.012 | 0 | 0.45 | |

- **Turf** (fairway, soft fairway, rough, firm, fringe) shares the landing law (k 0.665, c 0.464) and the struck
  drag scales; impact spin does not multiply its friction. Only fairway was fitted (see [Calibration](#calibration));
  the others keep their ported ratios of grass drag to fairway's. Fairway, fringe and rough take their rolling friction
  from a stimp reading, solved with their own grass drag as the green's is (`SetRollDistance` in `BuildCatalog`). Soft
  fairway and firm keep their ported ratios of rolling friction to the fitted fairway's 0.0469.
- **Fringe** (the green's collar) reads a fixed 4.0 ft (`TurfSpeed::FringeStimpFeet`). A collar is mown at about
  fairway height, so it reads the standard fairway. Its grass drag is higher than fairway's, so a faster ball slows more
  on it: one rolling at 4 m/s goes about 3.8 m on fringe and 4.2 m on a 4.0 ft fairway. Rough reads a fixed 1.0 ft
  (`TurfSpeed::RoughStimpFeet`).
- **Sand** has restitution 0.60, grazing retention 0.25, its own bounce thresholds, the plow and a high rolling
  friction, so a ball that rolls in at 4 m/s stops within 2 m.
- The ball profile (`FBallPhysicsProfile`) can scale every surface's kinetic friction, rolling friction and grass
  drag, and offset its critical angle.

## Fairway speed

- **One setting for every fairway.** The ball's **Fairway Stimp Feet** (2.5–6.0, default 4.0;
  `FBallPhysicsProfile::FairwayStimpFeet` headless) sets the Fairway surface's rolling friction from the next launch. The
  game's **Settings › Game › Fairway speed** sets Training and the starting choice for new rounds, and a round's setup has
  its own slider; both step by half a foot. Soft fairway, rough, firm, fringe, green and sand are unchanged, as is the
  fairway's grass drag.
- **The reading is solved directly.** `FairwaySpeed::RollingFriction` runs the green's stimp solve with the fairway's
  linear and speed-squared grass drag (both reach a rolling ball through 5/7, as the air drag does). At the 4.0 ft
  standard (`FairwaySpeed::StandardStimpFeet`) it returns the catalog value, which is the same solve.

  | Fairway stimp, ft | 2.5 | 3.0 | 3.5 | 4.0 | 4.5 | 5.0 | 5.5 | 6.0 |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
  | Rolling friction | 0.2510 | 0.1991 | 0.1621 | 0.1345 | 0.1132 | 0.0962 | 0.0823 | 0.0709 |

  A stimpmeter roll on level fairway measures each reading within 0.1 m (`UOpenGolf.Physics.FairwayStimp`). A faster
  fairway also holds a resting ball on less slope, since the holding slope scales with rolling friction.
- **The collar does not follow.** The fringe stays at 4.0 ft and rough at 1.0 ft, so a fairway set below 4.0 ft rolls
  slower than the collar around its green.

## Greens

- **Speed.** The ball's **Green Stimp Feet** (8–15, default 10; the `uopengolf.GreenStimp` console variable on the
  range, `FBallPhysicsProfile::GreenStimpFeet` headless) sets every green's rolling friction from the next launch.
  `GreenSpeed::RollingFriction` solves, by bisection, for the constant deceleration that with the green's grass drag
  and the ground air drag in standard air stops a ball leaving a stimpmeter at 1.83 m/s at the stimp distance;
  rolling friction is `7 a0 / (5 g)`.

  | Stimp, ft | 8 | 10 | 11 | 12 | 13 | 15 |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: |
  | Rolling friction | 0.0943 | 0.0747 | 0.0675 | 0.0616 | 0.0566 | 0.0485 |
  | Holds a resting ball up to | 8.6° | 6.8° | 6.2° | 5.6° | 5.2° | 4.4° |

- **Grass drag** is 0.0009, below fairway's, so a ball rolling from fairway onto a green after a full-shot landing
  goes farther than on fairway, and a stimp-10 green out-rolls fairway after any landing spin. Fast putts meet
  less speed-dependent drag than on a high-drag green (see [Known gaps](#known-gaps)).
- **Landing.** The green has the strongest spin-back response (1.12, with up to 0.12 rad more critical angle for
  3500–5500 rpm landings at 8–20 m/s) and takes the landing bucket's bite, so a Check wedge holds and a Spinback
  flop draws back about 1.5 yd; the same shots on fairway do not spin back. `FShotSimulationResult` reports
  `FirstImpactTangentInMps`, `FirstImpactTangentOutMps` (negative after spin-back) and `bFirstImpactSpinback`.
- **Slopes and break.** The actor uses each contact's normal, so a contoured green breaks putts; `Simulate` takes a
  planar `GroundNormal`. Grain and firmness are not modelled.
- **Building greens.** A green is ground whose material carries `PM_Green` (`MI_Green`, `MI_TerrainSurface_Green` in
  OpenGolfCourse) or a component tagged `OpenFairway.Surface.Green`. The terrain builder sets `PM_<Surface>` on each
  region mesh; a green painted as a Landscape layer needs that layer's physical material set to `PM_Green`.

## Cup and hole-out

The green is a solid surface, so the cup is a capture rule (`OpenFairway/CupCapture.h`, after ogolf's
`CupCapture.cs`); a 108 mm hole in the ground mesh would meet the ball as a wall. Each cup has its own frame (its
centre at the surface, +Y its normal), so cups on slopes work the same way.

| Rule | Value |
| --- | --- |
| Cup | Regulation: 4.25 in (108 mm) across, 4 in (101.6 mm) deep |
| Rolling capture | Lip-entry model (Holmes 1991): a ball crossing along a chord drops if it falls one ball radius before the far rim, `MaxCaptureSpeed(offset) = 2 √(r_cup² − offset²) · √(g / 2 r_ball)`: about 1.64 m/s through the centre, 0 at the rim. A ball that stops over the cup is holed |
| Lip-out | A faster ball crosses the open cup (`AdvanceCrossing`): ballistic motion in the cup frame, sphere contact with the rim at impact time (restitution 0.1, friction 0.3, uncalibrated defaults). It hops over the far lip, turns across the cup, or hits the back and drops |
| Dunk | A descending contact inside the cup at green level, from flight or a bounce |
| Height gate | The centre within two ball radii (a contact within one) of the surface, so a ball on the flagstick never counts |
| Drop | The ball settles on its entry side, as close to the centre as the flagstick allows, fully below the surface |

On the actor, `SetCups(TArray<FOpenFairwayCup>)` registers cup positions (world cm) and normals; `SetCupLocations`
is the position-only form with world-up normals. A rolling ball's move each step is tested against every cup
before the green sweep (`CupCapture::ApertureEntry`); the earliest entry wins. A holed ball sinks over
`HoleDropSeconds` (0.35 s): `OnBallHoled` fires at capture and `OnBallAtRest` after the drop. The latest crossing's
entry speed, capture limit, offset, spin, exit velocity and `CupMaxHeightM` are in the shot result. The course kit
draws the cup and lifts the flag ([Open Golf Course](../../OpenGolfCourse/Docs/Reference.md#cup)).

## Obstacles, canopy and walls

The rules are in `OpenFairway/Obstacles.h`; the actor's statics of the same names forward to them.

- **Walls:** a contact steeper than about 45° (normal Y below 0.7) reflects the ball, which keeps 30% of its speed.
- **Obstacles:** components or actors tagged `OpenFairway.Obstacle` (`GetObstacleTag()`), such as tree-trunk
  colliders, always deflect: the ball reflects off the horizontal part of the contact at 30% speed and never lands
  or rests on them; one dropping onto a flat top leaves along its offset from the obstacle's axis at 1 m/s or more.
  Ground probes look through obstacles. OpenGolfSavanna tags its trunk collision.
- **Canopy:** components or actors tagged `OpenFairway.Canopy` (`GetCanopyTag()`) with an overlap-only response on
  the trace channel, such as a tree's foliage volume, never block. A ball in the air inside one keeps
  `exp(−path / 4 m)` of its speed and spin and turns by a seeded angle of at most `6° · √path`, seeded by instance
  and step so a repeated shot repeats.
- `PredictShot` and the headless simulator have no obstacles or canopy.

## Water

The model is in `OpenFairway/Water.h`, in core frame and SI units, for still fresh water by default. It draws
nothing: in the game, Unreal's Water plugin draws the water and this model moves the ball.

- **Where water is.** Anything that holds water registers an `FOpenFairwayWaterVolume` with the world's
  `UOpenFairwayWaterSubsystem` (`OpenFairwayWater.h`): a plan outline in world cm, its surface height `LevelCm`, a
  fallback depth `MaxDepthCm`, its `FOpenFairwayWaterSettings`, the actor that placed it and, for moving water, its
  current (`FlowAtMps`, m/s at a world point; unset is still). A course water body
  registers one per body of water its fill found; their outlines may run on under the bank, where the ball's bottom is
  above the level and so stays dry. Each step, after the safety
  stops and before the cup, the ball asks the registry whether its move took its bottom (the centre less the radius)
  down through a surface inside an outline (`FindEntry`, a bounding-box test first). With nothing registered the step
  is unchanged. `ImmersionAt` gives how deep the ball's bottom is under a surface, for the steps below.
- **Partial immersion.** Every force follows how deep the ball's lowest point is under the surface, `h` from 0 to
  `2r`. Buoyancy and added mass take the submerged cap's volume, `πh²(3r − h)/3` (`SubmergedVolume`); drag takes the
  submerged part of the cross-section, the circular segment `r²·acos((r − h)/r) − (r − h)·√(2rh − h²)`
  (`SubmergedArea`). Both grow smoothly from nothing, so there is no jump as the ball goes in, and a ball fully under
  gets exactly the whole-ball step.
- **Current.** Drag acts on the ball's speed through the water, `v − flow`, so a sinking ball drifts with the current
  and a ball resting in it is pushed. Skips use the ball's own velocity.
- **Skip.** A ball skips when its entry is flatter than the critical angle and at least `SkipMinSpeedMps` (15 m/s).
  The critical angle is Johnson and Reid's sphere ricochet limit, `18° / √(ρ_ball / ρ_water)`: about 16.9° for a golf
  ball of density about 1130 kg/m³. A skip returns `SkipRestitution` (0.45) of the downward speed upward and keeps
  `SkipSpeedRetention` (0.75) of the along-surface speed and of the spin; the ball flies on, and skips chain.
- **Plunge.** Any other entry in flight goes under. The submerged step (`StepSubmerged`) moves the ball and the added mass of a
  sphere (half the water it displaces) under its weight less buoyancy, then applies quadratic drag
  (`DragCoefficient` 0.45) solved exactly over the step, which stays stable at any entry speed. Spin decays at
  `SpinDecayPerS` (8 /s).
  - A 30 m/s entry slows below 1 m/s within about 1.5 m.
  - The ball sinks at about 0.40 m/s at most (`TerminalSinkSpeed`).
  - Under water the actor sweeps on its trace channel and rests on the first ground it meets (a carved bed), at
    `MaxDepthCm` below the surface, or after `MaxSubmergedS` (4 s).
- **Wading.** A ball on the ground that rolls into water keeps rolling and is not plunged. Each step after the ground
  step, `Wade` adds the water's drag on its submerged part and the buoyancy that eases it along a slope, and takes the
  water's share of its spin; its velocity stays along the ground.
  - It may stop in the water, roll out the far side of a puddle slower, or, once it is fully under, sink as a plunge
    does.
  - The entry still splashes and fires the events, at the edge.
- **Results and events.** The result records `bEnteredWater` (the ball met water during the shot), `bInWater` (it
  ended in the water: sunk, or at rest with any part under the surface), the entry point, the skips and the water's
  owner (see
  [Shot results](#shot-results)); carry and landing are measured at the entry, and `Surface` keeps the last lie on
  ground. `OnBallEnteredWater` fires at every skip and at the plunge, as does the registry's `OnWaterEntered` for every
  ball, which splashes and rules listen to.
- The skip restitution and retention are tuned for play, not measured. `PredictShot` and the headless simulator have no
  water.

## The ball actor in Unreal

| Each 120 Hz step | How |
| --- | --- |
| Flight or ground step | `GolfPhysics::StepFlight` / `StepGround` |
| Move and find contacts | `SweepSingleByChannel` with a sphere 0.5 mm smaller than the ball (the true sphere when descending, so a grazing touchdown is not missed) |
| Stay grounded while rolling | `LineTraceSingleByChannel` ground probe |
| Impact, bounce, settle, roll, rest | The core, through `OpenFairway/ShotStep.h` as in the headless simulator |
| Surface under the ball | The hit's `UOpenFairwayPhysicalMaterial`, or `OpenFairway.Surface.*` tags |

- After a landing the ball spends the rest of the step moving with its rebound, with another sweep, as the headless
  loop does. A ball 0.5 m or more below the ground under it is lifted back; one 1000 m from its launch or 100 m below
  it stops as a safety stop, as does a shot still moving after `MaxShotSeconds` (120 s).
- Up to 12 steps run per frame; after a longer stall the excess time is dropped, so below about 10 fps simulation
  runs slower than wall time. The actor is shown between the last two steps, so it moves every frame at any frame
  rate (`GetSimulatedLocation()` is the step's position).
- **Presentation only:** the mesh turns as it rolls (`bVisualRoll`, at most a radian per frame so it never reads as
  turning backwards); flight spin is not shown. `bDrawTracer` draws a debug path; the game's shot trail is separate.
  A subclass that draws its own path overrides `OnSimulationStep(SimulatedLocation)`. It is called before each fixed
  step of a moving ball with the location that step starts from, which is never ahead of the ball as shown. The path
  then follows the simulation at its own rate, whatever the frame rate or time dilation.
- Live and headless shots agree: `UOpenGolf.Range.FlightParity` and `RecordedContactParity` hold the live carry and
  total within 0.25 yd of `PredictShot`, at 30 and 144 fps and through frame stalls.
- The implementation is split by concern: `OpenFairwayBall.cpp` (lifecycle, launch, frame stepping, results, air),
  `OpenFairwayBallMotion.cpp` (the step and contact response), `OpenFairwayBallSurface.cpp` (surfaces, tags, ground
  queries), `OpenFairwayBallCup.cpp` and `OpenFairwayBallPresentation.cpp`.

## Shot results

`FOpenFairwayShotResult` is updated every frame while the ball moves and passed to the events:

| Field | Meaning |
| --- | --- |
| `CarryM` | Downrange distance at the first landing |
| `TotalM`, `RollM` | Current downrange distance (the total at rest), and `TotalM − CarryM` (negative after spin-back) |
| `LateralM` | Offline from the aim line, positive right |
| `ApexM` | Highest point above the launch point |
| `HangTimeS`, `LandingAngleDeg`, `LandingSpeedMps`, `LandingSurface` | First landing |
| `Surface` | Surface under the ball now (the lie at rest) |
| `LandingBucket` | Run, Release, Check or Spinback |
| `bLanded`, `bAtRest`, `bHoled` | Landed; at rest; dropped into a cup |
| `TerminationReason` | `Rest`, or `SafetyStop` past `MaxShotSeconds` or out of the playable area |
| `bEnteredWater`, `WaterEntryLocation`, `WaterBody` | Met water during the shot (a skip, a plunge or rolling in), where it first went in (ball centre, world cm) and whose water |
| `bInWater` | Ended in the water: sunk to the bed, or at rest with any part of it under the surface. Only this one is a water penalty |
| `WaterSkips` | Times the ball skipped off water |
| `ElapsedS` | Simulated time since launch |

Distances are measured along the shot's horizontal launch direction.

## Tests

From the repository root (`bash Assets/Scripts/ue.sh test --filter UOpenGolf.Physics` on Linux):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File Assets/Scripts/ue.ps1 Test -Filter UOpenGolf.Physics
```

| Test | What it checks |
| --- | --- |
| `UOpenGolf.Physics.GameplayPins` | 27 headless shots across every surface, air, wind and a sidehill putt, the stimp friction at 8, 10 and 13 ft and the ground drag: carry, total, offline (0.01 yd), apex (0.01 ft), hang time, landing angle and bounces pinned. A change here changed the physics |
| `UOpenGolf.Physics.Core` | Air properties, spin parsing, launch vectors, friction, rest and rebound rules, green speed |
| `UOpenGolf.Physics.FlightModel` | The flight table: values, never falling with spin, drag at least 0.17, the drag crisis and its continuity, lift against the measured modern ball, coverage, no dependence on the ground scales or heading; eight reference carries |
| `UOpenGolf.Physics.FlightIntegration` | Vacuum ballistics, spin decay keeping its axis, mirrored launches, no carry step with speed |
| `UOpenGolf.Physics.LandingResponse` | Landing buckets, the interpolated bite and its continuity across every bucket edge, backspin picking the bucket |
| `UOpenGolf.Physics.Wind`, `WindProfile`, `WindHeight` | Wind direction and frame, a ball moving with the air, the log profile and its limits, a flight step reading the ball's height, low and high shots in profiled and uniform wind |
| `UOpenGolf.Physics.RolloutRegression` | The ground step never adds energy and ends rolling; timestep convergence; spin about the normal; air drag on the ground; the turf landing law, its grip bound and its independence from the launch; topped shots and launch-angle continuity; turf speeds |
| `UOpenGolf.Physics.GreenPlay`, `GreenRollout`, `GreenStimp`, `SlopeRollout` | Putt distance and green speed, the landing buckets' bite, spin-back on the green and not the fairway, slopes; the green out-rolls fairway; the stimp reaches predictions; slope hold |
| `UOpenGolf.Physics.Sand` | Sand landings rest, the plow, rolling into a bunker |
| `UOpenGolf.Physics.CupCapture`, `CupContact` | The capture rules; lip crossings end, never gain energy and converge with smaller steps on flat and sloped cups |
| `UOpenGolf.Physics.ObstacleResponse`, `CanopyResponse`, `SurfaceResolution`, `VisualRoll` | Obstacle and canopy response and tagging, the surface resolution order, the visual roll |
| `UOpenGolf.Physics.Water.Entry`, `Skip`, `Sink`, `Immersion`, `Current`, `Wade`, `Ball` | The ball's density, the critical angle and the entry angle; flat fast entries skip, steep or slow ones plunge, and a low shot skips a few times before it sinks; the sink speed and the stopping distance; the submerged volume and section from dry to full, and the whole-ball step when fully under; a current carrying a sinking ball; wading slowing a rolling ball more the deeper it is; the ball actor plunging to a bed, rolling in at the edge, rolling through a puddle and out dry, skipping then sinking, and flying over water untouched |
| `UOpenGolf.Physics.ShotLibrary`, `ClubLabelIndependence` | Replays the shot library into `Saved/ShotLibrary/results.csv` (every shot rests, stays finite and converges within 0.1 yd of a 960 Hz run); club labels cannot change a shot |
| `UOpenGolf.Physics.ShotInterrupt` (game module) | A shot past its time limit ends as a safety stop; re-teeing mid-flight finishes the shot |
| `UOpenGolf.Range.Shot`, `FlightParity`, `RecordedContactParity`, `FrameRates`, `RecordedShots`, `RolloutSurfaces`, `ObstacleContact`, `CupThirtyFoot`, `HolePlay`, `GreenContour` (game module) | The ball actor in the range and on the hole: live against headless, frame-rate independence, surfaces, obstacles and canopy, cups and contours |
| `UOpenGolf.Calibration.Rollout` (opt-in) | Not a check: the turf fit (see [Calibration](#calibration)) |

## Calibration

The physics is checked and fitted against reference shots kept outside the repository
([Assets/Data](../../../Assets/Data/README.md#where-the-data-lives)); commands are in
[Development](../../../Docs/Development.md#physics-accuracy-scripts) and results in [Accuracy](Accuracy.md).

- **Flight:** `Assets/Scripts/flight_fit.py` reads the table and ball constants from the engine headers and flies
  the same RK4 flight in Python. `check` reports the shipping table; `fit` refits every knot; `refine` refits the
  low-spin knots toward one session while holding higher-spin launches. Both print a candidate table; nothing edits
  the engine.

### Turf calibration

`UOpenGolf.Calibration.Rollout` (`ue.ps1 Test -Filter UOpenGolf.Calibration.Rollout`, about two minutes) fits the
fairway to the local launch-monitor shots with a reference total, on flat fairway at 75 °F, grouping shots by launch
values only, and writes every candidate to `Saved/ShotLibrary/calibration.csv`. It never changes the catalog.

1. **Turf values:** k, c, rolling friction and both grass drags, scored on the roll error of the shots that fly.
   Every shot must rest; total may change by at most 14% per degree and 2.8% per 0.1° of launch (except across 0°);
   the fairway must be slower than the green and at least 6 ft on a stimpmeter; rough must hold a resting ball on a
   slope at least 1° steeper than a green does.
2. **Struck drag:** the two struck-along-the-ground scales, on the shots launched below 0°.

The catalog holds the result (`Private/OpenFairway/Surfaces.cpp`). The other turf surfaces follow fairway by their
ported ratios of grass drag. The catalog then sets the rolling friction of fairway (4.0 ft), fringe (4.0 ft) and rough
(1.0 ft) from stimp readings, so their roll no longer comes from the fit; soft fairway and firm keep their ported ratios
of rolling friction to the fitted fairway's.

## Known gaps

- **Roll was fitted with earlier landings.** The flight lands about 1.3° steeper than the launch-monitor model the
  turf was fitted to, so mid launches roll about 2 yd short and one accuracy gate fails (see
  [Accuracy](Accuracy.md#roll)). `UOpenGolf.Calibration.Rollout` can refit the turf to the current landings.
- **The flight table is fitted, not measured:** only its low-Reynolds drag rise and its low-spin lift shape come from
  a measured ball. The references disagree by several yards for the same launch; outside about 36–175 mph the curves
  are held at their ends.
- **Headwinds** have not been compared with published wind data for this flight table.
- **Putts skid, unlike sim putting charts.** A putt leaves the face sliding (see [Launch](#launch)), so on a stimp-11
  green 3.9, 6.0, 9.5 and 12.5 mph putts go about 5, 13, 30 and 49 ft. Putting charts in common simulator use (10, 20,
  40 and 60 ft) play the ball as if it left the face already rolling, which here would go 10, 23, 53 and 84 ft
  (`UOpenGolf.Physics.GreenPlay` reports both). A measured putt sides with the skid. In Quintic Ball Roll's ten 12 ft
  putts by a top-60 tour pro on a flat stimp-11 green (Hurrion et al., "Speed Changes Everything", WSCG 2016,
  Table 1), the ball left the face at 6.16 mph with 26 rpm of roll at 2.14°. It was at 4.22 mph (4.05–4.46) 16 in out
  and reached true roll 19 in out (15–23). The same launch here goes 13.1 ft, is at 4.25 mph 16 in out and loses 30%
  of its pace before true roll. TrackMan's putting guide shows the same kind of drop: 5.8 mph off the face, 4.4 mph
  at roll (25%). Started rolling, the putt would go about 24 ft; the charts give about 20 ft for 6 mph. `GreenPlay`
  checks the putt against these figures. Two gaps remain:
  - **The skid ends early:** true roll comes 13 in out, against 19 in measured (TrackMan's example skids 0.72 m of
    5.30 m). The green's sliding friction (0.58) grips harder than the 0.35–0.42 these measurements imply. Roll speed
    after a skid does not depend on that friction, so distance moves only a few percent. The same friction shapes
    the bite and spin-back of approach shots landing on the green, so retuning it is its own change.
  - **No speed-to-distance data across putt lengths:** only the one 12 ft putt has been compared.
- **Topped shots:** matching them takes a rule that reads how the shot started, so total distance steps at 0° at full
  speed (see [Topped shots](#topped-shots)).
- **Still empirical:** the restitution curve and its spin cut, the later-bounce cutoff and scale, the green and sand
  landing (retention and the landing bucket's bite), the rim's restitution and friction, and the struck drag. No roll
  reference is faster than 121 mph ball speed, and none was hit on rough or the other turf surfaces.
- **Water** surface waves are only drawn: the ball meets a flat surface. Currents are modelled, but no course water
  has one yet (creeks will). The skip's restitution and retention are tuned
  for play.
- **Wind** has no gusts, and in flight its height is measured from the launch ground, not the terrain below the ball.
- **Not supported:** JSON ball profiles, surface zones and lie resolvers (use physical materials or tags), green grain
  and firmness.
- Packaged builds are only start-checked headless; ball flight in a rendered packaged game has not been reviewed.

## Plugin structure

```text
Source/OpenFairwayPhysics/
  Public/OpenFairway/            The core (Core module only)
    Units.h                        Unit factors
    Profiles.h                     Ball state, flight environment, flight, bounce and roll-out constants, surface settings
    Atmosphere.h                   Air density and viscosity
    FlightAerodynamics.h           Drag and lift (flight), and drag on the ground
    GolfPhysics.h                  Ball constants; flight, impact, ground and rest equations
    Surfaces.h                     The surface catalog and green speed
    BallProfile.h                  Ball profile, landing buckets, air conditions, per-shot parameters
    ShotStep.h                     Steps shared by the simulator and the actor
    ShotSimulator.h                Launch setup and the headless simulator
    WindProfile.h                  The log wind profile
    CupCapture.h                   Cup capture and lip-out
    Obstacles.h                    Obstacles, canopy and walls
  Private/OpenFairway/           Their implementation: Atmosphere, FlightAerodynamics, FlightStep, Impact, GroundRoll,
                                 Surfaces, BallProfile, ShotStep, ShotSimulator, WindProfile, CupCapture, Obstacles,
                                 the flight table (SpinRatioData.h), the measured drag (BallData.h) and CoreMath.h
  Public/OpenFairwayBall.h       The ball actor
  Public/OpenFairwayTypes.h      Blueprint types: surfaces, ball state, launch, cup, shot result
  Public/OpenFairwayPhysicalMaterial.h  Physical material that declares a surface
  Private/OpenFairwayBall*.cpp   The actor, split by concern (OpenFairwayBallInternal.h shares the frame conversion)
  Private/Tests/                 Automation tests; PhysicsTestUtils.h and ShotLibrary.h are their shared helpers
```

## References

- [ogolf-physics](https://github.com/digitalhand/ogolf-physics) (MIT, the maintainer's own project): the original
  impact, ground, rest, surface and cup-capture equations.
- A. R. Penner, [The physics of golf](https://doi.org/10.1088/0034-4885/66/2/202), *Reports on Progress in Physics*
  66 (2003), 131–171: flight, impact and rolling models, and the `2Rω/7` check.
- A. M. Nathan, [The Effect of Spin-Down on the Flight of a Baseball](https://baseball.physics.illinois.edu/spindown.pdf)
  (2008), section II, equation 5 and footnote 5: Smits and Smith's golf-ball spin decay and its SI coefficient `2e-5`,
  measured over Re 100k–250k.
- A. J. Smits and D. R. Smith, "A new aerodynamic model of a golf ball in flight," in *Science and Golf II* (1994),
  340–347, cited through Nathan: the spin-decay law and spin-dependent drag and lift.
- J. Lyu, J. Kensrud, L. Smith and others, "Aerodynamics of Golf Balls in Still Air," *Proceedings* 2(6), 238 (2018),
  [doi:10.3390/proceedings2060238](https://doi.org/10.3390/proceedings2060238), CC BY 4.0: drag and lift of a modern
  ball; the low-spin lift the flight fit started from.
- J. Lyu, J. Kensrud and L. Smith, "The reverse Magnus effect in golf balls," *Sports Engineering* 23, 7 (2020),
  [doi:10.1007/s12283-020-0318-1](https://doi.org/10.1007/s12283-020-0318-1), CC BY 4.0: drag of a modern ball against
  Reynolds number, the drag crisis in `BallData.h`.
- P. W. Bearman and J. K. Harvey, [Golf Ball Aerodynamics](https://doi.org/10.1017/S0001925900007617), *Aeronautical
  Quarterly* 27 (1976), 112–122: wind-tunnel lift and drag (background).
- Holmes (1991), as reviewed by Penner (above): the lip-entry capture speed of a rolling ball at the cup.
- World Meteorological Organization,
  [Guide to Meteorological Instruments and Methods of Observation (WMO-No. 8)](https://www.weather.gov/media/epz/mesonet/CWOP-WMO8.pdf),
  seventh edition (2008), Part I, Chapter 5: the 10 m standard wind height, and Davenport's terrain classes as adapted
  by Wieringa, whose "open" class has z0 = 0.03 m.
- NASA Glenn, [Viscosity](https://www.grc.nasa.gov/www/BGH/viscosity.html): Sutherland's law.
- W. Johnson and S. R. Reid, "Ricochet of spheres off water," *Journal of Mechanical Engineering Science* 17(2)
  (1975), 71–81: the critical ricochet angle of a sphere, `18° / √(ρ_sphere / ρ_water)`.

## License

MIT, as part of uopengolf. The equations ported from ogolf-physics come from the maintainer's own MIT project; see
[THIRD_PARTY_NOTICES.md](../../../THIRD_PARTY_NOTICES.md).
