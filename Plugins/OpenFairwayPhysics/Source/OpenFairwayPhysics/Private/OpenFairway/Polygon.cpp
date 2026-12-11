// SPDX-License-Identifier: MIT
#include "OpenFairway/Polygon.h"

namespace OpenFairway::Polygon
{
    namespace
    {
        double EdgeDistance(FVector2D A, FVector2D B, FVector2D Point)
        {
            const FVector2D Edge = B - A;
            const double T = Edge.SizeSquared() > UE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Point - A, Edge) / Edge.SizeSquared(), 0.0, 1.0) : 0;
            return (Point - A - Edge * T).Size();
        }

        /** The even-odd crossing test for the edge from A to B. */
        bool Crosses(FVector2D A, FVector2D B, FVector2D Point)
        {
            return (A.Y > Point.Y) != (B.Y > Point.Y) && Point.X < (B.X - A.X) * (Point.Y - A.Y) / (B.Y - A.Y) + A.X;
        }

        constexpr double OnEdge = 0.00001;
    }

    double DistanceToOutline(const TArray<FVector2D>& Outline, FVector2D Point)
    {
        double Distance = TNumericLimits<double>::Max();
        for (int32 I = 0; I < Outline.Num(); ++I)
            Distance = FMath::Min(Distance, EdgeDistance(Outline[I], Outline[(I + 1) % Outline.Num()], Point));
        return Distance;
    }

    bool Contains(const TArray<FVector2D>& Outline, FVector2D Point)
    {
        if (Outline.Num() < 3)
            return false;
        if (DistanceToOutline(Outline, Point) < OnEdge)
            return true;
        bool bInside = false;
        for (int32 I = 0, J = Outline.Num() - 1; I < Outline.Num(); J = I++)
            if (Crosses(Outline[I], Outline[J], Point))
                bInside = !bInside;
        return bInside;
    }

    double DistanceFromOutline(const TArray<FVector2D>& Outline, FVector2D Point)
    {
        // The same edge distance as DistanceToOutline and the same crossing test as Contains, in one walk round the outline.
        double Distance = TNumericLimits<double>::Max();
        bool bInside = false;
        for (int32 I = 0, J = Outline.Num() - 1; I < Outline.Num(); J = I++)
        {
            Distance = FMath::Min(Distance, EdgeDistance(Outline[I], Outline[(I + 1) % Outline.Num()], Point));
            if (Crosses(Outline[I], Outline[J], Point))
                bInside = !bInside;
        }
        return Outline.Num() >= 3 && (Distance < OnEdge || bInside) ? 0.0 : Distance;
    }

    double SignedArea(const TArray<FVector2D>& Outline)
    {
        double Twice = 0;
        for (int32 I = 0; I < Outline.Num(); ++I)
        {
            const FVector2D A = Outline[I], B = Outline[(I + 1) % Outline.Num()];
            Twice += A.X * B.Y - B.X * A.Y;
        }
        return Twice * 0.5;
    }
}
