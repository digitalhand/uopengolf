// SPDX-License-Identifier: MIT
// The player's aim (FPlayerAim) without a world: A/D held turns at the ramped rate (OpenGolfPlay::AimTurnDegPerSecond),
// a tap turns the exact step, Shift the fine ones, letting go stops, and the hole map's target is kept only from its
// lie. UOpenGolf.Range.Aim turns a real ball.
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Play/OpenGolfPlayRules.h"
#include "PlayerAim.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerAimTest, "UOpenGolf.Course.Play.PlayerAim",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayerAimTest::RunTest(const FString& Parameters)
{
    FPlayerAim Aim;
    TestEqual(TEXT("Nothing held, nothing turns"), Aim.Turn(0.1f), 0.0f);

    Aim.Hold(1.0f);
    const float First = Aim.Turn(0.1f);
    TestEqual(TEXT("D held turns right at the rate for its time held"), First, OpenGolfPlay::AimTurnDegPerSecond(0.1f, false) * 0.1f);
    const float Later = Aim.Turn(0.1f);
    TestEqual(TEXT("...ramping with the time held"), Later, OpenGolfPlay::AimTurnDegPerSecond(0.2f, false) * 0.1f);
    Aim.Hold(-1.0f);
    TestTrue(TEXT("A held turns left"), Aim.Turn(0.1f) < 0.0f);
    Aim.Release();
    TestEqual(TEXT("Letting go stops the turn"), Aim.Turn(0.1f), 0.0f);
    Aim.Hold(1.0f);
    TestEqual(TEXT("...and the ramp starts over"), Aim.Turn(0.1f), First);

    Aim.SetFine(true);
    TestTrue(TEXT("Shift is fine aim"), Aim.IsFine());
    TestEqual(TEXT("...turning at the fine rate"), Aim.Turn(0.1f), OpenGolfPlay::AimTurnDegPerSecond(0.2f, true) * 0.1f);
    TestEqual(TEXT("...and tapping the fine step"), Aim.TapStepDeg(-1), -OpenGolfPlay::FineAimTapStepDeg);
    Aim.SetFine(false);
    TestEqual(TEXT("A tap is the exact step"), Aim.TapStepDeg(1), OpenGolfPlay::AimTapStepDeg);

    Aim.SetFine(true);
    Aim.Stop();
    TestEqual(TEXT("A menu taking the keys stops the turn"), Aim.Turn(0.1f), 0.0f);
    TestFalse(TEXT("...and the fine aim"), Aim.IsFine());

    TestFalse(TEXT("Without a ball it cannot aim"), FPlayerAim::AimBall(nullptr, 30.0f));
    TestEqual(TEXT("...and reads no aim"), FPlayerAim::GetYaw(nullptr), 0.0f);
    TestEqual(TEXT("...no offset"), FPlayerAim::GetOffsetDeg(nullptr), 0.0f);
    TestFalse(TEXT("...and points at no map target"), Aim.AimToward(nullptr, FVector2D(1000.0, 0.0), 1.0));
    TestEqual(TEXT("...whose distance is 0"), Aim.GetTargetDistanceCm(nullptr), 0.0);

    const FVector2D Lie(100.0, 200.0);
    Aim.SetMapTarget(Lie, 4500.0);
    TestEqual(TEXT("From the lie it was picked at, the map target is the picked distance"), Aim.GetTargetDistanceCm(Lie, 9000.0), 4500.0);
    TestEqual(TEXT("...also after a re-tee within a centimetre"), Aim.GetTargetDistanceCm(Lie + FVector2D(0.5, 0.0), 9000.0), 4500.0);
    TestEqual(TEXT("A new lie starts at the cup"), Aim.GetTargetDistanceCm(Lie + FVector2D(300.0, 0.0), 9000.0), 9000.0);
    Aim.ClearMapTarget();
    TestEqual(TEXT("Cleared, it is the cup's distance"), Aim.GetTargetDistanceCm(Lie, 9000.0), 9000.0);
    return true;
}

#endif
