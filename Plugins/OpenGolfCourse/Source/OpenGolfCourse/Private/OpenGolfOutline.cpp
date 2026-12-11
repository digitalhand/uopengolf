// SPDX-License-Identifier: MIT
#include "OpenGolfOutline.h"
#include "OpenFairway/Polygon.h"
#include "Components/SplineComponent.h"

namespace OpenGolfOutline
{
    TArray<FVector2D> SampleSpline(const USplineComponent& Spline, double ToleranceCm)
    {
        TArray<FVector> Line;
        TArray<FVector2D> Points;
        if (Spline.GetNumberOfSplinePoints() < 2 ||
            !Spline.ConvertSplineToPolyLine(ESplineCoordinateSpace::World, static_cast<float>(FMath::Square(FMath::Max(ToleranceCm, 0.1))), Line))
            return Points;
        for (const FVector& Point : Line)
            if (Points.IsEmpty() || !Points.Last().Equals(FVector2D(Point), 0.01))
                Points.Add(FVector2D(Point));
        if (Spline.IsClosedLoop() && Points.Num() > 1 && Points[0].Equals(Points.Last(), 0.01))
            Points.Pop();
        return Points;
    }

    double SignedArea(const TArray<FVector2D>& Outline)
    {
        return OpenFairway::Polygon::SignedArea(Outline);
    }

    bool IsSimple(const TArray<FVector2D>& Outline)
    {
        auto Cross = [](FVector2D A, FVector2D B) { return A.X * B.Y - A.Y * B.X; };
        const int32 Count = Outline.Num();
        for (int32 I = 0; I < Count; ++I)
        {
            const FVector2D A = Outline[I], B = Outline[(I + 1) % Count];
            // Adjacent edges share a corner; start two edges on, and stop short of the edge that closes onto this one.
            for (int32 J = I + 2; J < Count; ++J)
            {
                if (I == 0 && J == Count - 1)
                    continue;
                const FVector2D C = Outline[J], D = Outline[(J + 1) % Count];
                if (Cross(B - A, C - A) * Cross(B - A, D - A) < 0 && Cross(D - C, A - C) * Cross(D - C, B - C) < 0)
                    return false;
            }
        }
        return true;
    }

    TArray<FVector2D> Offset(const TArray<FVector2D>& Outline, double Distance, double MaxMitre)
    {
        const int32 Count = Outline.Num();
        if (Count < 3 || FMath::IsNearlyZero(Distance) || !FMath::IsFinite(Distance))
            return Outline;
        // Anticlockwise in plan, the inside is left of the direction of travel, so outward is to the right.
        const double Outward = SignedArea(Outline) >= 0 ? 1 : -1;
        auto EdgeNormal = [&](int32 From)
        {
            const FVector2D Along = (Outline[(From + 1) % Count] - Outline[From]).GetSafeNormal();
            return FVector2D(Along.Y, -Along.X) * Outward;
        };
        TArray<FVector2D> Moved;
        Moved.Reserve(Count);
        for (int32 I = 0; I < Count; ++I)
        {
            FVector2D Before = EdgeNormal((I + Count - 1) % Count), After = EdgeNormal(I);
            // A repeated point has no edge of its own: lean on its neighbour's.
            if (Before.IsNearlyZero()) Before = After;
            if (After.IsNearlyZero()) After = Before;
            FVector2D Mitre = (Before + After).GetSafeNormal();
            if (Mitre.IsNearlyZero())
                Mitre = After;
            const double Cosine = FVector2D::DotProduct(Mitre, After);
            const double Length = FMath::Min(Cosine > UE_SMALL_NUMBER ? 1.0 / Cosine : MaxMitre, MaxMitre);
            Moved.Add(Outline[I] + Mitre * Distance * Length);
        }
        return Moved;
    }
}
