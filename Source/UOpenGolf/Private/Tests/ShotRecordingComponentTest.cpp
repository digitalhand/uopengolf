// SPDX-License-Identifier: MIT
// The game mode's shot recorders (UShotRecordingComponent): recording starts off and is switched by the player, nothing
// is saved before a shot, and a shot cancelled or a session stopped before anything started does nothing.
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "ShotRecordingComponent.h"
#include "UOpenGolfGameMode.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotRecordingComponentTest, "UOpenGolf.Range.ShotRecordingComponent",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FShotRecordingComponentTest::RunTest(const FString& Parameters)
{
    TestNotNull(TEXT("The game mode records shots with the component"),
        GetDefault<AUOpenGolfGameMode>()->FindComponentByClass<UShotRecordingComponent>());

    UShotRecordingComponent* Recording = NewObject<UShotRecordingComponent>();
    TestFalse(TEXT("Recording starts off"), Recording->IsRecording());
    Recording->SetRecording(true);
    TestTrue(TEXT("The player switches it on"), Recording->IsRecording());
    TestEqual(TEXT("Nothing is saved before a shot"), Recording->GetSavedShotCount(), 0);
    TestEqual(TEXT("...nothing failed"), Recording->GetFailedSaveCount(), 0);
    TestTrue(TEXT("...there is no error"), Recording->GetLastError().IsEmpty());
    TestTrue(TEXT("...and no session folder yet"), Recording->GetSessionFolder().IsEmpty());
    // Outside a world there is no online profile to send shots to; these must do nothing.
    Recording->StartSession();
    Recording->CancelShot();
    Recording->Poll();
    Recording->StopSession();
    TestEqual(TEXT("A cancelled shot saves nothing"), Recording->GetSavedShotCount(), 0);
    Recording->SetRecording(false);
    TestFalse(TEXT("...and the player switches it off"), Recording->IsRecording());
    return true;
}

#endif
