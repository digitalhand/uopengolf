// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

/**
 * A terrain window's region outlines on a grid of square cells over its bounds (UOpenGolfTerrainDefinition::MakeWindow),
 * so a query reads the few edges near its point instead of every edge of every outline. An edge that reaches the bounds
 * is listed in every cell its own bounds cover; every edge whose height reaches the bounds is listed in each row it
 * spans. A distance search grows ring by ring round the point's cell until no unread cell can hold a nearer edge; a
 * crossing count reads only the point's row, as a ray towards +X meets only edges spanning its height.
 *
 * Answers are those of OpenFairway::Polygon's walks round the outlines, which measure the same edges with the same
 * functions: Contains exactly, and distances exactly below the point's distance to the edge of the bounds. Beyond
 * that, where only edges outside the bounds could be nearer, a distance comes back as that limit: at least it, as the
 * true one is, and no more. Points outside the bounds get the walks. Immutable once built, so any thread may read it.
 */
struct FOpenGolfRegionIndex
{
    /** Indexes Outlines over BoundsM (terrain metres). The outlines must outlive the index and stay unchanged. */
    FOpenGolfRegionIndex(TConstArrayView<const TArray<FVector2D>*> Outlines, const FBox2D& BoundsM);

    /** True when Outline is outline I as indexed: the same array, of the same size. */
    bool Covers(int32 I, const TArray<FVector2D>& Outline) const;
    /** OpenFairway::Polygon::DistanceToOutline of outline I, up to the point's distance to the edge of the bounds. */
    double DistanceTo(int32 I, const TArray<FVector2D>& Outline, FVector2D Point) const;
    /** OpenFairway::Polygon::Contains of outline I. */
    bool Contains(int32 I, const TArray<FVector2D>& Outline, FVector2D Point) const;
    /** OpenFairway::Polygon::DistanceFromOutline of outline I, up to the point's distance to the edge of the bounds. */
    double DistanceFrom(int32 I, const TArray<FVector2D>& Outline, FVector2D Point) const;

private:
    struct FOutline
    {
        const FVector2D* Data = nullptr;
        int32 Num = 0;
        /** The cells its edges reach, inclusive; empty (Low > High) without edges. */
        FIntPoint Low = FIntPoint(1, 1), High = FIntPoint(0, 0);
        /** Edge K runs from vertex K to the next. Cell C's edges: CellItems[CellStart[C] .. CellStart[C + 1]), C over Low..High. */
        TArray<int32> CellStart, CellItems;
        /** Row R's edges, R from Low.Y: RowItems[RowStart[R] .. RowStart[R + 1]). */
        TArray<int32> RowStart, RowItems;
    };

    bool InGrid(FVector2D Point) const;
    FIntPoint CellOf(FVector2D Point) const;
    /**
     * The least edge distance of outline I when it is below both Cap and the point's distance to the edge of the bounds;
     * otherwise the smaller of those two, which the true distance is at least.
     */
    double Nearest(const FOutline& Outline, FVector2D Point, double Cap) const;
    bool Inside(const FOutline& Outline, FVector2D Point) const;

    FBox2D Bounds;
    double Cell = 1.0;
    FIntPoint Size = FIntPoint::ZeroValue;
    TArray<FOutline> Outlines;
};
