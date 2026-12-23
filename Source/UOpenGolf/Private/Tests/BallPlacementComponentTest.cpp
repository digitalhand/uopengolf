// SPDX-License-Identifier: MIT
// Placing the ball in Training (UBallPlacementComponent) belongs to the controller, starts off, and never turns on or
// places a ball where nothing can be placed. UOpenGolf.Range.Practice and RangeHudControls place it in play.
#if WITH_DEV_AUTOMATION_TESTS

#include "BallPlacementComponent.h"
#include "Misc/AutomationTest.h"
#include "UOpenGolfPlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBallPlacementComponentTest, "UOpenGolf.Range.BallPlacementComponent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FBallPlacementComponentTest::RunTest(const FString& Parameters)
{
    TestNotNull(TEXT("The player places the ball through the placement component"),
        GetDefault<AUOpenGolfPlayerController>()->FindComponentByClass<UBallPlacementComponent>());

    UBallPlacementComponent* Placement = NewObject<UBallPlacementComponent>();
    TestFalse(TEXT("It starts off"), Placement->IsPlacing());
    Placement->SetPlacing(true);
    TestFalse(TEXT("Without a Training ball to place it stays off"), Placement->IsPlacing());
    TestFalse(TEXT("...places nothing at the pointer"), Placement->PlaceAtPointer());
    TestFalse(TEXT("...nor on the hole map"), Placement->PlaceOnMap(FVector2D(100.0, 200.0)));
    TestFalse(TEXT("...nor under a viewport position"), Placement->PlaceAtScreen(FVector2D(10.0, 10.0)));
    FHitResult Ground;
    TestFalse(TEXT("...and shows no preview"), Placement->GetPreview(Ground));
    return true;
}

#endif
