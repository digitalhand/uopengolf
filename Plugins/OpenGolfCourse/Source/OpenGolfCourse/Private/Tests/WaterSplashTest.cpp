// SPDX-License-Identifier: MIT
// The splash a ball throws up from water: a plunge's crown, spray and jet, a skip's spray ahead, how high they rise,
// how long they fly and how far they land; the rings it starts in the Water plugin's ripple simulation; and the Niagara
// system and impulses each entry spawns.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraWorldManager.h"
#include "OpenFairwayWater.h"
#include "OpenGolfWaterEffects.h"

namespace WaterSplashTestDetail
{
    int32 ImpulseCount(AActor* Sim)
    {
        const FArrayProperty* Forces = Sim ? CastField<FArrayProperty>(OpenGolfRippleSim::FindField(Sim->GetClass(), TEXT("ImpulseForces"))) : nullptr;
        return Forces ? FScriptArrayHelper(Forces, Forces->ContainerPtrToValuePtr<void>(Sim)).Num() : -1;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSplashTest, "UOpenGolf.Course.Water.Splash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FWaterSplashTest::RunTest(const FString&)
{
    using namespace OpenGolfSplash;
    using namespace WaterSplashTestDetail;
    // A wedge falling steeply in at 12 m/s, and a drive at 40 m/s.
    const FShape Chip = ShapeFor(12.0f, false, 50.0f);
    const FShape Drive = ShapeFor(40.0f, false, 50.0f);
    TestTrue(TEXT("A plunge throws a crown, fine spray and a jet"), Chip.CrownCount >= 14 && Chip.FineSprayCount >= Chip.CrownCount &&
        Chip.JetCount >= 6 && Chip.SprayCount == 0);
    TestTrue(TEXT("A faster ball throws more, faster"), Drive.CrownCount > Chip.CrownCount && Drive.CrownSpeedCmS > Chip.CrownSpeedCmS &&
        Drive.FineSprayCount > Chip.FineSprayCount && Drive.JetSpeedCmS > Chip.JetSpeedCmS);
    TestTrue(TEXT("Its fine spray leaves faster than the crown's drops"), Chip.FineSpraySpeedCmS > Chip.CrownSpeedCmS);
    TestTrue(TEXT("Counts are held to the splash's limits"), ShapeFor(500.0f, false).CrownCount == 48 && ShapeFor(500.0f, false).JetCount == 18 &&
        ShapeFor(500.0f, false).FineSprayCount == 4 * 48 && ShapeFor(500.0f, false).MistCount == 10);
    TestTrue(TEXT("Only a fast plunge throws mist"), Chip.MistCount == 0 && Drive.MistCount > 0);
    TestTrue(TEXT("A flatter ball leans its crown further the way it travels"), ShapeFor(20.0f, false, 30.0f).Lean > ShapeFor(20.0f, false, 80.0f).Lean);
    TestTrue(TEXT("A faster ball leaves a wider froth"), Drive.FoamCm > Chip.FoamCm && Chip.FoamCm > 15.0f && Drive.FoamCm < 80.0f);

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
    TestTrue(TEXT("Drag shortens the reach below the vacuum's"), RangeCm(400, 45) < 400.0 * 400.0 / GravityCmS2 && RangeCm(400, 45) > 0.0);
    TestEqual(TEXT("A drop thrown straight up comes down where it left"), RangeCm(400, 90), 0.0, 1e-6);

    // A skip sprays ahead, low.
    const FShape Skip = ShapeFor(25.0f, true, 10.0f);
    TestTrue(TEXT("A skip sprays drops and nothing else"), Skip.SprayCount >= 6 && Skip.SprayCount < Chip.CrownCount + Chip.JetCount &&
        Skip.CrownCount == 0 && Skip.JetCount == 0 && Skip.FineSprayCount == 0 && Skip.MistCount == 0);
    TestTrue(TEXT("A skip leaves less froth than a plunge"), Skip.FoamCm < ShapeFor(25.0f, false).FoamCm);

    // The rings: the hole the ball opens pushes the surface, a weaker push downrange stretches them the way an oblique
    // ball carries the hole, and the drops' splashes land when and where FXS_WaterSplash's drops do.
    const FRipple ChipRings = RippleFor(12.0f, false, 50.0f);
    const FRipple DriveRings = RippleFor(40.0f, false, 50.0f);
    AddInfo(FString::Printf(TEXT("Chip rings: %.1f cm at %.2f, trail %.1f cm; drops within %.0f cm from %.2f s for %.2f s, %.0f/m2."),
        ChipRings.RadiusCm, ChipRings.Strength, ChipRings.TrailCm, ChipRings.DropRadiusCm, ChipRings.DropStartS, ChipRings.DropLifeS, ChipRings.DropsPerM2));
    AddInfo(FString::Printf(TEXT("Drive rings: %.1f cm at %.2f, trail %.1f cm; drops within %.0f cm from %.2f s for %.2f s, %.0f/m2."),
        DriveRings.RadiusCm, DriveRings.Strength, DriveRings.TrailCm, DriveRings.DropRadiusCm, DriveRings.DropStartS, DriveRings.DropLifeS, DriveRings.DropsPerM2));
    TestTrue(TEXT("A chip opens a hole a few ball widths across"), ChipRings.RadiusCm > 2.0 * BallRadiusCm && ChipRings.RadiusCm < 6.0 * BallRadiusCm);
    TestTrue(TEXT("A faster ball opens a wider hole and pushes harder"), DriveRings.RadiusCm > ChipRings.RadiusCm && DriveRings.Strength > ChipRings.Strength);
    TestEqual(TEXT("The first drop lands when the slowest, lowest crown drop does"), ChipRings.DropStartS,
        static_cast<float>(FlightS(0.6 * Chip.CrownSpeedCmS, 55.0)), 1e-4f);
    TestTrue(TEXT("The drops keep landing until the jet's are down"), ChipRings.DropStartS + ChipRings.DropLifeS >= 0.12 + FlightS(Chip.JetSpeedCmS, 90.0) - 1e-3);
    TestTrue(TEXT("A chip's drops land within half a metre or so"), ChipRings.DropRadiusCm > 15.0f && ChipRings.DropRadiusCm < 80.0f);
    TestTrue(TEXT("A drive's land further, within two metres or so"), DriveRings.DropRadiusCm > ChipRings.DropRadiusCm && DriveRings.DropRadiusCm < 250.0f);
    TestTrue(TEXT("An oblique ball stretches its rings downrange"), RippleFor(20.0f, false, 35.0f).TrailCm > RippleFor(20.0f, false, 70.0f).TrailCm &&
        RippleFor(20.0f, false, 35.0f).TrailStrength > 0.0f);
    TestEqual(TEXT("A ball dropping straight in does not"), RippleFor(12.0f, false, 88.0f).TrailCm, 0.0f);
    const FRipple SkipRings = RippleFor(25.0f, true, 10.0f);
    TestTrue(TEXT("A skip's touch is lighter, skids, and throws no falling drops"), SkipRings.Strength < RippleFor(25.0f, false, 45.0f).Strength &&
        SkipRings.TrailCm > 0.0f && SkipRings.DropRadiusCm == 0.0f);
    const FRipple Gentle = RippleFor(0.8f, false, 5.0f);
    TestTrue(TEXT("A ball slipping gently in only ripples"), Gentle.Strength > 0.0f && Gentle.Strength < ChipRings.Strength &&
        Gentle.TrailCm == 0.0f && Gentle.DropRadiusCm == 0.0f);

    // The simulation counts idle time in rendered frames: six seconds at the rate play runs, within reason.
    TestEqual(TEXT("It idles six seconds after the last push at 60 fps"), OpenGolfRippleSim::IdleFrames(60.0), 360);
    TestEqual(TEXT("And at 144 fps"), OpenGolfRippleSim::IdleFrames(144.0), 864);
    TestEqual(TEXT("A loading hitch counts as 30 fps"), OpenGolfRippleSim::IdleFrames(2.0), 180);

    // The plugin's ripple simulation still has the function and every field this sets, found as a packaged game finds
    // them.
    UClass* SimClass = LoadClass<AActor>(nullptr, OpenGolfRippleSim::ClassPath);
    if (TestNotNull(TEXT("The Water plugin's ripple simulation is there"), SimClass))
    {
        OpenGolfRippleSim::FBinding Binding;
        TArray<FString> Missing;
        TestTrue(TEXT("It takes every push and setting this hands it"), OpenGolfRippleSim::Bind(SimClass, Binding, Missing));
        for (const FString& Field : Missing)
            AddError(FString::Printf(TEXT("The ripple simulation has no %s"), *Field));
        TestNotNull(TEXT("It can clear its rings"), Binding.Clear);
        TestNotNull(TEXT("It keeps its pushes in ImpulseForces"), OpenGolfRippleSim::FindField(SimClass, TEXT("ImpulseForces")));
    }
    {
        OpenGolfRippleSim::FBinding Binding;
        TArray<FString> Missing;
        TestFalse(TEXT("Another class does not bind"), OpenGolfRippleSim::Bind(AActor::StaticClass(), Binding, Missing));
        TestTrue(TEXT("And says what it lacks"), Missing.Num() > 0);
    }

    // An entry in a game world spawns FXS_WaterSplash and pushes the ripple simulation.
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
        // An entry never places the simulation: placed then, it would draw nothing.
        Entry.VelocityMps = FVector(0.5, 0, -0.5);
        World->GetSubsystem<UOpenFairwayWaterSubsystem>()->OnWaterEntered.Broadcast(Entry);
        TestNull(TEXT("An entry does not place the ripple simulation"), Effects->GetRippleSim());
        TestEqual(TEXT("Nor counts rings it could not start"), Effects->GetRippleCount(), 0);
        // Play places it in a level with water; this world has none.
        AActor* Sim = Effects->EnsureRippleSim();
        TestNotNull(TEXT("The ripple simulation is placed"), Sim);
        TestEqual(TEXT("Only once"), Effects->EnsureRippleSim(), Sim);
        Entry.VelocityMps = FVector(10, 0, -8);
        Entry.AngleDeg = 38.0f;
        World->GetSubsystem<UOpenFairwayWaterSubsystem>()->OnWaterEntered.Broadcast(Entry);
        TestEqual(TEXT("The entry rang the water"), Effects->GetRippleCount(), 1);
        // The hole, the drops' splashes after it, and the push downrange.
        TestEqual(TEXT("It took three pushes"), ImpulseCount(Sim), 3);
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
        TestEqual(TEXT("But it rings the water"), Effects->GetRippleCount(), 2);
        // Far across the course, the simulated square moves to the new entry.
        Entry.Location = FVector(5000, 200, 52);
        Entry.VelocityMps = FVector(10, 0, -8);
        World->GetSubsystem<UOpenFairwayWaterSubsystem>()->OnWaterEntered.Broadcast(Entry);
        TestTrue(TEXT("The ripple simulation follows the entry"), FVector2D::Distance(FVector2D(Sim->GetActorLocation()), FVector2D(5000, 200)) < 1.0);
    }
    FNiagaraWorldManager::SetScalabilityCullingMode(ENiagaraScalabilityCullingMode::Enabled);
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    return true;
}
#endif
