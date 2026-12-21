// SPDX-License-Identifier: MIT
// Out-of-bounds lines: the course boundary played on every hole, a hole's own edge played on it alone, an out-of-bounds
// plot inside the course, a ball straddling a line (in, as the Rules of Golf have it) and the stakes along each line.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfOutOfBounds.h"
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
#endif
