// SPDX-License-Identifier: MIT
// The view never goes under the terrain: following a drive or a shot off a steep slope, gliding to the next hole's tee, or
// from any other camera (AUOpenGolfCameraManager). Heights are read from the terrain definition, not from the query the
// cameras use.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "CourseRoundChecks.h"
#include "FileHelpers.h"
#include "TestCourses.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "UOpenGolfPlayerController.h"

namespace CameraTerrainTestDetail
{
    double GroundZ(const AOpenGolfTerrainArea& Terrain, const FVector& World)
    {
        const FTransform& ToWorld = Terrain.GetActorTransform();
        const FVector Local = ToWorld.InverseTransformPosition(World);
        return ToWorld.TransformPosition(FVector(Local.X, Local.Y, Terrain.Definition->HeightAt(FVector2D(Local) / 100.0) * 100.0)).Z;
    }

    /** Tracks how close the final view comes to the ground. */
    struct FLowestView
    {
        double ClearanceCm = TNumericLimits<double>::Max();
        FVector At = FVector::ZeroVector;

        void Sample(const AUOpenGolfGameMode& Mode, const APlayerController& Player)
        {
            const FVector Eye = Player.PlayerCameraManager->GetCameraLocation();
            const double Clearance = Eye.Z - GroundZ(*Mode.GetRange()->Terrain, Eye);
            if (Clearance < ClearanceCm)
            {
                ClearanceCm = Clearance;
                At = Eye;
            }
        }

        void Check(FAutomationTestBase& Test, const FString& What)
        {
            Test.TestTrue(FString::Printf(TEXT("%s: the view stays above the terrain (lowest %.0f cm over it, at %s)"),
                *What, ClearanceCm, *At.ToCompactString()), ClearanceCm > 5.0);
            *this = FLowestView();
        }
    };

    /** A spot within 300 m of the tee whose ground, 7 m behind it, is over 1.6 m higher: the follow view's spot is buried. */
    bool FindDownhillLie(const AUOpenGolfGameMode& Mode, FVector& Spot, float& AimYaw)
    {
        const AOpenGolfTerrainArea& Terrain = *Mode.GetRange()->Terrain;
        const FVector Tee = Mode.GetRange()->GetTeeLocation();
        double BestRise = 160.0;
        for (double X = -30000; X <= 30000; X += 500)
            for (double Y = -30000; Y <= 30000; Y += 500)
            {
                const FVector At = Tee + FVector(X, Y, 0);
                const double Z = GroundZ(Terrain, At);
                for (float Yaw = 0; Yaw < 360; Yaw += 45)
                {
                    const double Rise = GroundZ(Terrain, At - FRotator(0, Yaw, 0).Vector() * 700) - Z;
                    if (Rise > BestRise && Rise < 400)
                    {
                        BestRise = Rise;
                        Spot = FVector(At.X, At.Y, Z);
                        AimYaw = Yaw;
                    }
                }
            }
        return BestRise > 160.0;
    }

    class FWatchRange : public IAutomationLatentCommand
    {
    public:
        explicit FWatchRange(FAutomationTestBase& InTest) : Test(InTest) {}

        virtual bool Update() override
        {
            if (GetCurrentRunTime() > 180)
            {
                Test.AddError(FString::Printf(TEXT("Timed out at stage %d."), Stage));
                return true;
            }
            AUOpenGolfGameMode* Mode = CourseRoundChecks::PlayingMode();
            auto* Player = Mode ? Cast<AUOpenGolfPlayerController>(Mode->GetWorld()->GetFirstPlayerController()) : nullptr;
            if (!Player || !Player->PlayerCameraManager)
                return false;
            AOpenFairwayBall* Ball = Mode->GetBall();
            const double Now = Mode->GetWorld()->GetTimeSeconds();
            FOpenFairwayLaunch Drive;
            Drive.BallSpeedMph = 165;
            Drive.VerticalLaunchDeg = 12;
            Drive.bHasBackSpin = Drive.bHasSideSpin = true;
            Drive.BackSpinRpm = 2600;
            switch (Stage)
            {
            case 0:
                Test.TestTrue(TEXT("The drive is hit"), Ball->Launch(Drive));
                ++Stage;
                return false;
            case 1:
            case 4:
                Lowest.Sample(*Mode, *Player);
                if (Ball->IsMoving())
                    return false;
                RestedAt = Now;
                ++Stage;
                return false;
            case 2:
            case 5:
                // The rest, the re-tee and the glide back.
                Lowest.Sample(*Mode, *Player);
                if (Now < RestedAt + AUOpenGolfGameMode::ResetDelayS + 3.0)
                    return false;
                Lowest.Check(Test, Stage == 2 ? TEXT("Drive") : TEXT("Shot off a downhill lie"));
                ++Stage;
                return false;
            case 3:
            {
                FVector Spot;
                float Yaw = 0;
                if (!Test.TestTrue(TEXT("The range has a steep slope"), FindDownhillLie(*Mode, Spot, Yaw)))
                    return true;
                Ball->PlaceAt(Spot + FVector(0, 0, 200));
                Ball->AimYawDeg = Yaw;
                FOpenFairwayLaunch Chip;
                Chip.BallSpeedMph = 12;
                Chip.VerticalLaunchDeg = 20;
                Test.TestTrue(TEXT("The chip is hit"), Ball->Launch(Chip));
                ++Stage;
                return false;
            }
            case 6:
            {
                auto* Buried = Mode->GetWorld()->SpawnActor<ACameraActor>();
                FVector At = Mode->GetRange()->GetTeeLocation() + FVector(3000, 0, 0);
                At.Z = GroundZ(*Mode->GetRange()->Terrain, At) - 500;
                Buried->SetActorLocation(At);
                Player->SetViewTarget(Buried);
                RestedAt = Now;
                ++Stage;
                return false;
            }
            default:
                if (Now < RestedAt + 0.5)
                    return false;
                Lowest.Sample(*Mode, *Player);
                Lowest.Check(Test, TEXT("A camera placed underground"));
                return true;
            }
        }

    private:
        FAutomationTestBase& Test;
        FLowestView Lowest;
        int32 Stage = 0;
        double RestedAt = 0;
    };

    /** Holes out on each hole of First to Last from beside its cup and watches the view until it has settled at the next tee. */
    class FWatchHoleChanges : public IAutomationLatentCommand
    {
    public:
        FWatchHoleChanges(FAutomationTestBase& InTest, int32 InFirst, int32 InLast) : Test(InTest), First(InFirst), Last(InLast) {}

        virtual bool Update() override
        {
            if (GetCurrentRunTime() > 400)
            {
                Test.AddError(FString::Printf(TEXT("Timed out after %d holes."), Holed));
                return true;
            }
            AUOpenGolfGameMode* Mode = CourseRoundChecks::PlayingMode();
            auto* Player = Mode ? Cast<AUOpenGolfPlayerController>(Mode->GetWorld()->GetFirstPlayerController()) : nullptr;
            if (!Player || !Player->PlayerCameraManager)
                return false;
            const auto* Course = LoadObject<UGolfCourseDefinition>(nullptr, TestCourses::HunterPath);
            if (!Test.TestNotNull(TEXT("Course loads"), Course))
                return true;
            const double Now = Mode->GetWorld()->GetTimeSeconds();
            if (!bStarted)
            {
                OpenGolfPlay::FOpenGolfRoundSetup Setup = Mode->GetRoundSetup();
                Setup.Holes.Reset();
                for (int32 Hole = First; Hole <= Last; ++Hole)
                    Setup.Holes.Add(Hole);
                Mode->SetPlayMode(EOpenGolfPlayMode::Hole, Course, &Setup);
                bStarted = true;
                SettledAt = Now + 1;
                return false;
            }
            if (Holed > 0)
                Lowest.Sample(*Mode, *Player);
            if (Mode->GetHoleNumber() != Course->ScorecardNumber(First - 1 + Holed))
            {
                // The glide takes 2 s from when the next hole starts.
                SettledAt = Now + 2.5;
                return false;
            }
            if (Now < SettledAt)
                return false;
            if (Holed > 0)
                Lowest.Check(Test, FString::Printf(TEXT("Hole %d to %d"), First + Holed - 1, First + Holed));
            if (Holed == Last - First)
                return true;
            Mode->GetBall()->PlaceAt(Mode->GetCupLocation() + FVector(-100, 0, 50));
            FOpenFairwayShotResult Rest;
            Rest.ShotNumber = ++Holed;
            Rest.bHoled = true;
            Mode->GetBall()->OnBallAtRest.Broadcast(Rest);
            return false;
        }

    private:
        FAutomationTestBase& Test;
        FLowestView Lowest;
        int32 First;
        int32 Last;
        bool bStarted = false;
        int32 Holed = 0;
        double SettledAt = 0;
    };
} // namespace CameraTerrainTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCameraTerrainRangeTest, "UOpenGolf.Camera.AboveTerrain.Range",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCameraTerrainRangeTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the range map."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<CameraTerrainTestDetail::FWatchRange>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

namespace CameraTerrainTestDetail
{
    bool WatchHoles(FAutomationTestBase& Test, int32 First, int32 Last)
    {
        if (!FEditorFileUtils::LoadMap(TestMaps::HunterRanch, false, true))
        {
            Test.AddError(TEXT("Could not load Hunter Ranch's map."));
            return false;
        }
        ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
        FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FWatchHoleChanges>(Test, First, Last));
        ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
        return true;
    }
} // namespace CameraTerrainTestDetail

// Two halves, so each is short and they can run side by side.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCameraTerrainFrontNineTest, "UOpenGolf.Camera.AboveTerrain.HoleChangeFront",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCameraTerrainFrontNineTest::RunTest(const FString&)
{
    return CameraTerrainTestDetail::WatchHoles(*this, 1, 10);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCameraTerrainBackNineTest, "UOpenGolf.Camera.AboveTerrain.HoleChangeBack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCameraTerrainBackNineTest::RunTest(const FString&)
{
    return CameraTerrainTestDetail::WatchHoles(*this, 10, 18);
}

#endif
