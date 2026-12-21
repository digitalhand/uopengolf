// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

struct FOpenGolfWaterBed;

/**
 * The finer ground a water bed's edge needs where it has a cut (FOpenGolfWaterBed::LipWidthM) or a natural bank's face:
 * rows of points along the bank and a fine grid over the band either side of it, so the ground builders draw the bank as
 * carved. Training's boundary ground (OpenGolfTerrainBoundaries) and a course's squares (OpenGolfTerrainTiles) both
 * sample banks this way, with the spacings in OpenGolfTerrainBoundaries.h.
 */
namespace OpenGolfWaterBanks
{
    /** The bed's edge needs ground finer than open rough. */
    OPENGOLFCOURSEEDITOR_API bool NeedsFineGround(const FOpenGolfWaterBed& Bed);

    /** How far outside the outline the fine ground reaches: the band, or a natural bank's face or graded slope when wider. */
    OPENGOLFCOURSEEDITOR_API double OutsideM(const FOpenGolfWaterBed& Bed);

    /** How far inside the outline the bank rows reach: the cut's foot, or the face's. */
    OPENGOLFCOURSEEDITOR_API double RowsInsideM(const FOpenGolfWaterBed& Bed);

    /** How far inside the outline the fine ground reaches: past the rows, by the band or down to the bed. */
    OPENGOLFCOURSEEDITOR_API double InsideM(const FOpenGolfWaterBed& Bed);

    /** Plan bounds of the fine ground (terrain metres). */
    OPENGOLFCOURSEEDITOR_API FBox2D Bounds(const FOpenGolfWaterBed& Bed);

    /** PointM lies in the bed's fine ground, where open ground leaves its own points out. */
    OPENGOLFCOURSEEDITOR_API bool InBand(const FOpenGolfWaterBed& Bed, FVector2D PointM);

    /**
     * The bank's rows: closed lines offset from the outline across a natural bank's face, from its foot to its reach,
     * every FaceRowSpacingM, or across a cut. The same bed always gives the same rows, to the bit.
     */
    OPENGOLFCOURSEEDITOR_API TArray<TArray<FVector2D>> Rows(const FOpenGolfWaterBed& Bed);

    /**
     * Visits the fine ground's points inside AreaM: every ShoreRowSpacingM along each row, then the grid (ShoreGridM,
     * on a grid fixed in terrain metres) over the band, clear of the rows. Always in the same order.
     */
    OPENGOLFCOURSEEDITOR_API void ForEachPoint(const FOpenGolfWaterBed& Bed, const FBox2D& AreaM, TFunctionRef<void(FVector2D)> Visit);
}
