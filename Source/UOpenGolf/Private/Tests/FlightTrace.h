// SPDX-License-Identifier: MIT
// Compares a shot hit in a map with the headless flight, which knows only flat ground. A real range falls or climbs, so
// the two land at different heights and carry different distances; where they come back down to the height they were hit
// from, they have flown the same air.
#pragma once
#if WITH_DEV_AUTOMATION_TESTS

#include "OpenFairwayBall.h"
#include "OpenFairway/GolfPhysics.h"
#include "OpenFairway/ShotSimulator.h"

namespace FlightTrace
{
    /** Where a shot first comes back down to its launch height, or meets the ground above it (core frame, from the start). */
    struct FReturn
    {
        bool bFound = false;
        FVector3f Position = FVector3f(0.0f, OpenFairway::GolfPhysics::Radius, 0.0f);

        void Add(const OpenFairway::FPhysicsTraceSample& Sample)
        {
            if (bFound)
                return;
            constexpr float LaunchHeight = OpenFairway::GolfPhysics::Radius;
            const FVector3f Now = Sample.State.Position;
            const bool bDown = Position.Y > LaunchHeight && Now.Y <= LaunchHeight;
            bFound = bDown || Sample.Phase == TEXT("ImpactIn");
            Position = bDown ? FMath::Lerp(Position, Now, (Position.Y - LaunchHeight) / (Position.Y - Now.Y)) : Now;
        }

        float DistanceYd() const { return FVector2f(Position.X, Position.Z).Size() * OpenFairway::YardsPerMeter; }
    };

    /** Records the ball's next shot into Return. Diagnostics only: the trace never drives the physics. */
    inline TSharedRef<FReturn> Follow(AOpenFairwayBall& Ball)
    {
        TSharedRef<FReturn> Return = MakeShared<FReturn>();
        Ball.DiagnosticTrace = [Return](const OpenFairway::FPhysicsTraceSample& Sample) { Return->Add(Sample); };
        return Return;
    }

    /**
     * The same launch over a plane of fairway, with the ball's own profile and air, as AOpenFairwayBall::PredictShot flies it.
     * GroundNormal (world) tilts the plane as the ground the ball is hit from: a launch skimming a tee that falls away flies
     * where it would run straight into level ground.
     */
    inline OpenFairway::FShotSimulationResult Predict(const AOpenFairwayBall& Ball, const FOpenFairwayLaunch& Launch, FReturn& OutReturn,
        const FVector& GroundNormal = FVector::UpVector)
    {
        OpenFairway::FAirConditions Air;
        Air.TemperatureF = Ball.TemperatureF;
        Air.AltitudeFt = Ball.AltitudeFt;
        Air.RelativeHumidity = Ball.RelativeHumidity;
        Air.PressurePa = Ball.PressurePa;
        Air.WindSpeedMph = Ball.WindSpeedMph;
        Air.WindFromDeg = Ball.WindFromDeg - Ball.AimYawDeg;
        OpenFairway::FBallPhysicsProfile Profile = Ball.Profile;
        Profile.GreenStimpFeet = OpenFairway::GreenSpeed::Clamp(Ball.GreenStimpFeet);
        OpenFairway::FShotSimulationOptions Options;
        Options.Trace = [&OutReturn](const OpenFairway::FPhysicsTraceSample& Sample) { OutReturn.Add(Sample); };
        // The headless frame looks along the aim, with Y up and Z to the right (world X, Z, Y).
        const FVector Along = FRotator(0.0, -Ball.AimYawDeg, 0.0).RotateVector(GroundNormal);
        return OpenFairway::ShotSimulator::Simulate(AOpenFairwayBall::ToLaunchData(Launch), OpenFairway::ESurface::Fairway, Profile, Air,
            OpenFairway::ShotSimulator::DefaultMaxTimeSeconds, FVector3f(Along.X, Along.Z, Along.Y), Options);
    }
} // namespace FlightTrace

#endif
