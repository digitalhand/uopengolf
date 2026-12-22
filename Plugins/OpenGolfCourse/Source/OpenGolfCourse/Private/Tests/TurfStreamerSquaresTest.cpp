// SPDX-License-Identifier: MIT
// Which squares the turf streamer places, and in what order: near the camera and ball first, the current hole's before
// others, then the rest of the hole, then round the next hole's tee once this one is holed; and which it keeps.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTurfStreamer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTurfStreamerSquaresTest, "UOpenGolf.Course.TurfStreamer.Squares",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FTurfStreamerSquaresTest::RunTest(const FString&)
{
    constexpr double S = UOpenGolfTerrainDefinition::SquareM;
    const FBox2D Course(FVector2D(0, 0), FVector2D(10 * S, 10 * S));
    const TArray<FVector2D> Focus = {FVector2D(100, 100)};
    // The hole runs east from beside the focus.
    const TArray<FVector2D> Path = {FVector2D(90, 90), FVector2D(450, 90)};
    constexpr double Radius = 70, HoleRadius = 30;

    TestTrue(TEXT("Nothing to follow: no squares"), FOpenGolfTurfStreamer::WantedSquares(Course, {}, {}, Radius, HoleRadius).IsEmpty());
    const TArray<FIntPoint> Wanted = FOpenGolfTurfStreamer::WantedSquares(Course, Focus, Path, Radius, HoleRadius);

    // The rules, square by square.
    auto Box = [](FIntPoint Q) { return FBox2D(FVector2D(Q) * S, (FVector2D(Q) + FVector2D(1, 1)) * S); };
    auto NearFocus = [&](FIntPoint Q) { return FMath::Sqrt(Box(Q).ComputeSquaredDistanceToPoint(Focus[0])) <= Radius; };
    auto OnHole = [&](FIntPoint Q)
    {
        const FVector2D C = Box(Q).GetCenter();
        return FMath::Sqrt(FMath::PointDistToSegmentSquared(FVector(C, 0), FVector(Path[0], 0), FVector(Path[1], 0))) <= HoleRadius + S * 0.5 * UE_SQRT_2;
    };
    TSet<FIntPoint> Expected;
    for (int32 Y = 0; Y < 10; ++Y)
        for (int32 X = 0; X < 10; ++X)
            if (NearFocus({X, Y}) || OnHole({X, Y}))
                Expected.Add({X, Y});
    TestEqual(TEXT("Every square near the focus or on the hole, once"), Wanted.Num(), Expected.Num());
    TestTrue(TEXT("...and no other"), Wanted.FilterByPredicate([&](FIntPoint Q) { return !Expected.Contains(Q); }).IsEmpty());

    // The order: the hole's squares near the focus, the others near it, then the rest of the hole; nearest first in each.
    auto Group = [&](FIntPoint Q) { return NearFocus(Q) ? (OnHole(Q) ? 0 : 1) : 2; };
    auto FromFocus = [&](FIntPoint Q) { return Box(Q).ComputeSquaredDistanceToPoint(Focus[0]); };
    bool bOrdered = true;
    for (int32 I = 1; I < Wanted.Num(); ++I)
    {
        const int32 A = Group(Wanted[I - 1]), B = Group(Wanted[I]);
        bOrdered &= A < B || (A == B && FromFocus(Wanted[I - 1]) <= FromFocus(Wanted[I]));
    }
    TestTrue(TEXT("The hole's squares near the focus, the others near it, then the rest of the hole, nearest first"), bOrdered);
    TestEqual(TEXT("The square under the focus comes first"), Wanted[0], FIntPoint(1, 1));
    TestEqual(TEXT("The far end of the hole comes last"), Wanted.Last().X, 7);

    // Squares off the course are never wanted.
    const TArray<FIntPoint> AtCorner = FOpenGolfTurfStreamer::WantedSquares(Course, {FVector2D(5, 5)}, {}, Radius, HoleRadius);
    TestTrue(TEXT("Only the course's squares"), AtCorner.FilterByPredicate([](FIntPoint Q) { return Q.X < 0 || Q.Y < 0; }).IsEmpty());

    // Kept while near a focus (with the release margin) or on the hole.
    TestTrue(TEXT("A square on the hole is kept with the focus far away"), FOpenGolfTurfStreamer::Keeps({6, 1}, {FVector2D(600, 600)}, Path, Radius, HoleRadius));
    TestTrue(TEXT("A square just past the radius is kept within the margin"), FOpenGolfTurfStreamer::Keeps({3, 1}, Focus, {}, Radius + 48, HoleRadius));
    TestFalse(TEXT("A square far from the focus and the hole is released"), FOpenGolfTurfStreamer::Keeps({8, 8}, Focus, Path, Radius + 48, HoleRadius));

    // Once the hole is holed, the next hole's tee: the squares within reach of it come after everything wanted now,
    // nearest the tee first, and are kept.
    const TArray<FVector2D> NextTee = {FVector2D(600, 500)};
    const TArray<FIntPoint> WithNext = FOpenGolfTurfStreamer::WantedSquares(Course, Focus, Path, Radius, HoleRadius, NextTee);
    auto NearNext = [&](FIntPoint Q) { return FMath::Sqrt(Box(Q).ComputeSquaredDistanceToPoint(NextTee[0])) <= Radius; };
    int32 NextOnly = 0;
    for (int32 Y = 0; Y < 10; ++Y)
        for (int32 X = 0; X < 10; ++X)
            NextOnly += NearNext({X, Y}) && !Expected.Contains({X, Y});
    TestEqual(TEXT("The next tee adds the squares within reach of it"), WithNext.Num(), Wanted.Num() + NextOnly);
    if (WithNext.Num() == Wanted.Num() + NextOnly && NextOnly > 0)
    {
        TestTrue(TEXT("What is wanted now comes first, in its own order"), TArray<FIntPoint>(WithNext.GetData(), Wanted.Num()) == Wanted);
        bool bNextOrdered = true;
        for (int32 I = Wanted.Num(); I < WithNext.Num(); ++I)
            bNextOrdered &= NearNext(WithNext[I]) && (I == Wanted.Num() ||
                Box(WithNext[I - 1]).ComputeSquaredDistanceToPoint(NextTee[0]) <= Box(WithNext[I]).ComputeSquaredDistanceToPoint(NextTee[0]));
        TestTrue(TEXT("...then the next tee's, nearest it first"), bNextOrdered);
        TestEqual(TEXT("The square under the next tee is the first of them"), WithNext[Wanted.Num()], FIntPoint(9, 7));
    }
    TestTrue(TEXT("A square by the next tee is kept"), FOpenGolfTurfStreamer::Keeps({9, 7}, Focus, Path, Radius + 48, HoleRadius, NextTee));
    TestFalse(TEXT("...and released once there is no next tee"), FOpenGolfTurfStreamer::Keeps({9, 7}, Focus, Path, Radius + 48, HoleRadius));

    // A moving camera is followed ahead, where it will be in LookAheadS; one standing or jumping (a new hole) is not.
    const FVector From(1000, 2000, 300);
    TestFalse(TEXT("A camera standing still has no point ahead"), FOpenGolfTurfStreamer::Ahead(From, From + FVector(5, 0, 0), 0.1).IsSet());
    const TOptional<FVector> Following = FOpenGolfTurfStreamer::Ahead(From, From + FVector(400, 0, 0), 0.1);
    TestTrue(TEXT("A camera flying at 40 m/s is followed 80 m ahead"),
        Following.IsSet() && Following->Equals(From + FVector(400, 0, 0) + FVector(4000 * FOpenGolfTurfStreamer::LookAheadS, 0, 0), 1.0));
    TestFalse(TEXT("A camera that jumps to a new hole is not followed"), FOpenGolfTurfStreamer::Ahead(From, From + FVector(30000, 0, 0), 0.016).IsSet());
    TestFalse(TEXT("No time, no speed"), FOpenGolfTurfStreamer::Ahead(From, From + FVector(400, 0, 0), 0).IsSet());
    return true;
}
#endif
