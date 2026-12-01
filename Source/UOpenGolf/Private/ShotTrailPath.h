// SPDX-License-Identifier: MIT
#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Math/Vector.h"

/**
 * Rounds the shot tracer's path. The ball's samples turn sharply wherever it touches something: a bounce, a hop in the
 * rollout, a deflection off a trunk, a snap back out of the ground. The tracer shows them as smooth curves instead.
 *
 * Smoothing averages each sample with its neighbours, so jitter and single-sample spikes flatten while a flight arc
 * keeps its shape. Corner rounding then splits whatever still turns sharply. Every point shown is a mix of nearby
 * samples, so a rounded bounce never dips below its contact and a rounded deflection never passes through what it hit.
 * The first point (where the ball started) and the last (the ball now) never move.
 */
namespace ShotTrailPath
{
    /** Upper bound on smoothing passes: each costs a pass over the samples the update touches. */
    constexpr int32 MaxPasses = 32;
    /** Each corner split halves its turn, so five bring even a full reversal under 6 degrees. */
    constexpr int32 DefaultCornerIterations = 5;

    /** Samples after Passes neighbour-averaging passes (1/4, 1/2, 1/4), ends pinned. Fewer than three pass through. */
    TArray<FVector> Smooth(TConstArrayView<FVector> Samples, int32 Passes);

    /**
     * Brings InOutSmoothed, which was Smooth() of an earlier version of Samples, up to date when only Samples[FirstChanged]
     * onwards differ (appended, moved or removed). Only the end of the path is recomputed, so a frame's update costs
     * about Passes squared, not Passes times the path length.
     */
    void SmoothTail(TConstArrayView<FVector> Samples, int32 FirstChanged, int32 Passes, TArray<FVector>& InOutSmoothed);

    /**
     * Path with each corner that turns more than TurnLimitDeg cut into two points a quarter of its shorter side away,
     * halving its turn, repeated up to Iterations times. Straight runs keep their points.
     */
    TArray<FVector> RoundCorners(TConstArrayView<FVector> Path, float TurnLimitDeg, int32 Iterations = DefaultCornerIterations);

    /** The sharpest turn, in degrees, between consecutive segments. A point next to a zero-length segment has none. */
    float MaxTurnDeg(TConstArrayView<FVector> Path);
} // namespace ShotTrailPath
