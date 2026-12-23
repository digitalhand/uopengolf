// SPDX-License-Identifier: MIT
// Out-of-bounds lines: the course boundary played on every hole, a hole's own edge played on it alone, an out-of-bounds
// plot inside the course, a ball straddling a line (in, as the Rules of Golf have it) and the stakes along each line,
// standing on a terrain area's ground.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Components/SplineComponent.h"
#include "OpenGolfOutOfBounds.h"
#include "OpenGolfTerrain.h"
#include "Tests/AutomationCommon.h"

namespace OutOfBoundsTestDetail
{
    /** A line round a square HalfCm either side of Middle, played on Holes (every hole when empty). */
    AOpenGolfOutOfBounds* AddLine(UWorld& World, FVector2D Middle, double HalfCm, TArray<int32> Holes, EOpenGolfBoundsSide Side)
    {
        auto* Line = World.SpawnActor<AOpenGolfOutOfBounds>(FVector(Middle, 0.0), FRotator::ZeroRotator);
        Line->Holes = MoveTemp(Holes);
        Line->Side = Side;
        Line->SetOutline({Middle + FVector2D(-HalfCm, -HalfCm), Middle + FVector2D(HalfCm, -HalfCm), Middle + FVector2D(HalfCm, HalfCm),
            Middle + FVector2D(-HalfCm, HalfCm)});
        return Line;
    }

    /** Out of bounds on Hole at Point by World's lines; true when no line rules there, so a missing ruling fails. */
    bool Out(const UWorld& World, int32 Hole, FVector2D Point)
    {
        return AOpenGolfOutOfBounds::IsOutOfBounds(&World, Hole, Point, 2.1335).Get(true);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutOfBoundsTest, "UOpenGolf.Course.OutOfBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOutOfBoundsTest::RunTest(const FString&)
{
    using namespace OutOfBoundsTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    TestFalse(TEXT("Without lines there is no ruling, so the course's own boundary decides"),
        AOpenGolfOutOfBounds::IsOutOfBounds(&World, 17, FVector2D::ZeroVector, 2.1335).IsSet());

    // The property: a square 400 m across round the origin, played on every hole.
    AOpenGolfOutOfBounds* Property = AddLine(World, FVector2D::ZeroVector, 20000.0, {}, EOpenGolfBoundsSide::InsideInBounds);
    TestTrue(TEXT("A line is tagged as one"), Property->ActorHasTag(AOpenGolfOutOfBounds::BoundsTag));
    TestEqual(TEXT("Its outline is sampled for play"), Property->GetOutlineCm().Num(), 4);
    TestTrue(TEXT("The course boundary is played on every hole, and with no hole"),
        Property->AppliesTo(1) && Property->AppliesTo(17) && Property->AppliesTo(0));
    TestFalse(TEXT("Inside the property is in bounds"), Out(World, 17, FVector2D(0, 0)));
    TestTrue(TEXT("Well past the line is out"), Out(World, 17, FVector2D(25000, 0)));
    TestFalse(TEXT("A ball 1 cm past the line still touches it: in bounds"), Out(World, 17, FVector2D(20001, 0)));
    TestTrue(TEXT("A ball wholly past the line is out"), Out(World, 17, FVector2D(20003, 0)));

    // Hole 17's own edge, x 50 m to 150 m: internal out of bounds for that hole only.
    AOpenGolfOutOfBounds* Edge = AddLine(World, FVector2D(10000, 0), 5000.0, {17}, EOpenGolfBoundsSide::InsideInBounds);
    TestTrue(TEXT("A hole's edge is played on that hole"), Edge->AppliesTo(17));
    TestFalse(TEXT("And on no other"), Edge->AppliesTo(3) || Edge->AppliesTo(0));
    TestFalse(TEXT("Inside both lines is in bounds on hole 17"), Out(World, 17, FVector2D(10000, 0)));
    TestTrue(TEXT("Inside the property but past hole 17's edge is out on hole 17"), Out(World, 17, FVector2D(0, 0)));
    TestFalse(TEXT("The same spot is in bounds on hole 3"), Out(World, 3, FVector2D(0, 0)));

    // A house plot inside the property, out of bounds on every hole.
    AddLine(World, FVector2D(-10000, -10000), 1000.0, {}, EOpenGolfBoundsSide::InsideOutOfBounds);
    TestTrue(TEXT("Inside an out-of-bounds plot is out"), Out(World, 3, FVector2D(-10000, -10000)));
    TestFalse(TEXT("A ball touching the plot's line from inside is in"), Out(World, 3, FVector2D(-9001, -10000)));
    TestFalse(TEXT("Beside the plot is in"), Out(World, 3, FVector2D(-8000, -10000)));
    TestEqual(TEXT("Hole 17 plays three lines"), AOpenGolfOutOfBounds::ForHole(&World, 17).Num(), 3);
    TestEqual(TEXT("Hole 3 plays the two course lines"), AOpenGolfOutOfBounds::ForHole(&World, 3).Num(), 2);

    // Stakes: 400 m sides at 25 m apart is 16 a side, one on each corner.
    TestEqual(TEXT("Stakes every 25 m round the property"), Property->Stakes->GetInstanceCount(), 64);
    FTransform First;
    Property->Stakes->GetInstanceTransform(0, First, true);
    TestTrue(TEXT("The first stake stands on the line's first corner"),
        FVector2D(First.GetLocation()).Equals(FVector2D(-20000.0, -20000.0), 1.0));
    TestTrue(TEXT("The ball passes through them"), Property->Stakes->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
    Property->StakeSpacingM = 50.0f;
    Property->RebuildBoundary();
    TestEqual(TEXT("Wider spacing, fewer stakes"), Property->Stakes->GetInstanceCount(), 32);
    // A surveyed line has points a metre apart: no stake crowds the one on the corner before it. 100 m sides with a
    // point 1 m past the first corner: 4 stakes a side, as without it.
    auto* Survey = World.SpawnActor<AOpenGolfOutOfBounds>(FVector(50000, 0, 0), FRotator::ZeroRotator);
    Survey->SetOutline({FVector2D(50000, 0), FVector2D(50100, 0), FVector2D(60000, 0), FVector2D(60000, 10000), FVector2D(50000, 10000)});
    TestEqual(TEXT("No stake beside the one on a corner"), Survey->Stakes->GetInstanceCount(), 16);
    Survey->Destroy();
    Property->bShowStakes = false;
    Property->RebuildBoundary();
    TestEqual(TEXT("Hidden stakes are removed"), Property->Stakes->GetInstanceCount(), 0);
    TestTrue(TEXT("But the line still rules"), Out(World, 3, FVector2D(25000, 0)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutOfBoundsGroundTest, "UOpenGolf.Course.OutOfBoundsGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOutOfBoundsGroundTest::RunTest(const FString&)
{
    using namespace OutOfBoundsTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    // Ground 600 m across, 3 m up, with an 8 m mound off its middle, so no two stakes stand at the same height.
    auto* Area = World.SpawnActor<AOpenGolfTerrainArea>(FVector(0, 0, 300), FRotator::ZeroRotator);
    auto* Terrain = NewObject<UOpenGolfTerrainDefinition>(Area);
    Terrain->MinimumM = FVector2D(-300, -300);
    Terrain->MaximumM = FVector2D(300, 300);
    FOpenGolfTerrainMound Mound;
    Mound.CenterM = FVector2D(100, 50);
    Mound.RadiusM = FVector2D(150, 150);
    Mound.HeightM = 8.0f;
    Terrain->Mounds.Add(Mound);
    Area->Definition = Terrain;
    auto GroundCm = [Terrain](FVector Point) { return 300.0 + Terrain->HeightAt(FVector2D(Point) / 100.0) * 100.0; };
    auto OnGround = [&](const TCHAR* What, const AOpenGolfOutOfBounds& Line, double AboveCm)
    {
        int32 Off = 0;
        for (int32 Index = 0; Index < Line.Stakes->GetInstanceCount(); ++Index)
        {
            FTransform Stake;
            Line.Stakes->GetInstanceTransform(Index, Stake, true);
            Off += !FMath::IsNearlyEqual(Stake.GetLocation().Z, GroundCm(Stake.GetLocation()) + AboveCm, 0.5);
        }
        TestEqual(What, Off, 0);
    };

    // A line round a square 400 m across: its points lie on the ground, and its stakes stand on it.
    AOpenGolfOutOfBounds* Line = AddLine(World, FVector2D::ZeroVector, 20000.0, {}, EOpenGolfBoundsSide::InsideInBounds);
    // Over the mound the sides are a little longer than 400 m, so a few take one stake more than on flat ground.
    const int32 Count = Line->Stakes->GetInstanceCount();
    double WidestGapCm = 0.0;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        FTransform Stake, Next;
        Line->Stakes->GetInstanceTransform(Index, Stake, true);
        Line->Stakes->GetInstanceTransform((Index + 1) % Count, Next, true);
        WidestGapCm = FMath::Max(WidestGapCm, FVector::Dist(Stake.GetLocation(), Next.GetLocation()));
    }
    TestTrue(FString::Printf(TEXT("At least the 64 stakes of flat ground (%d)"), Count), Count >= 64);
    TestTrue(FString::Printf(TEXT("None more than 25 m from the next (%.0f cm)"), WidestGapCm), WidestGapCm <= 2501.0);
    OnGround(TEXT("Every stake stands on the ground, lifted half its height"), *Line, Line->StakeHeightCm * 0.5);
    int32 Lifted = 0;
    for (int32 Index = 0; Index < Line->Outline->GetNumberOfSplinePoints(); ++Index)
    {
        const FVector Point = Line->Outline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World);
        Lifted += FMath::IsNearlyEqual(Point.Z, GroundCm(Point) + AOpenGolfOutOfBounds::PointLiftCm, 0.5);
    }
    TestEqual(TEXT("Its points lie just above the ground"), Lifted, 4);

    // A point dragged up in the editor goes back down on the rebuild.
    Line->Outline->SetLocationAtSplinePoint(1, FVector(20000, -20000, 9000), ESplineCoordinateSpace::World);
    Line->RebuildBoundary();
    const FVector Dragged = Line->Outline->GetLocationAtSplinePoint(1, ESplineCoordinateSpace::World);
    TestEqual(TEXT("A raised point is laid back on the ground"), Dragged.Z, GroundCm(Dragged) + AOpenGolfOutOfBounds::PointLiftCm, 0.5);
    OnGround(TEXT("And the stakes stay on it"), *Line, Line->StakeHeightCm * 0.5);

    // A line running off the ground's east edge at x 300 m: stakes only where there is ground under them.
    AOpenGolfOutOfBounds* Edge = AddLine(World, FVector2D(30000, 0), 5000.0, {}, EOpenGolfBoundsSide::InsideInBounds);
    int32 PastEdge = 0;
    for (int32 Index = 0; Index < Edge->Stakes->GetInstanceCount(); ++Index)
    {
        FTransform Stake;
        Edge->Stakes->GetInstanceTransform(Index, Stake, true);
        PastEdge += Stake.GetLocation().X > 30000.0 + 1.0;
    }
    TestTrue(TEXT("Some stakes stand on the ground"), Edge->Stakes->GetInstanceCount() > 0);
    TestTrue(TEXT("Fewer than all the way round"), Edge->Stakes->GetInstanceCount() < 16);
    TestEqual(TEXT("None past the ground's edge"), PastEdge, 0);
    OnGround(TEXT("Those standing stand on the ground"), *Edge, Edge->StakeHeightCm * 0.5);
    const FVector Beyond = Edge->Outline->GetLocationAtSplinePoint(1, ESplineCoordinateSpace::World);
    TestEqual(TEXT("A point past the edge keeps the line's own height"), Beyond.Z, AOpenGolfOutOfBounds::PointLiftCm, 0.5);
    return true;
}
#endif
