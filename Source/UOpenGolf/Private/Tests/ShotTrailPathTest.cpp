// SPDX-License-Identifier: MIT
// The tracer's rounding on its own, without a world: bounces, obstacle reversals and recovery spikes come out round,
// flight arcs keep their shape, and the per-frame tail update matches a full recompute.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Algo/Reverse.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "ShotTrailPath.h"

namespace ShotTrailPathTestDetail
{
    constexpr double SpacingCm = 25.0;
    constexpr double BallRadiusCm = 4.267 / 2;
    constexpr int32 Passes = 8;
    constexpr float TurnLimitDeg = 10.0f;

    /** Points every SpacingCm from Start along Direction (degrees above the +X axis, in the XZ plane), Start excluded. */
    void AppendLine(TArray<FVector>& Path, const FVector& Start, double DirectionDeg, int32 Count)
    {
        const double Radians = FMath::DegreesToRadians(DirectionDeg);
        const FVector Step = FVector(FMath::Cos(Radians), 0, FMath::Sin(Radians)) * SpacingCm;
        for (int32 Index = 1; Index <= Count; ++Index)
            Path.Add(Start + Step * Index);
    }

    /** A bounce: down at 40 degrees onto ground whose contact puts the ball centre at BallRadiusCm, up again at 30 degrees. */
    TArray<FVector> Bounce(int32 After = 20)
    {
        const FVector Contact(0, 0, BallRadiusCm);
        TArray<FVector> Path;
        AppendLine(Path, Contact, 140, 20);
        Algo::Reverse(Path);
        Path.Add(Contact);
        AppendLine(Path, Contact, 30, After);
        return Path;
    }

    /** A line drive that comes back off an obstacle, turning through TurnDeg. */
    TArray<FVector> Reversal(double TurnDeg)
    {
        TArray<FVector> Path{FVector(0, 0, 100)};
        AppendLine(Path, Path[0], 0, 20);
        AppendLine(Path, Path.Last(), TurnDeg, 20);
        return Path;
    }

    TArray<FVector> Rounded(const TArray<FVector>& Samples)
    {
        return ShotTrailPath::RoundCorners(ShotTrailPath::Smooth(Samples, Passes), TurnLimitDeg);
    }

    double MinZ(const TArray<FVector>& Path)
    {
        double Lowest = TNumericLimits<double>::Max();
        for (const FVector& Point : Path)
            Lowest = FMath::Min(Lowest, Point.Z);
        return Lowest;
    }

    double MaxDistance(const TArray<FVector>& A, const TArray<FVector>& B)
    {
        double Farthest = 0;
        for (int32 Index = 0; Index < FMath::Min(A.Num(), B.Num()); ++Index)
            Farthest = FMath::Max(Farthest, FVector::Dist(A[Index], B[Index]));
        return Farthest;
    }
} // namespace ShotTrailPathTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotTrailRoundingTest, "UOpenGolf.Trail.Rounding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FShotTrailRoundingTest::RunTest(const FString&)
{
    using namespace ShotTrailPathTestDetail;

    // Too short to round: passed through unchanged.
    for (int32 Count = 0; Count <= 2; ++Count)
    {
        TArray<FVector> Short;
        for (int32 Index = 0; Index < Count; ++Index)
            Short.Add(FVector(Index * 10.0, Index * 3.0, 0));
        TestEqual(FString::Printf(TEXT("%d points smooth to themselves"), Count), ShotTrailPath::Smooth(Short, Passes), Short);
        TestEqual(FString::Printf(TEXT("%d points round to themselves"), Count), ShotTrailPath::RoundCorners(Short, TurnLimitDeg), Short);
    }

    // A bounce is a sharp V in the samples and a rounded dip in the tracer, never below the ball at contact.
    const TArray<FVector> V = Bounce();
    TestTrue(TEXT("The bounce samples turn sharply"), ShotTrailPath::MaxTurnDeg(V) > 60.0f);
    const TArray<FVector> RoundV = Rounded(V);
    AddInfo(FString::Printf(TEXT("Bounce: %d samples, %d shown, sharpest turn %.2f deg, lowest point %.2f cm above contact."),
        V.Num(), RoundV.Num(), ShotTrailPath::MaxTurnDeg(RoundV), MinZ(RoundV) - BallRadiusCm));
    TestTrue(TEXT("The bounce is rounded"), ShotTrailPath::MaxTurnDeg(RoundV) <= TurnLimitDeg + 0.01f);
    TestTrue(TEXT("The rounded bounce stays above the contact"), MinZ(RoundV) >= BallRadiusCm - 0.001);
    TestEqual(TEXT("The tracer starts where the ball did"), RoundV[0], V[0]);
    TestEqual(TEXT("The tracer ends at the ball"), RoundV.Last(), V.Last());

    // Right after a bounce the corner is a few samples behind the ball; it is round there as well.
    const TArray<FVector> Fresh = Rounded(Bounce(2));
    TestTrue(TEXT("A bounce just behind the ball is rounded"), ShotTrailPath::MaxTurnDeg(Fresh) <= TurnLimitDeg + 0.01f);
    TestEqual(TEXT("A fresh bounce still ends at the ball"), Fresh.Last(), Bounce(2).Last());

    // Obstacles turn the ball back on itself; the turn is spread round a hairpin.
    for (const double Turn : {120.0, 170.0, 180.0})
    {
        const TArray<FVector> Back = Rounded(Reversal(Turn));
        TestTrue(FString::Printf(TEXT("A %.0f degree deflection is rounded (%.2f deg)"), Turn, ShotTrailPath::MaxTurnDeg(Back)),
            ShotTrailPath::MaxTurnDeg(Back) <= TurnLimitDeg + 0.01f);
    }

    // A flight arc keeps its shape: a 100 m radius apex sampled every 50 cm moves by well under a centimetre.
    TArray<FVector> Arc;
    for (double X = -50.0; X <= 50.0; X += 0.5)
        Arc.Add(FVector(X, 0, 30.0 - X * X / 200.0) * 100.0);
    const TArray<FVector> RoundArc = Rounded(Arc);
    TestEqual(TEXT("A smooth arc needs no extra corner points"), RoundArc.Num(), Arc.Num());
    TestTrue(FString::Printf(TEXT("A flight arc keeps its shape (%.3f cm)"), MaxDistance(Arc, RoundArc)), MaxDistance(Arc, RoundArc) < 1.0);

    // A recovery snap that pops one sample 10 cm up shrinks to a small bump.
    TArray<FVector> Line;
    for (int32 Index = 0; Index <= 40; ++Index)
        Line.Add(FVector(Index * SpacingCm, 0, 0));
    Line[20].Z = 10.0;
    const TArray<FVector> RoundLine = Rounded(Line);
    double Highest = 0;
    for (const FVector& Point : RoundLine)
        Highest = FMath::Max(Highest, Point.Z);
    TestTrue(FString::Printf(TEXT("A 10 cm spike shrinks below 2.5 cm (%.2f cm)"), Highest), Highest < 2.5);
    TestTrue(TEXT("Rounding a spike never dips below the line"), MinZ(RoundLine) > -1e-6);

    // The per-frame update recomputes only the end of the path, and agrees with a full recompute.
    FRandomStream Random(20261130);
    TArray<FVector> Samples{FVector::ZeroVector};
    TArray<FVector> Tail = ShotTrailPath::Smooth(Samples, Passes);
    double WorstTail = 0;
    for (int32 Frame = 0; Frame < 400; ++Frame)
    {
        const int32 OldNum = Samples.Num();
        const FVector Step = FVector(SpacingCm, Random.FRandRange(-8, 8), Random.FRandRange(-12, 12));
        int32 FirstChanged = OldNum;
        if (Frame % 3 == 2 && OldNum > 1)
        {
            // The live head moves without a new sample.
            Samples.Last() += Step * 0.3;
            FirstChanged = OldNum - 1;
        }
        else if (Frame % 50 == 49 && OldNum > 2)
        {
            // The head is dropped when the ball is back on the last sample.
            Samples.Pop();
            FirstChanged = Samples.Num();
        }
        else
        {
            Samples.Add(Samples.Last() + Step);
        }
        ShotTrailPath::SmoothTail(Samples, FirstChanged, Passes, Tail);
        const TArray<FVector> Full = ShotTrailPath::Smooth(Samples, Passes);
        if (!TestEqual(TEXT("The tail update keeps one point per sample"), Tail.Num(), Full.Num()))
            break;
        WorstTail = FMath::Max(WorstTail, MaxDistance(Tail, Full));
    }
    TestTrue(FString::Printf(TEXT("The tail update matches a full recompute (%.6f cm)"), WorstTail), WorstTail < 1e-3);
    return true;
}
#endif
