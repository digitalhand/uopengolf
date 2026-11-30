// SPDX-License-Identifier: MIT
// Space while the ball rolls: holding it plays the roll fast while held, a tap skips to where the ball stops.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Play/OpenGolfFastForward.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenGolfFastForwardTest, "UOpenGolf.Course.Play.FastForward",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenGolfFastForwardTest::RunTest(const FString& Parameters)
{
    using namespace OpenGolfPlay;
    FOpenGolfFastForward Input;
    TestEqual(TEXT("Normal speed before Space"), Input.Rate(true), 1.0f);

    // Hold: fast from the press, while the ball rolls, back to normal on release.
    Input.Press(10.0, true);
    TestEqual(TEXT("Holding Space plays the roll fast"), Input.Rate(true), FastForwardHoldRate);
    TestEqual(TEXT("Nothing speeds up while the ball flies"), Input.Rate(false), 1.0f);
    Input.Release(11.0);
    TestEqual(TEXT("Releasing a hold returns to normal speed"), Input.Rate(true), 1.0f);
    TestFalse(TEXT("A long hold is not a tap"), Input.IsSkipping());

    // Tap: skips to rest, and stays skipping until the shot ends.
    Input.Press(20.0, true);
    Input.Release(20.0 + FastForwardTapSeconds);
    TestTrue(TEXT("A quick press and release is a tap"), Input.IsSkipping());
    TestEqual(TEXT("A tap skips at the skip rate"), Input.Rate(true), FastForwardSkipRate);
    Input.Press(20.5, true);
    Input.Release(21.5);
    TestEqual(TEXT("Pressing again while skipping keeps skipping"), Input.Rate(true), FastForwardSkipRate);
    Input.Reset();
    TestEqual(TEXT("The shot's end returns to normal speed"), Input.Rate(true), 1.0f);
    TestFalse(TEXT("The shot's end clears the skip"), Input.IsSkipping());

    // Presses during the flight.
    Input.Press(30.0, false);
    Input.Release(30.1);
    TestEqual(TEXT("A tap in the air does not skip the roll"), Input.Rate(true), 1.0f);
    Input.Press(31.0, false);
    TestEqual(TEXT("Held from the air, nothing happens in flight"), Input.Rate(false), 1.0f);
    TestEqual(TEXT("Held through the landing, the roll plays fast"), Input.Rate(true), FastForwardHoldRate);
    Input.Release(31.1);
    TestEqual(TEXT("A quick press from the air is still no tap"), Input.Rate(true), 1.0f);

    // A reset while Space is down needs a new press.
    Input.Press(40.0, true);
    Input.Reset();
    TestEqual(TEXT("A reset ends the hold"), Input.Rate(true), 1.0f);
    Input.Release(40.1);
    TestFalse(TEXT("The release after a reset is not a tap"), Input.IsSkipping());

    FOpenGolfFastForward Fresh;
    Fresh.Release(1.0);
    TestEqual(TEXT("A release without a press does nothing"), Fresh.Rate(true), 1.0f);
    TestTrue(TEXT("The skip rate is the fastest"), FastForwardSkipRate > FastForwardHoldRate && FastForwardHoldRate > 1.0f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenGolfAutoFastForwardTest, "UOpenGolf.Course.Play.AutoFastForward",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenGolfAutoFastForwardTest::RunTest(const FString& Parameters)
{
    using namespace OpenGolfPlay;
    constexpr double After = AutoSkipMinSeconds;
    constexpr double Frame = 0.5;
    TestTrue(TEXT("The delay range is 3.5 to 6.5 s in half seconds"),
        AutoSkipMinSeconds == 3.5 && AutoSkipMaxSeconds == 6.5 && AutoSkipStepSeconds == 0.5);

    // The clock starts on the ground: flight time never counts.
    FOpenGolfFastForward Roll;
    Roll.WatchRoll(10.0, false, false, After);
    TestEqual(TEXT("A long flight does not skip"), Roll.Rate(false), 1.0f);
    TestFalse(TEXT("Nothing is skipped in the air"), Roll.IsAutoSkipping());
    for (double T = 0.0; T + Frame < After; T += Frame)
        Roll.WatchRoll(Frame, true, false, After);
    TestEqual(TEXT("Normal speed before the delay"), Roll.Rate(true), 1.0f);
    Roll.WatchRoll(Frame, true, false, After);
    TestTrue(TEXT("Off the green the roll skips once the delay has passed"), Roll.IsAutoSkipping());
    TestEqual(TEXT("It skips at the tap's rate"), Roll.Rate(true), FastForwardSkipRate);
    TestFalse(TEXT("An automatic skip is not a player's tap"), Roll.IsSkipping());

    // The green plays at normal speed: an automatic skip stops there and starts again if the ball runs off it.
    Roll.WatchRoll(Frame, true, true, After);
    TestEqual(TEXT("An automatic skip drops to normal speed on the green"), Roll.Rate(true), 1.0f);
    TestFalse(TEXT("Nothing is skipped on the green"), Roll.IsAutoSkipping());
    Roll.WatchRoll(Frame, true, false, After);
    TestEqual(TEXT("It skips again when the ball leaves the green"), Roll.Rate(true), FastForwardSkipRate);
    Roll.Reset();
    TestEqual(TEXT("The shot's end returns to normal speed"), Roll.Rate(true), 1.0f);
    Roll.WatchRoll(Frame, true, false, After);
    TestFalse(TEXT("The shot's end clears the roll time"), Roll.IsAutoSkipping());

    // A putt, or any roll on the green, never skips on its own.
    FOpenGolfFastForward Putt;
    for (int32 Step = 0; Step < 30; ++Step)
        Putt.WatchRoll(Frame, true, true, After);
    TestEqual(TEXT("A long putt plays at normal speed"), Putt.Rate(true), 1.0f);
    // Space still skips anywhere.
    Putt.Press(50.0, true);
    Putt.Release(50.1);
    TestEqual(TEXT("A tap on the green still skips"), Putt.Rate(true), FastForwardSkipRate);
    Putt.WatchRoll(Frame, true, true, After);
    TestEqual(TEXT("The green does not stop a player's skip"), Putt.Rate(true), FastForwardSkipRate);

    // Off: no delay means no automatic skip.
    FOpenGolfFastForward Off;
    for (int32 Step = 0; Step < 30; ++Step)
        Off.WatchRoll(Frame, true, false, 0.0);
    TestEqual(TEXT("Turned off, a long roll plays out"), Off.Rate(true), 1.0f);

    // Holding Space plays fast until the delay, then the roll skips; letting go keeps the skip.
    FOpenGolfFastForward Held;
    Held.Press(60.0, true);
    Held.WatchRoll(After - Frame, true, false, After);
    TestEqual(TEXT("A hold before the delay plays fast"), Held.Rate(true), FastForwardHoldRate);
    Held.WatchRoll(Frame, true, false, After);
    TestEqual(TEXT("At the delay a held roll skips"), Held.Rate(true), FastForwardSkipRate);
    Held.Release(70.0);
    TestEqual(TEXT("Letting go keeps the automatic skip"), Held.Rate(true), FastForwardSkipRate);

    // A longer delay waits longer.
    FOpenGolfFastForward Patient;
    Patient.WatchRoll(AutoSkipMaxSeconds - Frame, true, false, AutoSkipMaxSeconds);
    TestEqual(TEXT("Before the longest delay the roll plays"), Patient.Rate(true), 1.0f);
    Patient.WatchRoll(Frame, true, false, AutoSkipMaxSeconds);
    TestEqual(TEXT("At the longest delay the roll skips"), Patient.Rate(true), FastForwardSkipRate);
    return true;
}

#endif
