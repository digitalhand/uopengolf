// SPDX-License-Identifier: MIT
// Plan-view outline helpers shared by the spline actors (surface boundaries, water bodies) and the terrain builders.
// Point-in-polygon and distance tests live in OpenFairway::Polygon, which the physics core shares.
#pragma once

#include "CoreMinimal.h"

class USplineComponent;

namespace OpenGolfOutline
{
    /**
     * The spline as a plan-view polygon in world centimetres: its points and, between them, enough of the curve to stay
     * within ToleranceCm of it. A closed loop's repeated end point is dropped.
     */
    OPENGOLFCOURSE_API TArray<FVector2D> SampleSpline(const USplineComponent& Spline, double ToleranceCm = 5.0);

    /** Signed area, positive anticlockwise in plan (OpenFairway::Polygon::SignedArea). */
    OPENGOLFCOURSE_API double SignedArea(const TArray<FVector2D>& Outline);

    /** No two edges of the closed outline cross (edges that only share a corner do not count). */
    OPENGOLFCOURSE_API bool IsSimple(const TArray<FVector2D>& Outline);

    /**
     * Every point moved Distance out of the outline (in, when negative), square to its edges, so each edge stays
     * parallel to the original. A sharp corner's mitre is held to MaxMitre times Distance, so it cannot spike.
     */
    OPENGOLFCOURSE_API TArray<FVector2D> Offset(const TArray<FVector2D>& Outline, double Distance, double MaxMitre = 3.0);
}
