// SPDX-License-Identifier: MIT
// Hunter Ranch's lake (an AOpenGolfWaterBody) in practice play: the ground under it is carved, a chip into it plunges and
// sinks to the bed while the camera stays above the water, and practice names the hazard, takes no penalty and tees up as
// usual. HunterRoundTest.cpp has the round's penalty stroke. A rendered run (UOpenGolf.Visual.WaterPond) captures the
// water still, splashing and rippling.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Materials/MaterialInterface.h"
#include "Tests/RenderedPlay.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "OpenFairway/Polygon.h"
#include "OpenFairwayBall.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfWaterBody.h"
#include "OpenGolfWaterWaves.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

namespace WaterHazardTestDetail
{
    /** How far in from the shore the chip lands, and how far back from it the chip is hit (cm). */
    constexpr double InFromShoreCm = 1200, BackFromShoreCm = 1000;

    /** A chip across the shore: From on level, dry ground, Target over open water straight across the edge from it. */
    struct FShoreShot
    {
        FVector2D From = FVector2D::ZeroVector;
        FVector2D Target = FVector2D::ZeroVector;
    };

    /** The first such chip along Water's outline; false when no stretch of its shore has room for one. */
    bool FindShoreShot(const AOpenGolfWaterBody& Water, const AOpenGolfTerrainArea& Terrain, FShoreShot& Out)
    {
        const TArray<FVector2D> Outline = Water.GetOutlineCm();
        for (int32 Index = 0; Index < Outline.Num(); ++Index)
        {
            const FVector2D& Shore = Outline[Index];
            const FVector2D Along = Outline[(Index + 1) % Outline.Num()] - Outline[(Index + Outline.Num() - 1) % Outline.Num()];
            FVector2D In = Along.GetSafeNormal().GetRotated(90);
            if (!OpenFairway::Polygon::Contains(Outline, Shore + In * 100))
                In = -In;
            const FShoreShot Shot{Shore - In * BackFromShoreCm, Shore + In * InFromShoreCm};
            FVector Ground, Normal;
            if (Water.HoldsWaterAt(Shot.Target) && OpenFairway::Polygon::DistanceToOutline(Outline, Shot.Target) > InFromShoreCm * 0.8
                && !OpenFairway::Polygon::Contains(Outline, Shot.From)
                && OpenFairway::Polygon::DistanceToOutline(Outline, Shot.From) > BackFromShoreCm * 0.8
                && Terrain.GroundAt(FVector(Shot.From, 0), Ground, Normal) && Normal.Z > 0.985 && Ground.Z > Water.GetLevelCm())
            {
                Out = Shot;
                return true;
            }
        }
        return false;
    }

    /** A lob from From whose carry reaches Target (world cm), for Ball's physics. */
    FOpenFairwayLaunch LobTo(const AOpenFairwayBall& Ball, FVector2D From, FVector2D Target)
    {
        const double DistanceM = FVector2D::Distance(From, Target) / 100.0;
        FOpenFairwayLaunch Shot;
        Shot.VerticalLaunchDeg = 40;
        Shot.bHasBackSpin = true;
        Shot.BackSpinRpm = 5000;
        Shot.bHasSideSpin = true;
        double Low = 5, High = 80;
        for (int32 Step = 0; Step < 24; ++Step)
        {
            Shot.BallSpeedMph = static_cast<float>((Low + High) / 2);
            (Ball.PredictShot(Shot, EOpenFairwaySurface::Fairway).CarryM < DistanceM ? Low : High) = Shot.BallSpeedMph;
        }
        return Shot;
    }

    /** Places Ball at Shot.From, aimed across the shore at Shot.Target. */
    void PlaceOnBank(AOpenFairwayBall& Ball, const AOpenGolfWaterBody& Water, const FShoreShot& Shot)
    {
        const FVector2D Line = Shot.Target - Shot.From;
        Ball.PlaceAt(FVector(Shot.From, Water.GetLevelCm() + 2000));
        Ball.AimYawDeg = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Line.Y, Line.X)));
    }
}

class FVerifyWaterHazard : public IAutomationLatentCommand
{
public:
    explicit FVerifyWaterHazard(FAutomationTestBase* InTest)
        : Test(InTest) {}

    virtual bool Update() override
    {
        using namespace WaterHazardTestDetail;
        if (GetCurrentRunTime() > 90.0)
        {
            Test->AddError(FString::Printf(TEXT("Timed out at stage %d."), Stage));
            return true;
        }
        UWorld* World = GEditor->PlayWorld;
        auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        auto* Controller = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
        AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
        if (!World || !World->HasBegunPlay() || !Mode || !Mode->GetRange() || !Mode->GetRange()->Terrain || !Ball || !Controller)
            return false;
        FOpenFairwayShotResult Result;
        const bool bHasResult = Ball->GetShotResult(Result);

        if (Stage == 0)
        {
            const AOpenGolfWaterBody* Pond = nullptr;
            for (TActorIterator<AOpenGolfWaterBody> It(World); It && !Pond; ++It)
                Pond = *It;
            FShoreShot Chip;
            if (!Test->TestNotNull(TEXT("Hunter Ranch has its lake"), Pond) ||
                !Test->TestTrue(TEXT("The shore has room for a chip"), FindShoreShot(*Pond, *Mode->GetRange()->Terrain, Chip)))
                return true;
            Level = Pond->GetLevelCm();
            const FVector2D Target = Chip.Target;
            // The bed out from the shore is carved well below the surface.
            FHitResult Bed;
            World->LineTraceSingleByChannel(Bed, FVector(Target, Level + 1000), FVector(Target, Level - 5000), AUOpenGolfBall::ContactChannel,
                FCollisionQueryParams(SCENE_QUERY_STAT(WaterHazardBed), false, Ball));
            Test->TestTrue(FString::Printf(TEXT("The bed is carved under the water (%.0f cm below)"), Level - Bed.ImpactPoint.Z),
                Bed.bBlockingHit && Bed.ImpactPoint.Z < Level - 50);
            PlaceOnBank(*Ball, *Pond, Chip);
            const FOpenFairwayLaunch Shot = LobTo(*Ball, Chip.From, Target);
            Test->AddInfo(FString::Printf(TEXT("Chipping %.1f m into the lake at %.1f mph."), FVector2D::Distance(Chip.From, Target) / 100, Shot.BallSpeedMph));
            Test->TestTrue(TEXT("The chip is hit"), Ball->Launch(Shot));
            ++Stage;
            return false;
        }
        if (Stage == 1)
        {
            // Under the water, the camera holds above the surface.
            if (Ball->IsInWater())
            {
                bSawInWater = true;
                if (Controller->PlayerCameraManager)
                    LowestCameraZ = FMath::Min(LowestCameraZ, Controller->PlayerCameraManager->GetCameraLocation().Z);
            }
            if (!bHasResult || !Result.bAtRest)
                return false;
            Test->TestTrue(TEXT("The chip went into the water"), Result.bInWater && bSawInWater);
            Test->TestTrue(TEXT("It splashed in at the surface"), FMath::IsNearlyEqual(Result.WaterEntryLocation.Z, Level + 2.135, 1.0));
            Test->TestTrue(TEXT("It sank below the surface"), Ball->GetActorLocation().Z < Level - 10);
            Test->TestTrue(FString::Printf(TEXT("The camera stayed above the water (lowest %.0f cm over it)"), LowestCameraZ - Level),
                LowestCameraZ > Level);
            Test->TestEqual(TEXT("Practice names the hazard"), Mode->GetRecentPenalty(), EGolfPenalty::Water);
            Test->TestEqual(TEXT("As a water hazard"), OpenGolfPlay::HazardName(Mode->GetRecentPenalty()).ToString(), FString(TEXT("Water Hazard")));
            Test->TestTrue(TEXT("Practice is not a round: no penalty stroke"), Mode->GetPlayMode() != EOpenGolfPlayMode::Hole || Mode->IsPractice());
            RestedAt = World->GetTimeSeconds();
            ++Stage;
            return false;
        }
        if (World->GetTimeSeconds() < RestedAt + AUOpenGolfGameMode::ResetDelayS + 0.5)
            return false;
        Test->TestEqual(TEXT("The ball tees up again as usual"), FVector::Dist2D(Ball->GetActorLocation(), Mode->GetRange()->GetTeeLocation()), 0.0, 1.0);
        Test->TestFalse(TEXT("Out of the water"), Ball->IsInWater());
        return true;
    }

private:
    FAutomationTestBase* Test;
    int32 Stage = 0;
    double Level = 0;
    double RestedAt = 0;
    double LowestCameraZ = TNumericLimits<double>::Max();
    bool bSawInWater = false;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRangeWaterHazardTest, "UOpenGolf.Range.WaterHazard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRangeWaterHazardTest::RunTest(const FString& Parameters)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::HunterRanch, false, true))
    {
        AddError(TEXT("Could not load Hunter Ranch's map."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FVerifyWaterHazard>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

// The lake seen from its bank: still, then a chip's splash close up as it rises, falls and rings out; the same chip from
// about as far as the shot camera holds, and once more on the waves of a 9 m/s wind; then its whole shore from above,
// under it, at the waterline, in the wind and close along its shore. Saved under Saved/Screenshots/WaterPond for
// checking by eye.
class FCaptureWaterPond : public IAutomationLatentCommand
{
public:
    explicit FCaptureWaterPond(FAutomationTestBase* InTest)
        : Test(InTest) {}

    virtual bool Update() override
    {
        using namespace WaterHazardTestDetail;
        if (GetCurrentRunTime() > 150.0)
        {
            Test->AddError(FString::Printf(TEXT("Timed out at stage %d."), Stage));
            return true;
        }
        UWorld* World = GEditor->PlayWorld;
        auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        auto* Controller = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
        AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
        const TSharedPtr<SWindow> Window = World && World->GetGameViewport() ? World->GetGameViewport()->GetWindow() : nullptr;
        if (!Mode || !Controller || !Ball || !Mode->GetRange() || !Mode->GetRange()->Terrain || !Window)
            return false;
        if (!Pond.IsValid())
        {
            for (TActorIterator<AOpenGolfWaterBody> It(World); It && !Pond.IsValid(); ++It)
                Pond = *It;
            if (!Test->TestTrue(TEXT("Hunter Ranch has its lake"), Pond.IsValid()) ||
                !Test->TestTrue(TEXT("The shore has room for a chip"), FindShoreShot(*Pond, *Mode->GetRange()->Terrain, Chip)))
                return true;
            const FVector2D Target = Chip.Target;
            FHitResult Bed;
            World->LineTraceSingleByChannel(Bed, FVector(Target, Pond->GetLevelCm() + 1000), FVector(Target, Pond->GetLevelCm() - 5000),
                AUOpenGolfBall::ContactChannel, FCollisionQueryParams(SCENE_QUERY_STAT(WaterPondBed), false, Ball));
            const double DepthCm = Pond->GetLevelCm() - Bed.ImpactPoint.Z;
            UnderCm = FMath::Min(100.0, DepthCm / 2);
            Test->AddInfo(FString::Printf(TEXT("Lake level %.1f cm; bed %.1f cm under it; %d lakes draw it."), Pond->GetLevelCm(),
                DepthCm, Pond->GetLakes().Num()));
            const FVector2D Side = (Chip.From - Target).GetSafeNormal().GetRotated(35);
            Camera = World->SpawnActor<ACameraActor>();
            Camera->GetCameraComponent()->SetFieldOfView(50);
            Camera->GetCameraComponent()->bConstrainAspectRatio = false;
            // About where the line of sight crosses the shore.
            Eye = FVector(Target + Side * (InFromShoreCm + 300), Pond->GetLevelCm() + 220);
            Camera->SetActorLocationAndRotation(Eye, (FVector(Target, Pond->GetLevelCm()) - Eye).Rotation());
            ReadyAt = GetCurrentRunTime() + 5;
        }
        const FVector2D Target = Chip.Target;
        // Hold the view on the lake whatever the shot camera does.
        if (Controller->GetViewTarget() != Camera.Get())
            Controller->SetViewTarget(Camera.Get());
        if (GetCurrentRunTime() < ReadyAt)
            return false;
        const TSharedRef<SWindow> Root = Window.ToSharedRef();
        auto Capture = [&](const TCHAR* Name)
        {
            RenderedPlay::SaveWindowPng(*Test, Root, FString::Printf(TEXT("WaterPond/%s.png"), Name));
            Test->AddInfo(FString::Printf(TEXT("Water: Saved/Screenshots/WaterPond/%s.png"), Name));
        };
        switch (Stage)
        {
        case 0:
            Capture(TEXT("still"));
            break;
        case 1:
            PlaceOnBank(*Ball, *Pond, Chip);
            Test->TestTrue(TEXT("The chip is hit"), Ball->Launch(LobTo(*Ball, Chip.From, Target)));
            break;
        case 2:
            if (!Ball->IsInWater())
                return false;
            EnteredAt = GetCurrentRunTime();
            {
                // Close on the entry, low over the water, for the splash as it rises and falls.
                const FVector Entry = Ball->GetWaterEntryLocation();
                const FVector Toward = FVector(FVector2D(Eye) - FVector2D(Entry), 0).GetSafeNormal();
                const FVector Close = FVector(Entry.X, Entry.Y, Pond->GetLevelCm()) + Toward * 380 + FVector(0, 0, 70);
                Camera->SetActorLocationAndRotation(Close, (FVector(Entry.X, Entry.Y, Pond->GetLevelCm() + 25) - Close).Rotation());
            }
            break;
        case 3:
        {
            // The spray and crown leaving, the jet rising, the drops falling back and ringing the water, the froth
            // fading and the rings spreading out.
            static const double Times[] = {0.03, 0.08, 0.15, 0.3, 0.6, 1.0, 2.5, 5.0};
            if (!CaptureSeries(TEXT("splash"), Times, UE_ARRAY_COUNT(Times), Capture))
                return false;
            break;
        }
        case 4:
            // The same chip again, seen from about as far as the shot camera holds.
            if (const int32 Hit = ChipAgain(*Ball); Hit <= 0)
                return Hit < 0;
            break;
        case 5:
            if (!Ball->IsInWater())
                return false;
            EnteredAt = GetCurrentRunTime();
            AimAtEntry(*Ball, 1500, 260);
            break;
        case 6:
        {
            static const double Times[] = {0.15, 0.6, 2.5};
            if (!CaptureSeries(TEXT("far"), Times, UE_ARRAY_COUNT(Times), Capture))
                return false;
            // Once more in a 9 m/s wind: the rings on the waves it raises.
            UOpenGolfWaterWaves::PreviewWind(Pond.Get(), FVector2D(9, 0));
            break;
        }
        case 7:
            if (const int32 Hit = ChipAgain(*Ball); Hit <= 0)
                return Hit < 0;
            break;
        case 8:
            if (!Ball->IsInWater())
                return false;
            EnteredAt = GetCurrentRunTime();
            AimAtEntry(*Ball, 600, 120);
            break;
        case 9:
        {
            static const double Times[] = {0.6, 2.0};
            if (!CaptureSeries(TEXT("wind9_splash"), Times, UE_ARRAY_COUNT(Times), Capture))
                return false;
            UOpenGolfWaterWaves::PreviewWind(Pond.Get(), FVector2D::ZeroVector);
            Camera->SetActorLocationAndRotation(Eye, (FVector(Target, Pond->GetLevelCm()) - Eye).Rotation());
            ReadyAt = GetCurrentRunTime() + 0.2;
            break;
        }
        case 10:
        {
            // High over the same bank, looking down on the whole shore.
            const FBox2D Bounds(Pond->GetOutlineCm());
            const FVector Middle(Bounds.GetCenter(), Pond->GetLevelCm());
            const FVector Back = FVector(FVector2D(Eye) - Bounds.GetCenter(), 0).GetSafeNormal();
            // Far enough back and up for the 50 degree view to hold the whole lake.
            const double RadiusCm = Bounds.GetExtent().GetMax();
            const FVector High = Middle + Back * RadiusCm * 1.4 + FVector(0, 0, RadiusCm * 1.7);
            Camera->SetActorLocationAndRotation(High, (Middle - High).Rotation());
            ReadyAt = GetCurrentRunTime() + 1;
            break;
        }
        case 11:
            Capture(TEXT("above"));
            break;
        case 12:
        {
            // A metre under the surface (halfway down where it is shallower), looking up across it toward the bank: the water's haze,
            // the underside of the surface (Snell's window overhead, a mirror past it) and light on the bed.
            const FVector Under(Target, Pond->GetLevelCm() - UnderCm);
            const FVector Toward = FVector(FVector2D(Eye) - Target, 0).GetSafeNormal();
            Camera->SetActorLocationAndRotation(Under, FRotator(25, Toward.Rotation().Yaw, 0));
            ReadyAt = GetCurrentRunTime() + 1;
            break;
        }
        case 13:
            Capture(TEXT("underwater"));
            break;
        case 14:
        {
            // Half in: the picture splits along the waterline.
            const FVector Waterline(Target, Pond->GetLevelCm() + 2);
            const FVector Toward = FVector(FVector2D(Eye) - Target, 0).GetSafeNormal();
            Camera->SetActorLocationAndRotation(Waterline, FRotator(-8, Toward.Rotation().Yaw, 0));
            ReadyAt = GetCurrentRunTime() + 1;
            break;
        }
        case 15:
            Capture(TEXT("waterline"));
            break;
        case 16:
            // Back on the bank with a 9 m/s wind across the lake: ripples and small waves running downwind.
            UOpenGolfWaterWaves::PreviewWind(Pond.Get(), FVector2D(9, 0));
            Camera->SetActorLocationAndRotation(Eye, (FVector(Target, Pond->GetLevelCm()) - Eye).Rotation());
            ReadyAt = GetCurrentRunTime() + 2;
            break;
        case 17:
            Capture(TEXT("wind9"));
            UOpenGolfWaterWaves::PreviewWind(Pond.Get(), FVector2D::ZeroVector);
            break;
        case 18:
        {
            // Close along the shore nearest the bank camera, where the water meets the ground.
            const TArray<FVector2D>& Edge = Pond->GetFilledEdges().IsEmpty() ? Pond->GetOutlineCm() : Pond->GetFilledEdges()[0].PointsCm;
            FVector2D Shore = Edge[0];
            for (const FVector2D& Point : Edge)
                if (FVector2D::DistSquared(Point, FVector2D(Eye)) < FVector2D::DistSquared(Shore, FVector2D(Eye)))
                    Shore = Point;
            const FVector2D Out = (Shore - Target).GetSafeNormal();
            const FVector At(Shore + Out * 250 + Out.GetRotated(90) * 150, Pond->GetLevelCm() + 110);
            Camera->SetActorLocationAndRotation(At, (FVector(Shore - Out * 150, Pond->GetLevelCm()) - At).Rotation());
            ReadyAt = GetCurrentRunTime() + 1;
            break;
        }
        case 19:
            Capture(TEXT("shore"));
            break;
        default:
            return true;
        }
        ++Stage;
        return false;
    }

private:
    /** Captures Name_<n> at each of Times (s after the entry); true once the last is taken. */
    bool CaptureSeries(const TCHAR* Name, const double* Times, int32 Count, TFunctionRef<void(const TCHAR*)> Capture)
    {
        if (GetCurrentRunTime() < EnteredAt + Times[SplashFrame])
            return false;
        Capture(*FString::Printf(TEXT("%s_%d"), Name, SplashFrame));
        if (++SplashFrame < Count)
            return false;
        SplashFrame = 0;
        return true;
    }

    /**
     * Chips into the lake again from its bank once practice has teed the ball up after the last one (or it is clearly
     * not going to): 1 once hit, 0 while waiting, -1 if the shot was refused.
     */
    int32 ChipAgain(AOpenFairwayBall& Ball)
    {
        if (Ball.IsInWater() && GetCurrentRunTime() < EnteredAt + 12.0)
            return 0;
        WaterHazardTestDetail::PlaceOnBank(Ball, *Pond, Chip);
        return Test->TestTrue(TEXT("The chip is hit again"), Ball.Launch(WaterHazardTestDetail::LobTo(Ball, Chip.From, Chip.Target))) ? 1 : -1;
    }

    /** Puts the camera Back cm from the ball's entry, toward the bank camera, Up cm over the water, looking at it. */
    void AimAtEntry(const AOpenFairwayBall& Ball, double Back, double Up)
    {
        const FVector Entry = Ball.GetWaterEntryLocation();
        const FVector Toward = FVector(FVector2D(Eye) - FVector2D(Entry), 0).GetSafeNormal();
        const FVector At = FVector(Entry.X, Entry.Y, Pond->GetLevelCm()) + Toward * Back + FVector(0, 0, Up);
        Camera->SetActorLocationAndRotation(At, (FVector(Entry.X, Entry.Y, Pond->GetLevelCm() + 20) - At).Rotation());
    }

    FAutomationTestBase* Test;
    TWeakObjectPtr<AOpenGolfWaterBody> Pond;
    TWeakObjectPtr<ACameraActor> Camera;
    WaterHazardTestDetail::FShoreShot Chip;
    double UnderCm = 100;
    FVector Eye = FVector::ZeroVector;
    int32 Stage = 0;
    double ReadyAt = 0;
    double EnteredAt = 0;
    int32 SplashFrame = 0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterPondVisualTest, "UOpenGolf.Visual.WaterPond",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FWaterPondVisualTest::RunTest(const FString& Parameters)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::HunterRanch, false, true))
    {
        AddError(TEXT("Could not load Hunter Ranch's map."));
        return false;
    }
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<RenderedPlay::FStartInWindow>());
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCaptureWaterPond>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
