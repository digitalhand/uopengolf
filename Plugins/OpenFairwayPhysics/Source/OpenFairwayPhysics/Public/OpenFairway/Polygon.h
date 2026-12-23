// SPDX-License-Identifier: MIT
// Plan-view polygon tests shared by the physics core (water volumes) and the course kit (terrain regions, lakes,
// penalty areas). An outline is a closed loop of points, either winding, in any one unit; distances come back in it.
#pragma once

#include "CoreMinimal.h"

namespace OpenFairway::Polygon
{
    /** Within this of an outline's edge, a point counts as on it, and so inside (Contains, DistanceFromOutline). */
    inline constexpr double OnEdge = 0.00001;

    /** Shortest distance from Point to the edge from A to B: DistanceToOutline is the least over an outline's edges. */
    OPENFAIRWAYPHYSICS_API double EdgeDistance(FVector2D A, FVector2D B, FVector2D Point);

    /** True when the edge from A to B crosses the ray from Point towards +X: Contains counts these, even-odd. */
    OPENFAIRWAYPHYSICS_API bool Crosses(FVector2D A, FVector2D B, FVector2D Point);

    /** Shortest distance from Point to the outline's edge, inside or out. */
    OPENFAIRWAYPHYSICS_API double DistanceToOutline(const TArray<FVector2D>& Outline, FVector2D Point);

    /** True inside the outline or on its edge. An outline of fewer than three points contains nothing. */
    OPENFAIRWAYPHYSICS_API bool Contains(const TArray<FVector2D>& Outline, FVector2D Point);

    /** 0 when Point is inside Outline or on its edge, else its distance to the edge: Contains and DistanceToOutline in one pass. */
    OPENFAIRWAYPHYSICS_API double DistanceFromOutline(const TArray<FVector2D>& Outline, FVector2D Point);

    /** Enclosed area by the shoelace formula: positive when the outline winds anticlockwise in plan (X right, Y up), negative clockwise. */
    OPENFAIRWAYPHYSICS_API double SignedArea(const TArray<FVector2D>& Outline);
}
