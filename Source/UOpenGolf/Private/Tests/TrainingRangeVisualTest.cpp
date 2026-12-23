// SPDX-License-Identifier: MIT
// Pictures of the Training range to review after a rebuild (Docs/CourseDesign/training_range.md): the player's own view
// on the tee, in a game and on the putting green, then set views round the site and the map picture.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Editor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "OpenFairwayBall.h"
#include "OpenGolfTerrain.h"
#include "Serialization/BulkDataScopedLock.h"
#include "ShaderCompiler.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "Training/DistancePractice.h"
#include "Training/TrainingSession.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"
#include "UnrealClient.h"

namespace TrainingRangeVisualTestDetail
{
    constexpr int32 TargetYards = 100;

    /** One picture. Without a Camera position it is the player's own view. */
    struct FPicture
    {
        const TCHAR* Name;
        TFunction<void(AUOpenGolfGameMode&)> Prepare;
        /** Metres: ahead of the tee, right of it, and above the ground there. */
        TOptional<FVector> FromM;
        FVector ToM = FVector::ZeroVector;
    };

    class FCapture : public IAutomationLatentCommand
    {
    public:
        explicit FCapture(FAutomationTestBase& InTest) : Test(InTest)
        {
            Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/TrainingRangeReview") /
                FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")));
            IFileManager::Get().MakeDirectory(*Directory, true);
            Pictures = {
                {TEXT("01-Tee")},
                {TEXT("02-Game"), [](AUOpenGolfGameMode& Mode)
                    {
                        if (Mode.GetTrainingSession()->StartDrill(UDistancePractice::StaticClass(), 3))
                            CastChecked<UDistancePractice>(Mode.GetTrainingSession()->Active())->SetDistance(TargetYards);
                    }},
                {TEXT("03-Putting"), [](AUOpenGolfGameMode& Mode)
                    {
                        Mode.GetTrainingSession()->ExitDrill();
                        const AUOpenGolfRange& Range = *Mode.GetRange();
                        FVector Ground, Normal;
                        if (Range.Terrain->GroundAt(Range.GetCupLocation() + FVector(700, 50, 0), Ground, Normal))
                            Mode.PlaceBallAt(Ground);
                    }},
                {TEXT("04-TeeProps"), [](AUOpenGolfGameMode& Mode) { Mode.ResetBallToTee(); }, FVector(-6, -1, 2.2), FVector(3, -0.5, 0)},
                {TEXT("05-DownRange"), {}, FVector(-25, 0, 12), FVector(150, 0, 0)},
                {TEXT("06-BackToTee"), {}, FVector(230, 0, 12), FVector(0, 10, 0)},
                {TEXT("07-PuttingGreen"), {}, FVector(15, 78, 5), FVector(-10, 57, 0)},
                {TEXT("08-PuttingGreenFromTee"), {}, FVector(0, 30, 1.7), FVector(-12, 57, 0)},
                {TEXT("09-TeeRough"), {}, FVector(25, 20, 6), FVector(0, 0, 0)},
                {TEXT("10-Sea"), {}, FVector(-30, 0, 45), FVector(600, 0, 0)},
                {TEXT("11-Behind"), {}, FVector(30, 0, 12), FVector(-600, 0, 0)},
                {TEXT("12-Overhead"), {}, FVector(100, 0, 330), FVector(101, 0, 0)},
                {TEXT("13-Site"), {}, FVector(50, 150, 900), FVector(51, 150, 0)},
            };
        }

        bool Update() override
        {
            if (GetCurrentRunTime() > 900)
            {
                Test.AddError(TEXT("Training range capture timed out"));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            if (!Mode || !Mode->GetRange() || !Mode->GetRange()->Terrain || !Mode->GetTrainingSession() || !Mode->GetBall() ||
                (GShaderCompilingManager && GShaderCompilingManager->IsCompiling()))
                return false;
            auto* Player = Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController());
            if (Index == Pictures.Num())
                return SaveMap(*Mode->GetRange());
            const FPicture& Picture = Pictures[Index];
            if (!bPrepared)
            {
                Player->SetReplayPanelOpen(false);
                if (Picture.Prepare)
                    Picture.Prepare(*Mode);
                if (Picture.FromM)
                    Look(*World, *Player, *Mode->GetRange(), Picture);
                ReadyAt = GetCurrentRunTime() + 6;
                bPrepared = true;
                return false;
            }
            if (GetCurrentRunTime() < ReadyAt)
                return false;
            if (Filename.IsEmpty())
            {
                Filename = Directory / FString(Picture.Name) + TEXT(".png");
                FScreenshotRequest::RequestScreenshot(Filename, !Picture.FromM, false, false, FIntRect(), true);
                return false;
            }
            if (!IFileManager::Get().FileExists(*Filename))
                return false;
            Test.AddInfo(Filename);
            Filename.Reset();
            bPrepared = false;
            ++Index;
            return false;
        }

    private:
        void Look(UWorld& World, AUOpenGolfPlayerController& Player, const AUOpenGolfRange& Range, const FPicture& Picture)
        {
            if (!Camera)
            {
                Camera = World.SpawnActor<ACameraActor>();
                Camera->GetCameraComponent()->SetFieldOfView(65);
                Camera->GetCameraComponent()->bConstrainAspectRatio = false;
            }
            Player.SetViewTarget(Camera);
            const FVector Tee = Range.GetTeeLocation();
            auto At = [&](const FVector& M)
            {
                FVector Point = Tee + FVector(M.X, M.Y, 0) * 100;
                Point.Z = Range.Terrain->Definition->HeightAt(FVector2D(Point) / 100) * 100 + M.Z * 100;
                return Point;
            };
            const FVector From = At(Picture.FromM.GetValue());
            Camera->SetActorLocation(From);
            Camera->SetActorRotation((At(Picture.ToM) - From).Rotation());
        }

        /** The picture the minimap and the hole map panel show. */
        bool SaveMap(const AUOpenGolfRange& Range)
        {
            if (Range.IsHoleMapBuilding() || !Range.GetHoleMapTexture())
                return false;
            const FTexture2DMipMap& Mip = Range.GetHoleMapTexture()->GetPlatformData()->Mips[0];
            const TBulkDataScopedReadLock<uint8> Lock(Mip.BulkData);
            TArray64<uint8> Png;
            FImageUtils::PNGCompressImageArray(Mip.SizeX, Mip.SizeY,
                {reinterpret_cast<const FColor*>(Lock.GetData()), int64(Mip.SizeX) * Mip.SizeY}, Png);
            const FString Path = Directory / TEXT("14-Map.png");
            Test.TestTrue(TEXT("The map picture is saved"), FFileHelper::SaveArrayToFile(Png, *Path));
            Test.AddInfo(Path);
            const FVector2D Cup = Range.GetHoleMapFrame().ToUV(FVector2D(Range.GetCupLocation()));
            Test.TestTrue(FString::Printf(TEXT("The map picture shows the putting green (%.2f, %.2f)"), Cup.X, Cup.Y),
                Cup.X > 0.02 && Cup.X < 0.98 && Cup.Y > 0.02 && Cup.Y < 0.98);
            return true;
        }

        FAutomationTestBase& Test;
        TArray<FPicture> Pictures;
        FString Directory, Filename;
        ACameraActor* Camera = nullptr;
        int32 Index = 0;
        double ReadyAt = 0;
        bool bPrepared = false;
    };
} // namespace TrainingRangeVisualTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrainingRangeVisualTest, "UOpenGolf.Visual.TrainingRange",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FTrainingRangeVisualTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the Training range."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<TrainingRangeVisualTestDetail::FCapture>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
