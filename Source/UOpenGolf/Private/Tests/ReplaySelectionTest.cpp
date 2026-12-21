// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "TestMaps.h"
#include "Tests/PermissionTestAccess.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/FlightTrace.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FVerifyReplaySelection, FAutomationTestBase*, Test, TSharedRef<FlightTrace::FReturn>, Wood);

bool FVerifyReplaySelection::Update()
{
    UWorld* World = GEditor->PlayWorld;
    auto* Controller = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
    if (!World || !World->HasBegunPlay() || !Controller || !Mode || !Mode->GetBall())
    {
        if (GetCurrentRunTime() > 30.0)
        {
            Test->AddError(TEXT("Timed out waiting for replay controls."));
            return true;
        }
        return false;
    }
    auto* Monitor = World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>();
    Controller->SetReplayPanelOpen(true);
    Test->TestFalse(TEXT("Non-admin cannot open manual shots"),Controller->IsReplayPanelOpen());
    const int32 Before = Mode->GetBall()->GetShotNumber();
    Controller->InjectReplayShot();
    Test->TestEqual(TEXT("Non-admin shortcut cannot hit"),Mode->GetBall()->GetShotNumber(),Before);
    Monitor->InjectReplayShotAt(0);
    Test->TestEqual(TEXT("Direct injection cannot bypass permission"),Mode->GetBall()->GetShotNumber(),Before);
    FOpenGolfPermissionTestAccess::Set(World);
    FLaunchMonitorShot Shot;
    Test->TestEqual(TEXT("Default selects the low wood"), Controller->GetSelectedReplayShot(), 0);
    Controller->SetReplayPanelOpen(true);
    Test->TestTrue(TEXT("Mid iron selectable"), Controller->SelectReplayShot(3));
    Test->TestEqual(TEXT("Selection does not hit ball"),Mode->GetBall()->GetShotNumber(),Before);
    Controller->InjectReplayShot();
    Test->TestFalse(TEXT("Hit closes selector"), Controller->IsReplayPanelOpen());
    Test->TestTrue(TEXT("Selected shot delivered to range"), Monitor->GetLastShot(Shot) && Mode->GetBall()->IsMoving());
    Test->TestEqual(TEXT("Selected mid iron inputs"), Shot.GetBallSpeedMph(), 75.7f, 0.02f);
    const int32 FirstNumber = Shot.ShotNumber;
    Controller->InjectReplayShot();
    Monitor->GetLastShot(Shot);
    Test->TestEqual(TEXT("H repeats selected speed"), Shot.GetBallSpeedMph(), 75.7f, 0.02f);
    Test->TestEqual(TEXT("R delivers another shot"), Shot.ShotNumber, FirstNumber + 1);
    Test->TestFalse(TEXT("Bad selection rejected"), Controller->SelectReplayShot(999));
    Test->TestEqual(TEXT("Bad selection retains preset"), Controller->GetSelectedReplayShot(), 3);
    Test->TestTrue(TEXT("Wood can be reselected"), Controller->SelectReplayShot(0));
    // Diagnostics only: the trace never drives the physics.
    Mode->GetBall()->DiagnosticTrace = [Wood = Wood](const OpenFairway::FPhysicsTraceSample& Sample) { Wood->Add(Sample); };
    Controller->InjectReplayShot();
    Monitor->GetLastShot(Shot);
    Test->TestEqual(TEXT("New preset takes effect"), Shot.GetBallSpeedMph(), 114.46f, 0.01f);
    FOpenGolfPermissionTestAccess::Set(World,false);
    const int32 After = Mode->GetBall()->GetShotNumber();
    Controller->InjectReplayShot();
    Test->TestEqual(TEXT("Revoked permission prevents hits"),Mode->GetBall()->GetShotNumber(),After);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReplaySelectionTest, "UOpenGolf.Range.ReplaySelection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FVerifySelectedWoodCarry, FAutomationTestBase*, Test, TSharedRef<FlightTrace::FReturn>, Wood);

bool FVerifySelectedWoodCarry::Update()
{
    UWorld* World = GEditor->PlayWorld;
    auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
    FOpenFairwayShotResult Result;
    if (Mode && Mode->GetBall() && Mode->GetBall()->GetShotResult(Result) && Result.bLanded)
    {
        // Compared where it passes the launch height, since the range falls away; 1 yd tells a wrong replay from a right one.
        FlightTrace::FReturn Headless;
        FlightTrace::Predict(*Mode->GetBall(), Result.Launch, Headless);
        Mode->GetBall()->DiagnosticTrace = nullptr;
        Test->AddInfo(FString::Printf(TEXT("Selected wood in range: %.4f yd carry, %.4f yd to the launch height; flat-ground prediction %.4f yd"),
            Result.CarryM * OpenFairway::YardsPerMeter, Wood->DistanceYd(), Headless.DistanceYd()));
        Test->TestTrue(TEXT("The wood's flight was followed"), Wood->bFound && Headless.bFound);
        Test->TestEqual(TEXT("Game replay uses corrected low-launch flight"), Wood->DistanceYd(), Headless.DistanceYd(), 1.0f);
        return true;
    }
    if (GetCurrentRunTime() > 30.0)
    {
        Test->AddError(TEXT("Selected wood did not land within 30 seconds."));
        return true;
    }
    return false;
}

bool FReplaySelectionTest::RunTest(const FString& Parameters)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the range map."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    const TSharedRef<FlightTrace::FReturn> Wood = MakeShared<FlightTrace::FReturn>();
    ADD_LATENT_AUTOMATION_COMMAND(FVerifyReplaySelection(this, Wood));
    ADD_LATENT_AUTOMATION_COMMAND(FVerifySelectedWoodCarry(this, Wood));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
