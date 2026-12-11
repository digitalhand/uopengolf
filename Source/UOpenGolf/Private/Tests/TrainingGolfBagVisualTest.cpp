// SPDX-License-Identifier: MIT
// Screenshots of the Training golf bag for judging its materials against the bag's reference photos: the player's tee
// view, then a front three-quarter and a back view close up. Saved/Screenshots/TrainingGolfBag/.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "Training/TrainingGolfBag.h"
#include "Training/TrainingSession.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UnrealClient.h"

namespace TrainingGolfBagVisualTestDetail
{
    struct FShot
    {
        const TCHAR* Name;
        /** Camera from the bag's base in its facing frame (cm: ahead, across, up); unset keeps the player's tee view. */
        TOptional<FVector> Offset;
    };

    const FShot Shots[] = {
        {TEXT("tee"), {}},
        {TEXT("front"), FVector(190, -110, 95)},
        {TEXT("back"), FVector(-230, 60, 120)},
    };

    class FCaptureGolfBag : public IAutomationLatentCommand
    {
    public:
        explicit FCaptureGolfBag(FAutomationTestBase& InTest) : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 120)
            {
                Test.AddError(FString::Printf(TEXT("Timed out at golf bag shot %d"), Shot));
                FScreenshotRequest::Reset();
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            auto* Controller = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
            const ATrainingSession* Session = Mode ? Mode->GetTrainingSession() : nullptr;
            if (!Controller || !Session || !Session->HasActorBegunPlay())
                return false;
            TActorIterator<ATrainingGolfBag> Placed(World);
            const UStaticMeshComponent* Bag = Placed ? Placed->GetBag() : nullptr;
            if (!Bag || !Bag->GetStaticMesh())
                return false;
            if (!bAimed)
            {
                // Framed on the bag where the map stands it, from its front (away from its legs).
                const FVector2D Back = TrainingGolfBag::BackAxis(Bag->GetStaticMesh()->GetBoundingBox());
                Facing = FRotator(0, Bag->GetComponentTransform().TransformVectorNoScale(FVector(-Back, 0)).Rotation().Yaw, 0);
                // The first frames compile shaders and settle Lumen and exposure.
                ReadyAt = GetCurrentRunTime() + 8;
                bAimed = true;
            }
            if (!bRequested)
            {
                if (Shots[Shot].Offset && !Camera.IsValid())
                {
                    Camera = World->SpawnActor<ACameraActor>();
                    Camera->GetCameraComponent()->SetFieldOfView(40);
                    Controller->SetViewTarget(Camera.Get());
                }
                if (Shots[Shot].Offset && !bPlaced)
                {
                    const FVector Base = Bag->GetComponentLocation();
                    const FVector Location = Base + Facing.RotateVector(Shots[Shot].Offset.GetValue());
                    Camera->SetActorLocation(Location);
                    Camera->SetActorRotation((Base + FVector(0, 0, 50) - Location).Rotation());
                    ReadyAt = FMath::Max(ReadyAt, GetCurrentRunTime() + 3);
                    bPlaced = true;
                }
                if (GetCurrentRunTime() < ReadyAt)
                    return false;
                Filename = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() /
                    FString::Printf(TEXT("Screenshots/TrainingGolfBag/%s-%s.png"), *Stamp, Shots[Shot].Name));
                IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
                FScreenshotRequest::RequestScreenshot(Filename, false, false);
                bRequested = true;
                return false;
            }
            if (!IFileManager::Get().FileExists(*Filename))
                return false;
            Test.AddInfo(FString::Printf(TEXT("Golf bag %s view: %s"), Shots[Shot].Name, *Filename));
            bRequested = bPlaced = false;
            return ++Shot == UE_ARRAY_COUNT(Shots);
        }

    private:
        FAutomationTestBase& Test;
        TWeakObjectPtr<ACameraActor> Camera;
        FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
        FString Filename;
        FRotator Facing = FRotator::ZeroRotator;
        double ReadyAt = 0;
        int32 Shot = 0;
        bool bAimed = false, bPlaced = false, bRequested = false;
    };
} // namespace TrainingGolfBagVisualTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrainingGolfBagVisualTest, "UOpenGolf.Visual.TrainingGolfBag",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FTrainingGolfBagVisualTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the range map."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<TrainingGolfBagVisualTestDetail::FCaptureGolfBag>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
