// SPDX-License-Identifier: MIT
#include "ShotTrailPath.h"

namespace ShotTrailPath
{
namespace
{
    /** Below this length (cm) a segment has no direction, so neither end of it turns. */
    constexpr double MinSegmentCm = 1e-3;

    /** The window a frame's update smooths: the changed end and the samples it reads, rarely more than this. */
    using FWindow = TArray<FVector, TInlineAllocator<4 * MaxPasses + 8>>;

    /** Passes neighbour-averaging passes over Points in place, both ends pinned. */
    void SmoothInPlace(FWindow& Points, int32 Passes)
    {
        const int32 Num = Points.Num();
        if (Num < 3)
            return;
        for (int32 Pass = 0; Pass < Passes; ++Pass)
        {
            // Each point reads its left neighbour from before this pass, kept in Previous.
            FVector Previous = Points[0];
            for (int32 Index = 1; Index < Num - 1; ++Index)
            {
                const FVector Current = Points[Index];
                Points[Index] = 0.25 * (Previous + Points[Index + 1]) + 0.5 * Current;
                Previous = Current;
            }
        }
    }

    /** Whether the path turns more than the limit at Corner, whose cosine is CosLimit. */
    bool IsSharp(const FVector& Before, const FVector& Corner, const FVector& After, double CosLimit)
    {
        const FVector In = Corner - Before;
        const FVector Out = After - Corner;
        const double InLength = In.Size();
        const double OutLength = Out.Size();
        return InLength >= MinSegmentCm && OutLength >= MinSegmentCm && FVector::DotProduct(In, Out) < CosLimit * InLength * OutLength;
    }
} // namespace

TArray<FVector> Smooth(TConstArrayView<FVector> Samples, int32 Passes)
{
    TArray<FVector> Smoothed;
    SmoothTail(Samples, 0, Passes, Smoothed);
    return Smoothed;
}

void SmoothTail(TConstArrayView<FVector> Samples, int32 FirstChanged, int32 Passes, TArray<FVector>& InOutSmoothed)
{
    const int32 Num = Samples.Num();
    Passes = FMath::Clamp(Passes, 0, MaxPasses);
    // The old and the new last point are pinned ends rather than averages, so a change of length reaches back to them.
    const int32 Dirty = FMath::Max(0, FMath::Min3(FirstChanged, InOutSmoothed.Num() - 1, Num - 1));
    // After Passes passes a point has read the samples Passes either side of it. The window's own first point stays
    // pinned, which is wrong unless it is the path's start, and that error spreads one point per pass: the window
    // starts Passes before the first point to recompute, so the error stops just short of it.
    const int32 FirstOutput = FMath::Max(0, Dirty - Passes);
    const int32 WindowStart = FMath::Max(0, FirstOutput - Passes);
    FWindow Window(Samples.Slice(WindowStart, Num - WindowStart));
    SmoothInPlace(Window, Passes);
    InOutSmoothed.SetNum(Num, EAllowShrinking::No);
    for (int32 Index = FirstOutput; Index < Num; ++Index)
        InOutSmoothed[Index] = Window[Index - WindowStart];
}

TArray<FVector> RoundCorners(TConstArrayView<FVector> Path, float TurnLimitDeg, int32 Iterations)
{
    TArray<FVector> Current(Path);
    const double CosLimit = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp<double>(TurnLimitDeg, 0.1, 179.0)));
    for (int32 Iteration = 0; Iteration < Iterations && Current.Num() >= 3; ++Iteration)
    {
        TArray<FVector> Next;
        bool bCut = false;
        for (int32 Index = 1; Index < Current.Num() - 1; ++Index)
        {
            const FVector& Corner = Current[Index];
            const bool bSharp = IsSharp(Current[Index - 1], Corner, Current[Index + 1], CosLimit);
            if (bSharp && !bCut)
            {
                // The first sharp corner: copy what came before it once, and only on paths that need cutting.
                Next.Reserve(Current.Num() + 16);
                Next.Append(Current.GetData(), Index);
                bCut = true;
            }
            if (!bCut)
                continue;
            if (!bSharp)
            {
                Next.Add(Corner);
                continue;
            }
            // Equal cuts along both sides make the new middle segment bisect the corner, so each new point turns half.
            const FVector In = Corner - Current[Index - 1];
            const FVector Out = Current[Index + 1] - Corner;
            const double Cut = 0.25 * FMath::Min(In.Size(), Out.Size());
            Next.Add(Corner - In.GetUnsafeNormal() * Cut);
            Next.Add(Corner + Out.GetUnsafeNormal() * Cut);
        }
        if (!bCut)
            break;
        Next.Add(Current.Last());
        Current = MoveTemp(Next);
    }
    return Current;
}

float MaxTurnDeg(TConstArrayView<FVector> Path)
{
    double Sharpest = 0;
    for (int32 Index = 1; Index + 1 < Path.Num(); ++Index)
    {
        const FVector In = Path[Index] - Path[Index - 1];
        const FVector Out = Path[Index + 1] - Path[Index];
        if (In.Size() < MinSegmentCm || Out.Size() < MinSegmentCm)
            continue;
        Sharpest = FMath::Max(Sharpest, FMath::RadiansToDegrees(FMath::Atan2(FVector::CrossProduct(In, Out).Size(), FVector::DotProduct(In, Out))));
    }
    return static_cast<float>(Sharpest);
}
} // namespace ShotTrailPath
