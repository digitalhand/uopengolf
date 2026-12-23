// SPDX-License-Identifier: MIT
// Training and a course hole play by different rules (IOpenGolfPlayRules); the game mode plays by its play mode's. Without
// a world: which rules each mode has, and the answers that need no ball. UOpenGolf.Range and UOpenGolf.Course play them.
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Play/PlayRules.h"
#include "UOpenGolfGameMode.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayRulesTest, "UOpenGolf.Course.Play.PlayRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayRulesTest::RunTest(const FString& Parameters)
{
    const IOpenGolfPlayRules& Training = OpenGolfPlayRules::For(EOpenGolfPlayMode::Range);
    const IOpenGolfPlayRules& Hole = OpenGolfPlayRules::For(EOpenGolfPlayMode::Hole);
    TestTrue(TEXT("The range plays Training's rules"), Training.GetPlayMode() == EOpenGolfPlayMode::Range && Training.IsTraining());
    TestTrue(TEXT("A hole plays a round's rules"), Hole.GetPlayMode() == EOpenGolfPlayMode::Hole && !Hole.IsTraining());

    const AUOpenGolfGameMode& Mode = *GetDefault<AUOpenGolfGameMode>();
    TestTrue(TEXT("The game mode starts in Training"), &Mode.GetPlayRules() == &Training);
    TestFalse(TEXT("Training cuts no lie but a ball placed for practice"), Training.PenalisesLie(Mode));
    TestTrue(TEXT("A hole cuts every lie"), Hole.PenalisesLie(Mode));
    TestFalse(TEXT("Training shows no gimmie ring"), Training.ShowsGimmieRing(Mode));
    TestTrue(TEXT("A hole being scored shows it"), Hole.ShowsGimmieRing(Mode));
    TestFalse(TEXT("Without a ball, nothing waits at address in Training"), Training.IsBallAtAddress(Mode));
    TestFalse(TEXT("...or on a hole"), Hole.IsBallAtAddress(Mode));
    TestTrue(TEXT("Training refuses no shot outside a drill"), Training.RejectShot(Mode).IsEmpty());
    return true;
}

#endif
