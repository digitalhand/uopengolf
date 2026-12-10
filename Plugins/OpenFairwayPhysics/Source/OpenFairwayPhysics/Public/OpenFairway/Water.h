// SPDX-License-Identifier: MIT
// A golf ball meeting still water: whether it skips off the surface, and how it slows and sinks once under. Core frame
// (Y up), SI units; the water surface is level, its normal +Y. Where a move meets the water is the registry's question
// (UOpenFairwayWaterSubsystem::FindEntry), since only it knows the outlines.
//
// The skip rule is Johnson & Reid's empirical sphere ricochet limit, critical angle 18 deg / sqrt(rho_ball / rho_water),
// about 17 deg for a golf ball: steeper entries plunge. In the water the ball feels quadratic drag, its weight less its
// buoyancy, and the added mass of the water it pushes, so it slows within about a metre and sinks at about 0.4 m/s.
// Every force follows how deep the ball is in: buoyancy and added mass the submerged cap's volume, drag the submerged
// part of its cross-section, so they grow smoothly from nothing as it goes in. Drag acts on the ball's speed through the
// water, so a current carries it. The skip restitution and speed retention are tuned for play, not measured.
#pragma once

#include "CoreMinimal.h"
#include "OpenFairway/Profiles.h"

namespace OpenFairway::Water
{
    /** The water a ball meets. Defaults describe a fresh-water pond. */
    struct FWaterParams
    {
        float DensityKgM3 = 1000.0f;
        /** Drag coefficient of the ball moving through the water (a sphere below the drag crisis). */
        float DragCoefficient = 0.45f;
        /** Spin lost per second under water, as an exponential rate (1/s). */
        float SpinDecayPerS = 8.0f;
        /** Slowest entry (m/s) that can skip, however flat. */
        float SkipMinSpeedMps = 15.0f;
        /** Share of the downward speed a skip returns upward. */
        float SkipRestitution = 0.45f;
        /** Share of the along-surface speed and of the spin a skip keeps. */
        float SkipSpeedRetention = 0.75f;
        /** Longest a ball sinks (s) before it counts as at rest, when no bed stops it sooner. */
        float MaxSubmergedS = 4.0f;
    };

    /** Golf ball density (kg/m^3) from GolfPhysics::Mass and Radius, about 1130. */
    OPENFAIRWAYPHYSICS_API float BallDensity();

    /** Steepest entry, in degrees below the surface, that can skip: 18 / sqrt(BallDensity / water density). */
    OPENFAIRWAYPHYSICS_API float CriticalSkipAngleDeg(const FWaterParams& Params = FWaterParams());

    /** Entry angle (degrees below the surface) of a ball moving with Velocity; 0 when it is not descending. */
    OPENFAIRWAYPHYSICS_API float EntryAngleDeg(const FVector3f& Velocity);

    /** A ball reaching the surface with Velocity and Spin skips when this returns its new velocity and spin. */
    OPENFAIRWAYPHYSICS_API TOptional<FBallState> Skip(const FBallState& AtSurface, const FWaterParams& Params = FWaterParams());

    /** Sinking speed (m/s) a submerged ball settles to: its weight less buoyancy against drag. */
    OPENFAIRWAYPHYSICS_API float TerminalSinkSpeed(const FWaterParams& Params = FWaterParams());

    /** The ball's whole diameter (m): how deep its lowest point is when it is just under. */
    OPENFAIRWAYPHYSICS_API float FullImmersion();

    /**
     * Volume (m^3) of the ball below the surface when its lowest point is ImmersionM under it: the spherical cap
     * pi h^2 (3r - h) / 3, from 0 dry to the whole ball at 2r.
     */
    OPENFAIRWAYPHYSICS_API float SubmergedVolume(float ImmersionM);

    /**
     * Cross-section (m^2) of the ball below the surface at ImmersionM: the circular segment r^2 acos((r - h) / r) -
     * (r - h) sqrt(2rh - h^2), from 0 dry to pi r^2 at 2r. Drag acts on it.
     */
    OPENFAIRWAYPHYSICS_API float SubmergedArea(float ImmersionM);

    /**
     * One step of a ball in the water, its lowest point ImmersionM under the surface (the whole ball by default): weight
     * less buoyancy on the ball and the water it carries along, then quadratic drag on its speed through water moving at
     * FlowMps, solved exactly over the step (stable at any entry speed), and spin decay. Position advances with the move.
     */
    OPENFAIRWAYPHYSICS_API FBallState StepSubmerged(const FBallState& State, float Dt, const FWaterParams& Params = FWaterParams(),
        float ImmersionM = -1.0f, const FVector3f& FlowMps = FVector3f::ZeroVector);

    /**
     * A ball rolling on ground under shallow water, its lowest point ImmersionM under the surface: the ground step has
     * moved it; this adds the water's drag on its submerged part (against its speed through water moving at FlowMps) and
     * the buoyancy that eases it down a slope of normal FloorNormal, and takes the water's share of its spin. Returns its
     * new velocity and spin.
     */
    OPENFAIRWAYPHYSICS_API FBallState Wade(const FBallState& State, const FVector3f& FloorNormal, float ImmersionM, float Dt,
        const FWaterParams& Params = FWaterParams(), const FVector3f& FlowMps = FVector3f::ZeroVector);
}
