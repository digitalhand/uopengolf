// SPDX-License-Identifier: MIT
// Where a course round's ball comes to rest, and whether it went into water, decides its penalty: out of bounds, in the
// water, or none.
#if WITH_DEV_AUTOMATION_TESTS
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayTypes.h"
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
    TestEqual(TEXT("Play agrees on a dry ball"), OpenGolfPlay::PenaltyAt(nullptr, Course, Dry, FVector(5000, 5000, 0)), EGolfPenalty::None);
    TestEqual(TEXT("A ball that went into water is in it wherever it lies"),
        OpenGolfPlay::PenaltyAt(nullptr, Course, Wet, FVector(5000, 5000, 0)), EGolfPenalty::Water);
    TestEqual(TEXT("Out of bounds comes first"), OpenGolfPlay::PenaltyAt(nullptr, Course, Wet, FVector(-100, 5000, 0)), EGolfPenalty::OutOfBounds);
    TestEqual(TEXT("Training has no course, but water still counts"), OpenGolfPlay::PenaltyAt(nullptr, nullptr, Wet, FVector(-100, 5000, 0)),
        EGolfPenalty::Water);
    TestEqual(TEXT("A holed ball is never penalised"), OpenGolfPlay::PenaltyAt(nullptr, Course, Holed, FVector(15000, 10000, -80)), EGolfPenalty::None);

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
        TestEqual(TEXT("In the water inside the line"), OpenGolfPlay::PenaltyAt(World, Course, Wet, FVector(15000, 10000, -80)), EGolfPenalty::Water);
        TestEqual(TEXT("Dry inside the line is played as it lies"), OpenGolfPlay::PenaltyAt(World, Course, Dry, FVector(15000, 10000, -80)),
            EGolfPenalty::None);
        TestEqual(TEXT("Carried the lake and landed beyond it"), OpenGolfPlay::PenaltyAt(World, Course, Dry, FVector(25000, 10000, 0)),
            EGolfPenalty::None);
        TestEqual(TEXT("The course alone knows nothing of the lake"), Course->PenaltyAt(FVector(15000, 10000, -80)), EGolfPenalty::None);
    }
    else
        Wrapper.ForwardErrorMessages(this);
#endif
    TestEqual(TEXT("The HUD names water"), OpenGolfPlay::HazardName(EGolfPenalty::Water).ToString(), FString(TEXT("Water Hazard")));
    TestTrue(TEXT("And nothing for no hazard"), OpenGolfPlay::HazardName(EGolfPenalty::None).IsEmpty());
    return true;
}
#endif
