// SPDX-License-Identifier: MIT
// The water a basin holds (OpenGolfWaterFill): it fills the hole its outline starts in, edge where the level meets the
// ground, run on under the bank; it stops at the spill limit and says so; it leaves other hollows and islands alone; and
// where nothing is known of the ground the outline holds it, as before.
#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Reverse.h"
#include "Misc/AutomationTest.h"
#include "OpenFairway/Polygon.h"
#include "OpenGolfWaterFill.h"

namespace WaterFillTestDetail
{
    /** A round bowl centred on Middle: Depth deep in the middle, coming up through the level (0) at Radius. */
    double Bowl(const FVector2D& Point, const FVector2D& Middle, double Radius, double Depth)
    {
        return Depth * (FVector2D::DistSquared(Point, Middle) / (Radius * Radius) - 1.0);
    }

    TArray<FVector2D> Square(double Half, const FVector2D& Middle = FVector2D::ZeroVector)
    {
        return {Middle + FVector2D(-Half, -Half), Middle + FVector2D(Half, -Half), Middle + FVector2D(Half, Half), Middle + FVector2D(-Half, Half)};
    }

    FBox2D Bounds(const TArray<TArray<FVector2D>>& Edges)
    {
        FBox2D Box(ForceInit);
        for (const TArray<FVector2D>& Edge : Edges)
            for (const FVector2D& Point : Edge)
                Box += Point;
        return Box;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterFillTest, "UOpenGolf.Course.Water.Fill",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterFillTest::RunTest(const FString& Parameters)
{
    using namespace WaterFillTestDetail;
    using namespace OpenGolfWaterFill;

    // The tracer: a block of corners, a ring around a dry middle.
    {
        TArray<bool> Block;
        Block.SetNumZeroed(25);
        for (const int32 I : {6, 7, 11, 12})
            Block[I] = true;
        const TArray<TArray<FVector2D>> Loops = Trace(Block, FVector2D::ZeroVector, 1.0, 5, 5);
        if (TestEqual(TEXT("A block of corners has one edge"), Loops.Num(), 1))
            TestEqual(TEXT("Through the midpoints, anticlockwise (its area cut at the corners)"), OpenFairway::Polygon::SignedArea(Loops[0]), 3.5, 1e-9);
        TArray<bool> Ring;
        Ring.SetNumZeroed(25);
        for (int32 Row = 1; Row <= 3; ++Row)
            for (int32 Column = 1; Column <= 3; ++Column)
                Ring[Row * 5 + Column] = Row != 2 || Column != 2;
        TArray<double> Areas;
        for (const TArray<FVector2D>& Loop : Trace(Ring, FVector2D::ZeroVector, 1.0, 5, 5))
            Areas.Add(OpenFairway::Polygon::SignedArea(Loop));
        Areas.Sort();
        if (TestEqual(TEXT("A ring has an outer edge and a hole"), Areas.Num(), 2))
        {
            TestEqual(TEXT("The hole winds clockwise"), Areas[0], -0.5, 1e-9);
            TestEqual(TEXT("The outer edge anticlockwise"), Areas[1], 8.5, 1e-9);
        }
        TArray<FVector2D> Dense;
        for (int32 Side = 0; Side < 4; ++Side)
            for (int32 Step = 0; Step < 4; ++Step)
            {
                const FVector2D Corner = Square(2.0)[Side], Next = Square(2.0)[(Side + 1) % 4];
                Dense.Add(FMath::Lerp(Corner, Next, Step / 4.0));
            }
        TestEqual(TEXT("Simplifying a square drawn in 16 points leaves its corners"), Simplify(Dense, 0.1).Num(), 4);
        const TArray<bool> Inside = Rasterize(Square(1.5, FVector2D(2, 2)), FVector2D::ZeroVector, 1.0, 5, 5);
        int32 Count = 0;
        for (const bool bIn : Inside)
            Count += bIn;
        TestEqual(TEXT("Rasterizing a 3 by 3 square finds its 9 corners"), Count, 9);
    }

    // A bowl 10 m across with the outline drawn small in its middle: the water fills the whole bowl.
    {
        const FResult Fill = Flood(Square(300), 0.0, [](const FVector2D& P) -> TOptional<double> { return Bowl(P, FVector2D::ZeroVector, 1000, 100); });
        TestFalse(TEXT("A bowl holds its water"), Fill.bSpilled);
        if (TestEqual(TEXT("One body of water"), Fill.EdgesCm.Num(), 1))
        {
            double Nearest = TNumericLimits<double>::Max(), Furthest = 0;
            for (const FVector2D& Point : Fill.EdgesCm[0])
            {
                Nearest = FMath::Min(Nearest, Point.Size());
                Furthest = FMath::Max(Furthest, Point.Size());
            }
            // The waterline is at 10 m; the edge runs a metre on under the bank (up to 1.4 m on a diagonal) and the
            // trace is within half a cell.
            AddInfo(FString::Printf(TEXT("Bowl edge %.0f to %.0f cm from the middle, %d points."), Nearest, Furthest, Fill.EdgesCm[0].Num()));
            TestTrue(TEXT("It fills the bowl, well past the outline, to beyond its waterline"), Nearest > 1000.0);
            TestTrue(TEXT("And runs on no more than the skirt under the bank"), Furthest < 1000.0 + 141.5 + 25.0 + 15.0 + 10.0);
            TestTrue(TEXT("Anticlockwise"), OpenFairway::Polygon::SignedArea(Fill.EdgesCm[0]) > 0);
        }
        if (TestTrue(TEXT("The deepest ground is known"), Fill.LowestGroundCm.IsSet()))
            TestEqual(TEXT("It is the bowl's middle"), *Fill.LowestGroundCm, -100.0, 1.0);
    }

    // A channel below the level runs east out of a small bowl: the water follows it to the limit and spills.
    {
        FSettings Settings;
        Settings.SpillLimitCm = 500.0;
        const FResult Fill = Flood(Square(200), 0.0, [](const FVector2D& P) -> TOptional<double>
        {
            const double Ground = Bowl(P, FVector2D::ZeroVector, 400, 100);
            return P.X > 0 && FMath::Abs(P.Y) < 100 ? FMath::Min(Ground, -50.0) : Ground;
        }, Settings);
        TestTrue(TEXT("A low channel spills"), Fill.bSpilled);
        TestTrue(FString::Printf(TEXT("Out along the channel, past the limit (%.0f, %.0f)"), Fill.SpillAtCm.X, Fill.SpillAtCm.Y),
            Fill.SpillAtCm.X > 650.0 && FMath::Abs(Fill.SpillAtCm.Y) < 100.0);
        TestTrue(TEXT("The water stops at the limit"), Bounds(Fill.EdgesCm).Max.X < 200.0 + 500.0 + 150.0 + 50.0);
    }

    // Another hollow, not joined to the outline's: it stays dry.
    {
        const FResult Fill = Flood(Square(200), 0.0, [](const FVector2D& P) -> TOptional<double>
        {
            return FMath::Min3(Bowl(P, FVector2D::ZeroVector, 400, 100), Bowl(P, FVector2D(1500, 0), 300, 100), 100.0);
        });
        TestFalse(TEXT("The bowl alone holds water"), Fill.bSpilled);
        TestEqual(TEXT("One body of water"), Fill.EdgesCm.Num(), 1);
        TestTrue(TEXT("The other hollow stays dry"), Bounds(Fill.EdgesCm).Max.X < 700.0);
    }

    // An island in the middle: the edge goes round the outside only, and the surface runs on under the island.
    {
        const FResult Fill = Flood(Square(600), 0.0, [](const FVector2D& P) -> TOptional<double>
        {
            return Bowl(P, FVector2D::ZeroVector, 800, 100) + 300.0 * FMath::Exp(-P.SizeSquared() / (150.0 * 150.0));
        });
        if (TestEqual(TEXT("An island leaves one edge, no hole"), Fill.EdgesCm.Num(), 1))
            TestTrue(TEXT("The island is inside it"), OpenFairway::Polygon::Contains(Fill.EdgesCm[0], FVector2D::ZeroVector));
    }

    // Ground above the level everywhere: no water.
    {
        const FResult Fill = Flood(Square(500), 0.0, [](const FVector2D&) -> TOptional<double> { return 50.0; });
        TestEqual(TEXT("No hole, no water"), Fill.EdgesCm.Num(), 0);
        TestFalse(TEXT("And no spill"), Fill.bSpilled);
    }

    // Nothing known of the ground: the outline holds the water.
    {
        TArray<FVector2D> Clockwise = Square(500);
        Algo::Reverse(Clockwise);
        const FResult Fill = Flood(Clockwise, 0.0, [](const FVector2D&) -> TOptional<double> { return {}; });
        if (TestEqual(TEXT("Unknown ground: one edge"), Fill.EdgesCm.Num(), 1))
        {
            TestEqual(TEXT("The outline's own points"), Fill.EdgesCm[0].Num(), 4);
            TestEqual(TEXT("Wound anticlockwise"), OpenFairway::Polygon::SignedArea(Fill.EdgesCm[0]), 1.0e6, 1e-6);
        }
        TestFalse(TEXT("No ground under it is known"), Fill.LowestGroundCm.IsSet());
    }
    return true;
}

#endif
