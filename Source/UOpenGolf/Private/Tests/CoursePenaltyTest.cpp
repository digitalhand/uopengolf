// SPDX-License-Identifier: MIT
// Where a course round's ball comes to rest, and whether it went into water, decides its penalty: out of bounds, in the
// water, or none.
#if WITH_DEV_AUTOMATION_TESTS
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayTypes.h"
#include "OpenGolfOutOfBounds.h"
#include "OpenGolfWaterBody.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCoursePenaltyTest, "UOpenGolf.Course.Play.Penalties",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCoursePenaltyTest::RunTest(const FString&)
{
    auto* Course = NewObject<UGolfCourseDefinition>();
    TestEqual(TEXT("A course without outlines has no penalties"), Course->PenaltyAt(FVector(1e6, 0, 0)), EGolfPenalty::None);

    Course->InBoundsCm = {FVector2D(0, 0), FVector2D(40000, 0), FVector2D(40000, 20000), FVector2D(0, 20000)};

    TestEqual(TEXT("In bounds"), Course->PenaltyAt(FVector(5000, 5000, 120)), EGolfPenalty::None);
    TestEqual(TEXT("Past the boundary"), Course->PenaltyAt(FVector(-100, 5000, 0)), EGolfPenalty::OutOfBounds);
    TestEqual(TEXT("A ball far below the ground is judged by where it is, not its height"),
        Course->PenaltyAt(FVector(5000, 5000, -1e6)), EGolfPenalty::None);

    // Play's rule adds what the ball did and the level's water bodies (none here: no world).
    FOpenFairwayShotResult Dry, Wet, Holed;
    Wet.bInWater = true;
    Holed.bHoled = true;
    TestEqual(TEXT("Play agrees on a dry ball"), OpenGolfPlay::PenaltyAt(nullptr, Course, 0, Dry, FVector(5000, 5000, 0)), EGolfPenalty::None);
    TestEqual(TEXT("A ball that went into water is in it wherever it lies"),
        OpenGolfPlay::PenaltyAt(nullptr, Course, 0, Wet, FVector(5000, 5000, 0)), EGolfPenalty::Water);
    TestEqual(TEXT("Out of bounds comes first"), OpenGolfPlay::PenaltyAt(nullptr, Course, 0, Wet, FVector(-100, 5000, 0)), EGolfPenalty::OutOfBounds);
    TestEqual(TEXT("Training has no course, but water still counts"), OpenGolfPlay::PenaltyAt(nullptr, nullptr, 0, Wet, FVector(-100, 5000, 0)),
        EGolfPenalty::Water);
    TestEqual(TEXT("A holed ball is never penalised"), OpenGolfPlay::PenaltyAt(nullptr, Course, 0, Holed, FVector(15000, 10000, -80)), EGolfPenalty::None);

#if WITH_EDITOR
    // A lake in the level: only the ball's own physics puts it in the water. One at rest dry inside the line, on the bank
    // or the lake's dry floor, is played as it lies.
    FTestWorldWrapper Wrapper;
    if (Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        UWorld* World = Wrapper.GetTestWorld();
        auto* Lake = World->SpawnActor<AOpenGolfWaterBody>(FVector(15000, 10000, -50), FRotator::ZeroRotator);
        const TArray<FVector> Corners = {{10000, 5000, -50}, {20000, 5000, -50}, {20000, 15000, -50}, {10000, 15000, -50}};
        Lake->Outline->SetSplinePoints(Corners, ESplineCoordinateSpace::World, false);
        for (int32 I = 0; I < Corners.Num(); ++I)
            Lake->Outline->SetSplinePointType(I, ESplinePointType::Linear, false);
        Lake->Outline->UpdateSpline();
        TestEqual(TEXT("In the water inside the line"), OpenGolfPlay::PenaltyAt(World, Course, 0, Wet, FVector(15000, 10000, -80)), EGolfPenalty::Water);
        TestEqual(TEXT("Dry inside the line is played as it lies"), OpenGolfPlay::PenaltyAt(World, Course, 0, Dry, FVector(15000, 10000, -80)),
            EGolfPenalty::None);
        TestEqual(TEXT("Carried the lake and landed beyond it"), OpenGolfPlay::PenaltyAt(World, Course, 0, Dry, FVector(25000, 10000, 0)),
            EGolfPenalty::None);
        TestEqual(TEXT("The course alone knows nothing of the lake"), Course->PenaltyAt(FVector(15000, 10000, -80)), EGolfPenalty::None);

        // An out-of-bounds line for hole 5 alone, round the course's western half: on hole 5 it replaces the course's
        // boundary; other holes keep the course's.
        auto* Edge = World->SpawnActor<AOpenGolfOutOfBounds>(FVector::ZeroVector, FRotator::ZeroRotator);
        Edge->Holes = {5};
        Edge->SetOutline({FVector2D(0, 0), FVector2D(20000, 0), FVector2D(20000, 20000), FVector2D(0, 20000)});
        TestEqual(TEXT("Past hole 5's line is out on hole 5"), OpenGolfPlay::PenaltyAt(World, Course, 5, Dry, FVector(30000, 5000, 0)),
            EGolfPenalty::OutOfBounds);
        TestEqual(TEXT("The same spot is in on hole 4, by the course's boundary"), OpenGolfPlay::PenaltyAt(World, Course, 4, Dry, FVector(30000, 5000, 0)),
            EGolfPenalty::None);
        TestEqual(TEXT("Hole 4 still has the course's boundary"), OpenGolfPlay::PenaltyAt(World, Course, 4, Dry, FVector(-100, 5000, 0)),
            EGolfPenalty::OutOfBounds);
        TestEqual(TEXT("A ball touching hole 5's line is in"), OpenGolfPlay::PenaltyAt(World, Course, 5, Dry, FVector(20001, 5000, 0)),
            EGolfPenalty::None);
    }
    else
        Wrapper.ForwardErrorMessages(this);
#endif
    TestEqual(TEXT("The HUD names water"), OpenGolfPlay::HazardName(EGolfPenalty::Water).ToString(), FString(TEXT("Water Hazard")));
    TestTrue(TEXT("And nothing for no hazard"), OpenGolfPlay::HazardName(EGolfPenalty::None).IsEmpty());
    return true;
}
#endif
