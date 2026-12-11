// SPDX-License-Identifier: MIT
// The water a basin holds: everything below a level that the drawn outline reaches without climbing out of the hole.
#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

namespace OpenGolfWaterFill
{
    struct FSettings
    {
        /** How far past the drawn outline the water may run before the fill stops and calls it a spill. */
        double SpillLimitCm = 1000.0;
        /** Grid spacing the ground is sampled at; coarsened for a large lake so it stays within MaxSamples. */
        double CellCm = 50.0;
        /** How far the water's edge is pushed under the bank, so the shore is where the ground meets the surface. */
        double SkirtCm = 100.0;
        int64 MaxSamples = 250000;
    };

    struct FResult
    {
        /**
         * Each body of water's edge in plan (world cm, anticlockwise), SkirtCm under the bank. Islands are not cut out:
         * they stand above the level and hide the surface, and the ball cannot be under the level on them.
         */
        TArray<TArray<FVector2D>> EdgesCm;
        /** The water ran out to the spill limit: somewhere the bank is lower than the level. */
        bool bSpilled = false;
        /** Where it first did. */
        FVector2D SpillAtCm = FVector2D::ZeroVector;
        /** Lowest ground found under the water; unset when no ground under it was known. */
        TOptional<double> LowestGroundCm;
        /** The spacing the ground was sampled at. */
        double CellCm = 0.0;
    };

    /** The ground's height (world cm) at a plan point, or unset where nothing is known. */
    using FGround = TFunctionRef<TOptional<double>(const FVector2D& PointCm)>;

    /**
     * Floods the ground below LevelCm, starting inside SeedOutlineCm and spreading through every connected point below
     * the level, at most Settings.SpillLimitCm past the outline. Where no ground is known the water keeps to the outline;
     * where none is known at all, the outline is the edge.
     */
    OPENGOLFCOURSE_API FResult Flood(const TArray<FVector2D>& SeedOutlineCm, double LevelCm, FGround GroundCm, const FSettings& Settings = FSettings());

    /** Each grid corner inside Outline: row by row from Origin, Columns wide, Rows high, Spacing apart. */
    OPENGOLFCOURSE_API TArray<bool> Rasterize(const TArray<FVector2D>& Outline, const FVector2D& Origin, double Spacing, int32 Columns, int32 Rows);

    /**
     * The edges of a mask of grid corners (row by row, Columns wide), traced through the midpoints between inside and
     * outside corners. Outer edges wind anticlockwise, holes clockwise. Corners on the grid's rim must be outside.
     */
    OPENGOLFCOURSE_API TArray<TArray<FVector2D>> Trace(const TArray<bool>& Mask, const FVector2D& Origin, double Spacing, int32 Columns, int32 Rows);

    /** Drops points of a closed loop that lie within ToleranceCm of the line kept through them (Douglas-Peucker). */
    OPENGOLFCOURSE_API TArray<FVector2D> Simplify(const TArray<FVector2D>& Loop, double ToleranceCm);
}
