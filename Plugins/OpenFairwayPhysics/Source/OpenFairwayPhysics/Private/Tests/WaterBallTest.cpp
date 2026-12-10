// SPDX-License-Identifier: MIT
// The ball actor meeting registered water on flat test ground: plunging and sinking to the bed, rolling in over the edge,
// rolling through a puddle and out, skipping, and flying over water untouched. The water core alone is WaterCoreTest.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenFairwayWater.h"
#include "OpenFairway/GolfPhysics.h"
#include "Tests/AutomationCommon.h"

namespace WaterBallTestDetail
{
    constexpr float BallRadiusCm = OpenFairway::GolfPhysics::Radius * 100.0f;

    /** Level ground with its top at Z = 0, 400 m downrange and 120 m across. */
    void AddGround(UWorld& World)
    {
        const FTransform Transform(FRotator::ZeroRotator, FVector(19500, 0, -50), FVector(410, 120, 1));
        auto* Actor = World.SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Transform);
        UStaticMeshComponent* Ground = Actor->GetStaticMeshComponent();
        Ground->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        Ground->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
    }

    /** Water over X from FromM to ToM downrange, 60 m across, its surface LevelCm above the ground. */
    FOpenFairwayWaterVolume Lake(float FromM, float ToM, double LevelCm)
    {
        FOpenFairwayWaterVolume Volume;
        Volume.OutlineCm = {{FromM * 100.0, -3000.0}, {ToM * 100.0, -3000.0}, {ToM * 100.0, 3000.0}, {FromM * 100.0, 3000.0}};
        Volume.LevelCm = LevelCm;
        return Volume;
    }

    FOpenFairwayLaunch Launch(float SpeedMph, float VlaDeg, float BackSpinRpm)
    {
        FOpenFairwayLaunch Launch;
        Launch.BallSpeedMph = SpeedMph;
        Launch.VerticalLaunchDeg = VlaDeg;
        Launch.bHasBackSpin = true;
        Launch.BackSpinRpm = BackSpinRpm;
        Launch.bHasSideSpin = true;
        Launch.SideSpinRpm = 0.0f;
        return Launch;
    }

    struct FPlayed
    {
        FOpenFairwayShotResult Result;
        FVector Rest = FVector::ZeroVector;
        TArray<FOpenFairwayWaterEntry> Entries;
    };

    /** Hits the shot from the origin and steps the ball at 60 fps until it rests. */
    FPlayed Play(UWorld& World, AOpenFairwayBall& Ball, const FOpenFairwayLaunch& Shot)
    {
        FPlayed Played;
        UOpenFairwayWaterSubsystem* Water = World.GetSubsystem<UOpenFairwayWaterSubsystem>();
        const FDelegateHandle Listener = Water->OnWaterEntered.AddLambda([&Played](const FOpenFairwayWaterEntry& Entry) { Played.Entries.Add(Entry); });
        Ball.PlaceAt(FVector(0, 0, 50));
        Ball.Launch(Shot);
        for (int32 Step = 0; Ball.IsMoving() && Step < 7200; ++Step)
            Ball.Tick(1.0f / 60.0f);
        Ball.GetShotResult(Played.Result);
        Played.Rest = Ball.GetActorLocation();
        Water->OnWaterEntered.Remove(Listener);
        return Played;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterBallTest, "UOpenGolf.Physics.Water.Ball",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterBallTest::RunTest(const FString& Parameters)
{
    using namespace WaterBallTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    AddGround(World);
    Wrapper.TickTestWorld(1.0f / 60.0f);
    UOpenFairwayWaterSubsystem* Water = World.GetSubsystem<UOpenFairwayWaterSubsystem>();
    if (!TestNotNull(TEXT("Preview worlds have the water registry"), Water))
    {
        Wrapper.DestroyTestWorld(false);
        return false;
    }
    AOpenFairwayBall* Ball = World.SpawnActor<AOpenFairwayBall>();
    const FOpenFairwayLaunch Iron = Launch(100.0f, 20.0f, 6000.0f);

    // Dry, then the same shot with water far off and with water it flies over: nothing changes.
    const FPlayed Dry = Play(World, *Ball, Iron);
    const float CarryM = Dry.Result.CarryM;
    TestTrue(FString::Printf(TEXT("The dry iron carries (%.1f m)"), CarryM), CarryM > 60.0f && !Dry.Result.bInWater);
    {
        const int32 Far = Water->Register(Lake(1000.0f, 1100.0f, 50.0));
        const int32 Under = Water->Register(Lake(20.0f, CarryM - 15.0f, 1.0));
        const FPlayed Over = Play(World, *Ball, Iron);
        TestEqual(TEXT("Water it flies over does not touch the carry"), Over.Result.CarryM, Dry.Result.CarryM);
        TestEqual(TEXT("Nor the total"), Over.Result.TotalM, Dry.Result.TotalM);
        TestTrue(TEXT("Nor where it rests"), Over.Rest.Equals(Dry.Rest, 1e-3));
        TestTrue(TEXT("Nor does it report water"), !Over.Result.bInWater && Over.Result.WaterSkips == 0 && Over.Entries.IsEmpty());
        Water->Unregister(Far);
        Water->Unregister(Under);
    }

    // Into a lake 50 cm deep where it would have landed: it plunges at the surface, sinks and rests on the bed.
    {
        const int32 Pond = Water->Register(Lake(CarryM - 20.0f, CarryM + 30.0f, 50.0));
        const FPlayed Wet = Play(World, *Ball, Iron);
        TestTrue(TEXT("The ball is in the water"), Wet.Result.bInWater && Ball->IsInWater());
        TestTrue(TEXT("It came to rest"), Wet.Result.bAtRest && Wet.Result.TerminationReason == EOpenFairwayShotTermination::Rest);
        TestEqual(TEXT("It splashed in at the surface"), Wet.Result.WaterEntryLocation.Z, 50.0 + BallRadiusCm, 0.1);
        TestTrue(TEXT("It rests on the bed, under the water"), FMath::IsNearlyEqual(Wet.Rest.Z, BallRadiusCm, 1.0) && Wet.Rest.X > Wet.Result.WaterEntryLocation.X);
        TestTrue(TEXT("Carry ends at the splash, a little short of the dry landing"), Wet.Result.CarryM < CarryM && Wet.Result.CarryM > CarryM - 2.0f);
        TestTrue(TEXT("It slowed within a metre and a half of the splash"), FVector::Dist2D(Wet.Rest, Wet.Result.WaterEntryLocation) < 150.0);
        TestTrue(TEXT("One plunge was reported, with its water"), Wet.Entries.Num() == 1 && !Wet.Entries[0].bSkipped &&
            FMath::IsNearlyEqual(Wet.Entries[0].LevelCm, 50.0f) && Wet.Entries[0].AngleDeg > 17.0f);
        Water->Unregister(Pond);
    }

    // A putt rolling over the water's edge goes in there, however it got under the surface.
    {
        const int32 Edge = Water->Register(Lake(2.0f, 10.0f, 1.0));
        const FPlayed Rolled = Play(World, *Ball, Launch(10.0f, 0.0f, 0.0f));
        TestTrue(TEXT("The putt rolls into the water"), Rolled.Result.bInWater && Rolled.Result.bEnteredWater && Rolled.Entries.Num() == 1);
        TestEqual(TEXT("At the edge"), Rolled.Result.WaterEntryLocation.X, 200.0, 0.5);
        Water->Unregister(Edge);
    }

    // A putt through a puddle 1 cm deep wades it, slower, and comes out the far side dry.
    {
        const FPlayed Putt = Play(World, *Ball, Launch(10.0f, 0.0f, 0.0f));
        const int32 Puddle = Water->Register(Lake(1.0f, 1.5f, 1.0));
        const FPlayed Through = Play(World, *Ball, Launch(10.0f, 0.0f, 0.0f));
        TestTrue(FString::Printf(TEXT("The putt rolls past the puddle (%.2f m)"), Putt.Result.TotalM), Putt.Result.TotalM > 2.0f);
        TestTrue(TEXT("Through it, the water was met"), Through.Result.bEnteredWater && Through.Entries.Num() == 1);
        TestTrue(TEXT("But the ball is not in it"), !Through.Result.bInWater && Through.Rest.X > 150.0 + BallRadiusCm);
        TestTrue(FString::Printf(TEXT("The water slowed it (%.2f m against %.2f m)"), Through.Result.TotalM, Putt.Result.TotalM),
            Through.Result.TotalM < Putt.Result.TotalM - 0.05f);
        Water->Unregister(Puddle);
    }

    // A low, fast line drive meets a long lake flat enough to skip, then sinks.
    {
        const int32 Long = Water->Register(Lake(10.0f, 395.0f, 1.0));
        const FPlayed Skimmed = Play(World, *Ball, Launch(120.0f, 2.0f, 1500.0f));
        const float FirstAngle = Skimmed.Entries.IsEmpty() ? -1.0f : Skimmed.Entries[0].AngleDeg;
        TestTrue(FString::Printf(TEXT("It skips at least once (%d skips, first at %.1f deg)"), Skimmed.Result.WaterSkips, FirstAngle),
            Skimmed.Result.WaterSkips >= 1 && Skimmed.Entries[0].bSkipped);
        TestTrue(TEXT("Then it sinks"), Skimmed.Result.bInWater && Skimmed.Entries.Num() == Skimmed.Result.WaterSkips + 1 && !Skimmed.Entries.Last().bSkipped);
        TestTrue(TEXT("Its carry is the first touch, not the plunge"),
            Skimmed.Result.CarryM < Skimmed.Result.WaterEntryLocation.X / 100.0f - 1.0f);
        Water->Unregister(Long);
    }

    // Placed again, it is dry and plays as before.
    const FPlayed Again = Play(World, *Ball, Iron);
    TestTrue(TEXT("A new shot starts dry"), !Again.Result.bInWater && FMath::IsNearlyEqual(Again.Result.TotalM, Dry.Result.TotalM));
    Ball->Destroy();
    Wrapper.DestroyTestWorld(false);
    return true;
}

#endif
