// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "TestMaps.h"
#include "Tests/PermissionTestAccess.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "LaunchMonitorLimits.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Tests/AutomationEditorCommon.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"

#include <limits>

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FVerifyCustomShot, FAutomationTestBase*, Test);

bool FVerifyCustomShot::Update()
{
    UWorld* World = GEditor->PlayWorld;
    auto* Controller = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
    if (!World || !World->HasBegunPlay() || !Controller || !Mode || !Mode->GetBall())
    {
        if (GetCurrentRunTime() > 30.0)
        {
            Test->AddError(TEXT("Timed out waiting for the test-shot controls."));
            return true;
        }
        return false;
    }
    auto* Monitor = World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>();
    FLaunchMonitorShot Shot;

    // The straight shot, with the presets still selected until Custom is chosen.
    const FOpenGolfCustomShot Defaults = Controller->GetCustomShot();
    Test->TestFalse(TEXT("Presets selected at start"), Controller->IsCustomShotSelected());
    Test->TestEqual(TEXT("Default speed 100 mph"), Defaults.BallSpeedMps * LaunchMonitorMphPerMps, 100.0f, 0.001f);
    Test->TestEqual(TEXT("Default launch"), Defaults.VerticalLaunchDeg, 16.0f);
    Test->TestEqual(TEXT("Default straight direction"), Defaults.HorizontalLaunchDeg, 0.0f);
    Test->TestEqual(TEXT("Default spin"), Defaults.TotalSpinRpm, 5000);
    Test->TestEqual(TEXT("Default straight axis"), Defaults.SpinAxisDeg, 0.0f);

    // Custom starts from the selected preset, the low wood at first; Reset goes back to the straight shot.
    Controller->SelectCustomShot();
    Test->TestEqual(TEXT("Custom starts at the low wood's speed"), Controller->GetCustomShot().BallSpeedMps * LaunchMonitorMphPerMps, 114.46f, 0.01f);
    Test->TestEqual(TEXT("Custom starts at the low wood's spin"), Controller->GetCustomShot().TotalSpinRpm, 1933);
    Controller->ResetCustomShot();

    // A custom shot is a manual shot: without the admin permission it never reaches the ball.
    const int32 Before = Mode->GetBall()->GetShotNumber();
    Controller->InjectReplayShot();
    Test->TestEqual(TEXT("Non-admin cannot hit a custom shot"), Mode->GetBall()->GetShotNumber(), Before);
    Monitor->InjectCustomShot(44.704f, 16.0f, 0.0f, 5000, 0.0f);
    Test->TestEqual(TEXT("Direct custom injection cannot bypass permission"), Mode->GetBall()->GetShotNumber(), Before);

    FOpenGolfPermissionTestAccess::Set(World);
    Controller->SetReplayPanelOpen(true);
    Controller->InjectReplayShot();
    Test->TestFalse(TEXT("Hit closes the panel"), Controller->IsReplayPanelOpen());
    Test->TestTrue(TEXT("Custom shot delivered to range"), Monitor->GetLastShot(Shot) && Mode->GetBall()->IsMoving());
    Test->TestEqual(TEXT("Custom source"), Shot.Source, FString(LaunchMonitorCustomSource));
    Test->TestEqual(TEXT("Default custom speed"), Shot.GetBallSpeedMph(), 100.0f, 0.001f);
    Test->TestEqual(TEXT("Default custom direction"), Shot.HorizontalLaunchDeg, 0.0f);

    // Edited values repeat exactly: H is the duplicate.
    FOpenGolfCustomShot Edited;
    Edited.BallSpeedMps = 120.0f / LaunchMonitorMphPerMps;
    Edited.VerticalLaunchDeg = 13.5f;
    Edited.HorizontalLaunchDeg = 1.5f;
    Edited.TotalSpinRpm = 4200;
    Edited.SpinAxisDeg = -10.0f;
    Controller->SetCustomShot(Edited);
    Controller->InjectReplayShot();
    Monitor->GetLastShot(Shot);
    const FLaunchMonitorShot First = Shot;
    Controller->InjectReplayShot();
    Monitor->GetLastShot(Shot);
    Test->TestEqual(TEXT("Edited speed"), First.GetBallSpeedMph(), 120.0f, 0.001f);
    Test->TestEqual(TEXT("Edited axis"), First.SpinAxisDeg, -10.0f);
    Test->TestEqual(TEXT("Repeat keeps speed"), Shot.BallSpeedMps, First.BallSpeedMps);
    Test->TestEqual(TEXT("Repeat keeps launch"), Shot.VerticalLaunchDeg, First.VerticalLaunchDeg);
    Test->TestEqual(TEXT("Repeat keeps direction"), Shot.HorizontalLaunchDeg, First.HorizontalLaunchDeg);
    Test->TestEqual(TEXT("Repeat keeps spin"), Shot.TotalSpinRpm, First.TotalSpinRpm);
    Test->TestEqual(TEXT("Repeat keeps axis"), Shot.SpinAxisDeg, First.SpinAxisDeg);
    Test->TestEqual(TEXT("Repeat is a new shot"), Shot.ShotNumber, First.ShotNumber + 1);

    // Out-of-range entries are limited to what the launch monitor accepts, so they still hit.
    FOpenGolfCustomShot Extreme;
    Extreme.BallSpeedMps = 1000.0f;
    Extreme.VerticalLaunchDeg = -95.0f;
    Extreme.HorizontalLaunchDeg = 120.0f;
    Extreme.TotalSpinRpm = -50;
    Extreme.SpinAxisDeg = -400.0f;
    Controller->SetCustomShot(Extreme);
    const FOpenGolfCustomShot Limited = Controller->GetCustomShot();
    Test->TestTrue(TEXT("Speed limited"), Limited.BallSpeedMps > 0.0f && Limited.BallSpeedMps < LaunchMonitorLimits::MaxBallSpeedMps);
    Test->TestTrue(TEXT("Launch limited"), FMath::Abs(Limited.VerticalLaunchDeg) < LaunchMonitorLimits::MaxAbsVerticalAngleDeg && Limited.VerticalLaunchDeg < 0.0f);
    Test->TestTrue(TEXT("Direction limited"), FMath::Abs(Limited.HorizontalLaunchDeg) < LaunchMonitorLimits::MaxAbsHorizontalAngleDeg && Limited.HorizontalLaunchDeg > 0.0f);
    Test->TestEqual(TEXT("Spin limited"), Limited.TotalSpinRpm, 0);
    Test->TestEqual(TEXT("Axis limited"), Limited.SpinAxisDeg, -LaunchMonitorLimits::MaxAbsSpinAxisDeg);
    Extreme.BallSpeedMps = std::numeric_limits<float>::quiet_NaN();
    Controller->SetCustomShot(Extreme);
    Test->TestEqual(TEXT("Non-finite speed takes the default"), Controller->GetCustomShot().BallSpeedMps, Defaults.BallSpeedMps);
    Controller->ResetCustomShot();
    Test->TestEqual(TEXT("Reset restores the straight shot"), Controller->GetCustomShot().TotalSpinRpm, Defaults.TotalSpinRpm);

    // A preset leaves the custom shot, and Custom then starts from that preset instead of the earlier values.
    Controller->SetCustomShot(Edited);
    Test->TestTrue(TEXT("Preset selectable"), Controller->SelectReplayShot(3));
    Test->TestFalse(TEXT("Preset leaves custom"), Controller->IsCustomShotSelected());
    Controller->InjectReplayShot();
    Monitor->GetLastShot(Shot);
    Test->TestEqual(TEXT("Preset hits again"), Shot.GetBallSpeedMph(), 75.7f, 0.02f);
    Test->TestFalse(TEXT("Bad preset rejected"), Controller->SelectReplayShot(999));
    Controller->SelectCustomShot();
    const FOpenGolfCustomShot Loaded = Controller->GetCustomShot();
    Test->TestEqual(TEXT("Preset speed loaded"), Loaded.BallSpeedMps, Shot.BallSpeedMps);
    Test->TestEqual(TEXT("Preset launch loaded"), Loaded.VerticalLaunchDeg, Shot.VerticalLaunchDeg);
    Test->TestEqual(TEXT("Preset direction loaded"), Loaded.HorizontalLaunchDeg, Shot.HorizontalLaunchDeg);
    Test->TestEqual(TEXT("Preset spin loaded"), Loaded.TotalSpinRpm, Shot.TotalSpinRpm);
    Test->TestEqual(TEXT("Preset axis loaded"), Loaded.SpinAxisDeg, Shot.SpinAxisDeg);

    // One value adjusted: the rest stay the preset's, and nothing short of picking a preset loads over it.
    FOpenGolfCustomShot Adjusted = Loaded;
    Adjusted.BallSpeedMps = 80.0f / LaunchMonitorMphPerMps;
    Controller->SetCustomShot(Adjusted);
    Controller->SelectCustomShot();
    Test->TestTrue(TEXT("Bad preset keeps a custom selection"), !Controller->SelectReplayShot(-1) && Controller->IsCustomShotSelected());
    Controller->InjectReplayShot();
    Monitor->GetLastShot(Shot);
    Test->TestEqual(TEXT("Adjusted shot is custom"), Shot.Source, FString(LaunchMonitorCustomSource));
    Test->TestEqual(TEXT("Adjusted speed hit"), Shot.GetBallSpeedMph(), 80.0f, 0.001f);
    Test->TestEqual(TEXT("Preset launch kept"), Shot.VerticalLaunchDeg, Loaded.VerticalLaunchDeg);
    Test->TestEqual(TEXT("Preset direction kept"), Shot.HorizontalLaunchDeg, Loaded.HorizontalLaunchDeg);
    Test->TestEqual(TEXT("Preset spin kept"), Shot.TotalSpinRpm, Loaded.TotalSpinRpm);
    Test->TestEqual(TEXT("Preset axis kept"), Shot.SpinAxisDeg, Loaded.SpinAxisDeg);
    Controller->SelectCustomShot();
    Test->TestEqual(TEXT("Adjustment kept after the hit"), Controller->GetCustomShot().BallSpeedMps, Adjusted.BallSpeedMps);
    Controller->SelectReplayShot(3);
    Controller->SelectCustomShot();
    Test->TestEqual(TEXT("Picking the preset again starts over"), Controller->GetCustomShot().BallSpeedMps, Loaded.BallSpeedMps);

    FOpenGolfPermissionTestAccess::Set(World, false);
    const int32 After = Mode->GetBall()->GetShotNumber();
    Controller->InjectReplayShot();
    Test->TestEqual(TEXT("Revoked permission prevents custom hits"), Mode->GetBall()->GetShotNumber(), After);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCustomShotTest, "UOpenGolf.Range.CustomShot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCustomShotTest::RunTest(const FString& Parameters)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the range map."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    ADD_LATENT_AUTOMATION_COMMAND(FVerifyCustomShot(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
