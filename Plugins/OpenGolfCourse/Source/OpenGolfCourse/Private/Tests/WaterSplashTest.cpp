// SPDX-License-Identifier: MIT
// The splash a ball throws up from water: a plunge's crown and jet, a skip's spray ahead, how high they rise and how
// long they fly, and the Niagara system each entry spawns with that shape.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraWorldManager.h"
#include "OpenFairwayWater.h"
#include "OpenGolfWaterEffects.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSplashTest, "UOpenGolf.Course.Water.Splash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FWaterSplashTest::RunTest(const FString&)
{
    using namespace OpenGolfSplash;
    // A wedge falling steeply in at 12 m/s, and a drive at 40 m/s.
    const FShape Chip = ShapeFor(12.0f, false);
    const FShape Drive = ShapeFor(40.0f, false);
    TestTrue(TEXT("A plunge throws a crown and a jet"), Chip.CrownCount >= 14 && Chip.JetCount >= 4 && Chip.SprayCount == 0);
    TestTrue(TEXT("A faster ball throws more, faster"), Drive.CrownCount > Chip.CrownCount && Drive.CrownSpeedCmS > Chip.CrownSpeedCmS &&
        Drive.JetSpeedCmS > Chip.JetSpeedCmS);
    TestTrue(TEXT("Counts are held to the splash's limits"), ShapeFor(500.0f, false).CrownCount == 48 && ShapeFor(500.0f, false).JetCount == 12);

    // The crown's highest drops leave at full speed, 80 deg up.
    const double ChipHeight = RiseCm(Chip.CrownSpeedCmS, 80.0);
    const double DriveHeight = RiseCm(Drive.CrownSpeedCmS, 80.0);
    const double DriveFlight = FlightS(Drive.JetSpeedCmS, 90.0);
    AddInfo(FString::Printf(TEXT("Chip crown %.0f cm; drive crown %.0f cm, jet %.0f cm for %.2f s."), ChipHeight, DriveHeight,
        RiseCm(Drive.JetSpeedCmS, 90.0), DriveFlight));
    TestTrue(TEXT("A chip's splash rises a hand's height or so"), ChipHeight > 8 && ChipHeight < 60);
    TestTrue(TEXT("A drive's splash rises higher, under 1.5 m"), DriveHeight > ChipHeight && DriveHeight < 150);
    TestTrue(TEXT("Its drops are back within two seconds"), DriveFlight > 0.2 && DriveFlight < 2.0);
    TestTrue(TEXT("Drag shortens the rise below the vacuum's"), RiseCm(400, 90) < 400.0 * 400.0 / (2 * GravityCmS2));

    // A skip sprays ahead, low.
    const FShape Skip = ShapeFor(25.0f, true);
    TestTrue(TEXT("A skip sprays drops and nothing else"), Skip.SprayCount >= 6 && Skip.SprayCount < Chip.CrownCount + Chip.JetCount &&
        Skip.CrownCount == 0 && Skip.JetCount == 0);
    TestTrue(TEXT("A faster ball leaves larger rings"), ShapeFor(40, false).RingScale > ShapeFor(5, false).RingScale);
    TestTrue(TEXT("A skip's touch is lighter"), ShapeFor(20, true).RingScale < ShapeFor(20, false).RingScale);
    TestTrue(TEXT("Rings stay within 0..1"), ShapeFor(200, false).RingScale <= 1.0f && ShapeFor(0, true).RingScale > 0.0f);

    // An entry in a game world spawns FXS_WaterSplash.
    TestNotNull(TEXT("FXS_WaterSplash is built"), LoadObject<UNiagaraSystem>(nullptr, UOpenGolfWaterEffects::SplashSystemPath));
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("WaterSplashTest"));
    FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
    Context.SetCurrentWorld(World);
    World->InitializeActorsForPlay(FURL());
    UOpenGolfWaterEffects* Effects = World->GetSubsystem<UOpenGolfWaterEffects>();
    // Niagara culls effects by their distance from the viewer before they spawn, and this world has no viewer.
    FNiagaraWorldManager::SetScalabilityCullingMode(ENiagaraScalabilityCullingMode::Paused);
    if (TestNotNull(TEXT("Game worlds splash"), Effects))
    {
        FOpenFairwayWaterEntry Entry;
        Entry.Location = FVector(100, 200, 52);
        Entry.LevelCm = 50.0f;
        Entry.VelocityMps = FVector(10, 0, -8);
        Entry.AngleDeg = 38.0f;
        World->GetSubsystem<UOpenFairwayWaterSubsystem>()->OnWaterEntered.Broadcast(Entry);
        UNiagaraComponent* Splash = Effects->GetLastSplash();
        // Niagara makes no effects where nothing can render (a -nullrhi run): there only check the entry is handled.
        const bool bRenders = FApp::CanEverRender();
        if (!bRenders)
            AddInfo(TEXT("No renderer: the splash itself is checked only in a rendered run (ue.ps1 Test -Rendered)."));
        else if (TestNotNull(TEXT("The entry spawned a splash"), Splash))
        {
            TestEqual(TEXT("It is FXS_WaterSplash"), Splash->GetAsset()->GetPathName(), FString(UOpenGolfWaterEffects::SplashSystemPath));
            TestTrue(TEXT("At the surface below the ball"), Splash->GetComponentLocation().Equals(FVector(100, 200, 50), 0.01));
        }
        Entry.VelocityMps = FVector(0.5, 0, -0.5);
        World->GetSubsystem<UOpenFairwayWaterSubsystem>()->OnWaterEntered.Broadcast(Entry);
        TestEqual(TEXT("A ball slipping in gently does not splash"), Effects->GetSplashCount(), bRenders ? 1 : 0);
    }
    FNiagaraWorldManager::SetScalabilityCullingMode(ENiagaraScalabilityCullingMode::Enabled);
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    return true;
}
#endif
