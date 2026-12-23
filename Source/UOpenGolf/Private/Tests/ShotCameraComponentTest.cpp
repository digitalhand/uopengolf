// SPDX-License-Identifier: MIT
// The player's shot camera (UShotCameraComponent) belongs to the controller, starts at the normal distance and without a
// camera, and does nothing outside a game world. The rendered tests (UOpenGolf.Visual.CupZoomCamera, CameraTerrain)
// follow it through play.
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "ShotCameraComponent.h"
#include "UOpenGolfPlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotCameraComponentTest, "UOpenGolf.Range.ShotCameraComponent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FShotCameraComponentTest::RunTest(const FString& Parameters)
{
    TestNotNull(TEXT("The player's view comes from the shot camera component"),
        GetDefault<AUOpenGolfPlayerController>()->FindComponentByClass<UShotCameraComponent>());

    UShotCameraComponent* Camera = NewObject<UShotCameraComponent>();
    TestEqual(TEXT("It starts at the normal distance"), Camera->GetCupZoom(), 0.0f);
    TestNull(TEXT("...with no camera before play"), Camera->GetCamera());
    TestFalse(TEXT("...and the full-shot view"), Camera->IsShortGameView());
    Camera->Update(0.1f, false);
    TestNull(TEXT("Outside a game world it places no camera"), Camera->GetCamera());
    return true;
}

#endif
