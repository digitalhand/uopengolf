// SPDX-License-Identifier: MIT
// Rendered review of Hunter Ranch: tee, approach and green views of holes 1, 9 and 12, each held still for
// 20 frames to show shimmer, with a slow sideways pan at each green. Frame times are recorded but are provisional:
// captures run off screen and save a file every frame. Also checks that building the hole's minimap picture never holds
// the game thread for long, since a hole change builds one while the camera moves to the next tee. Club Campestre's
// trial (hole 17) adds its coast from above the green, the surf at the nearest beach and the land horizon to the west.
// -HunterCaptureHideHud leaves out the canvas HUD (the distance tile over the flag), for a clean still such as a course
// card; the Slate HUD is never in the captures. -CampestreReviewSpots=east:north,... adds close looks at Club Campestre
// spots given in its layout's metres, such as where a bunker meets the rough's edge.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraActor.h"
#include "TestCourses.h"
#include "TestMaps.h"
#include "Camera/CameraComponent.h"
#include "Editor.h"
#include "Engine/Texture2D.h"
#include "DynamicRHI.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "OpenGolfOcean.h"
#include "OpenGolfTerrain.h"
#include "Serialization/BulkDataScopedLock.h"
#include "ShaderCompiler.h"
#include "Tests/AutomationEditorCommon.h"
#include "TextureResource.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"
#include "UnrealClient.h"

namespace HunterVisualTestDetail
{
    const TCHAR* const CoursePath = TestCourses::HunterPath;
    const TCHAR* const CampestrePath = TEXT("/CampestreSanJose/Course/DA_CampestreSanJose.DA_CampestreSanJose");
    constexpr int32 FramesPerView = 20;
    constexpr double PanCmPerFrame = 5;

    struct FView
    {
        FString Name;
        FVector Location, Target;
        bool bPan = false;
    };

    FVector OnGround(const UOpenGolfTerrainDefinition& D, FVector2D PointCm, double HeightCm)
    {
        return FVector(PointCm, D.HeightAt(PointCm / 100) * 100 + HeightCm);
    }

    /**
     * The trial's surroundings: the coast from 150 m above the green, the surf from just behind the beach nearest the
     * green (an outline point off the ocean zone's edge), and the land horizon west of the green.
     */
    void AddSurroundings(TArray<FView>& Result, const UOpenGolfTerrainDefinition& D, FVector2D Cup, const AOpenGolfOcean* Sea)
    {
        if (Sea && Sea->HasShore())
        {
            const FBox2D Inner = Sea->ZoneCm.ExpandBy(-1000.0);
            const FVector2D* Shore = nullptr;
            for (const FVector2D& Point : Sea->LandCm)
                if (Inner.IsInside(Point) && (!Shore || FVector2D::DistSquared(Point, Cup) < FVector2D::DistSquared(*Shore, Cup)))
                    Shore = &Point;
            if (Shore)
            {
                const double Level = Sea->GetLevelCm();
                const double Toward = FMath::DegreesToRadians(Sea->Swell.TowardDeg);
                const FVector2D Seaward = -FVector2D(FMath::Cos(Toward), FMath::Sin(Toward));
                Result.Add({TEXT("Hole17-Coast"), OnGround(D, Cup, 15000), FVector(*Shore, Level)});
                const FVector2D Behind = *Shore - Seaward * 4000;
                Result.Add({TEXT("Hole17-Shore"), FVector(Behind, FMath::Max(D.HeightAt(Behind / 100) * 100, Level) + 600),
                    FVector(*Shore + Seaward * 20000, Level)});
            }
        }
        // Off the green's east side, clear of the flag, looking west 5 km at the hills.
        Result.Add({TEXT("Hole17-Back"), OnGround(D, Cup + FVector2D(3000, -2000), 400), OnGround(D, Cup, 5000) - FVector(500000, 0, 0)});
    }

    /**
     * Club Campestre's holes to review: hole 17, the hole it was first built with, unless the command line names others
     * with -CampestreReviewHoles=1,2 (for checking newly mapped holes).
     */
    TArray<int32> CampestreHoles(int32 HoleCount)
    {
        FString Listed;
        TArray<int32> Holes;
        if (FParse::Value(FCommandLine::Get(), TEXT("CampestreReviewHoles="), Listed, false))
        {
            TArray<FString> Parts;
            Listed.ParseIntoArray(Parts, TEXT(","));
            for (const FString& Part : Parts)
                if (const int32 Number = FCString::Atoi(*Part); Number >= 1 && Number <= HoleCount)
                    Holes.AddUnique(Number);
        }
        return Holes.IsEmpty() ? TArray<int32>{17} : Holes;
    }

    /**
     * Close looks at the spots -CampestreReviewSpots=east:north,... names in the layout's metres (source_layout.json;
     * north is -Y): from 15 m straight above, and from 8 m south and 5 m up, as a player standing by it.
     */
    void AddSpots(TArray<FView>& Result, const UOpenGolfTerrainDefinition& D)
    {
        FString Listed;
        if (!FParse::Value(FCommandLine::Get(), TEXT("CampestreReviewSpots="), Listed, false))
            return;
        TArray<FString> Parts;
        Listed.ParseIntoArray(Parts, TEXT(","));
        for (int32 I = 0; I < Parts.Num(); ++I)
        {
            FString East, North;
            if (!Parts[I].Split(TEXT(":"), &East, &North))
                continue;
            const FVector2D Spot(FCString::Atod(*East) * 100, -FCString::Atod(*North) * 100);
            Result.Add({FString::Printf(TEXT("Spot%02d-Above"), I + 1), OnGround(D, Spot + FVector2D(-1, 0), 1500), OnGround(D, Spot, 0)});
            Result.Add({FString::Printf(TEXT("Spot%02d-Side"), I + 1), OnGround(D, Spot + FVector2D(0, 800), 500), OnGround(D, Spot, 0)});
        }
    }

    /** Behind the back tee looking down the opening line, 110 m out from the cup, and beside the green. */
    TArray<FView> Views(const UGolfCourseDefinition& Course, const UOpenGolfTerrainDefinition& D, bool bTrial, const AOpenGolfOcean* Sea)
    {
        const TArray<int32> Holes = bTrial ? CampestreHoles(Course.Layout.Num()) : TArray<int32>{1, 9, 12};
        TArray<FView> Result;
        for (const int32 Number : Holes)
        {
            const FGolfCourseHole& Hole = Course.Layout[Number - 1];
            const int32 Label = Course.ScorecardNumber(Number - 1);
            const FVector2D Tee(Hole.Tees[0].PositionCm), Cup(Hole.CupCm);
            const FVector2D Aim(Hole.RoutingCm.IsEmpty() ? Hole.CupCm : Hole.RoutingCm[0]);
            const FVector2D Forward = (Aim - Tee).GetSafeNormal();
            Result.Add({FString::Printf(TEXT("Hole%02d-Tee"), Label), OnGround(D, Tee - Forward * 300, 170), OnGround(D, Aim, 0)});
            if (bTrial)
            {
                const FVector Centre = OnGround(D, (Tee + Cup) * 0.5, 0);
                Result.Add({FString::Printf(TEXT("Hole%02d-Overhead"), Label), Centre + FVector(0, 0, FVector2D::Distance(Tee, Cup) * 2.0),
                    Centre});
                // Every tee set from above, to check each stands on its own tee box.
                FBox2D Tees(ForceInit);
                for (const FGolfCourseTee& Set : Hole.Tees)
                    Tees += FVector2D(Set.PositionCm);
                const FVector Middle = OnGround(D, Tees.GetCenter(), 0);
                Result.Add({FString::Printf(TEXT("Hole%02d-TeeBoxes"), Label),
                    Middle + FVector(-1, 0, FMath::Max(4000.0, Tees.GetSize().GetMax() * 1.3)), Middle});
            }
            else if (Number == 1)
            {
                const FVector2D AboveFairway = Tee + Forward * 8500;
                Result.Add({TEXT("Hole01-Flyover"), OnGround(D, AboveFairway, 1850), OnGround(D, Cup, 0)});
            }
            const FVector2D Last(Hole.RoutingCm.IsEmpty() ? Hole.Tees[0].PositionCm : Hole.RoutingCm.Last());
            const FVector2D Back = (Last - Cup).GetSafeNormal();
            Result.Add({FString::Printf(TEXT("Hole%02d-Approach"), Label), OnGround(D, Cup + Back * 11000, 200), OnGround(D, Cup, 0)});
            const FVector2D Side(-Back.Y, Back.X);
            Result.Add({FString::Printf(TEXT("Hole%02d-Green"), Label), OnGround(D, Cup + Back * 1200 + Side * 300, 160),
                OnGround(D, Cup, 0), true});
            if (bTrial && Number == 17)
                AddSurroundings(Result, D, Cup, Sea);
        }
        if (bTrial)
            AddSpots(Result, D);
        return Result;
    }

    class FCaptureHunter : public IAutomationLatentCommand
    {
    public:
        explicit FCaptureHunter(FAutomationTestBase* InTest, bool bCampestre = false) : Test(InTest), bTrial(bCampestre)
        {
            FString Label = TEXT("Review");
            FParse::Value(FCommandLine::Get(), TEXT("HunterCaptureLabel="), Label);
            Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / (bTrial ? TEXT("Automation/CampestreReview") : TEXT("Automation/HunterReview")) /
                (FPaths::MakeValidFileName(Label) + TEXT("-") + FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S"))));
            IFileManager::Get().MakeDirectory(*Directory, true);
        }

        virtual bool Update() override
        {
            if (GetCurrentRunTime() > 900)
            {
                Test->AddError(TEXT("Course capture timed out"));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            if (!Mode || !Mode->GetRange() || !Mode->GetRange()->Terrain || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling()))
                return false;
            if (!Camera && !Start(*World, *Mode))
                return true;
            if (View == ViewList.Num())
                return bTrial || CheckHoleMap(*Mode->GetRange());
            return Capture(*World);
        }

    private:
        /** The course's hole 1 map, built when the round started, is published and cost no long game-thread step. */
        bool CheckHoleMap(const AUOpenGolfRange& Range)
        {
            if (Range.IsHoleMapBuilding() || !Range.GetHoleMapTexture())
                return false;
            const FTexture2DMipMap& Mip = Range.GetHoleMapTexture()->GetPlatformData()->Mips[0];
            const TBulkDataScopedReadLock<uint8> Lock(Mip.BulkData);
            const auto* Pixels = reinterpret_cast<const FColor*>(Lock.GetData());
            TArray64<uint8> Png;
            FImageUtils::PNGCompressImageArray(Mip.SizeX, Mip.SizeY, {Pixels, int64(Mip.SizeX) * Mip.SizeY}, Png);
            Test->TestTrue(TEXT("Hole 1 map saved"), FFileHelper::SaveArrayToFile(Png, *(Directory / TEXT("Hole01-Map.png"))));
            const double Ms = Range.GetHoleMapGameThreadMs();
            Test->AddInfo(FString::Printf(TEXT("Hole map: longest game-thread step %.1f ms"), Ms));
            Test->TestTrue(TEXT("Building the hole map never holds the game thread for 100 ms"), Ms > 0 && Ms < 100);
            return true;
        }

        bool Start(UWorld& World, AUOpenGolfGameMode& Mode)
        {
            const auto* Course = LoadObject<UGolfCourseDefinition>(nullptr, bTrial ? CampestrePath : CoursePath);
            if (!Test->TestNotNull(TEXT("Course loads"), Course) || Course->Layout.Num() < (bTrial ? 17 : 12))
                return false;
            Mode.SetPlayMode(EOpenGolfPlayMode::Hole, Course);
            const AOpenGolfOcean* Sea = nullptr;
            for (TActorIterator<AOpenGolfOcean> It(&World); It && !Sea; ++It)
                Sea = *It;
            ViewList = Views(*Course, *Mode.GetRange()->Terrain->Definition, bTrial, Sea);
            auto* PC = Cast<AUOpenGolfPlayerController>(World.GetFirstPlayerController());
            PC->SetReplayPanelOpen(false);
            AHUD* Hud = PC->GetHUD();
            if (Hud && FParse::Param(FCommandLine::Get(), TEXT("HunterCaptureHideHud")))
                Hud->bShowHUD = false;
            Camera = World.SpawnActor<ACameraActor>();
            Camera->GetCameraComponent()->SetFieldOfView(65);
            Camera->GetCameraComponent()->bConstrainAspectRatio = false;
            PC->SetViewTarget(Camera);
            return true;
        }

        bool Capture(UWorld& World)
        {
            const FView& Current = ViewList[View];
            if (Stage == 0)
            {
                Camera->SetActorLocation(Current.Location);
                Camera->SetActorRotation((Current.Target - Current.Location).Rotation());
                // Settle streaming and lighting, then time 3 s of rendering before capturing.
                ReadyAt = GetCurrentRunTime() + 5;
                TimedFrames = 0;
                TimedSeconds = 0;
                TimedGpuMs = 0;
                Stage = 1;
                return false;
            }
            if (Stage == 1)
            {
                if (GetCurrentRunTime() < ReadyAt)
                    return false;
                if (GetCurrentRunTime() < ReadyAt + 3)
                {
                    TimedSeconds += World.GetDeltaSeconds();
                    // The GPU's own time for the last finished frame: the wall time above is mostly the editor's CPU.
                    TimedGpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
                    ++TimedFrames;
                    return false;
                }
                Test->AddInfo(FString::Printf(TEXT("%s: %.1f ms per frame, GPU %.2f ms, over %d frames (provisional, off screen)"),
                    *Current.Name, TimedFrames ? 1000 * TimedSeconds / TimedFrames : 0.0, TimedFrames ? TimedGpuMs / TimedFrames : 0.0,
                    TimedFrames));
                Stage = 2;
            }
            if (Stage == 3)
            {
                if (!IFileManager::Get().FileExists(*Filename))
                    return false;
                if (++Frame == (bTrial ? 1 : FramesPerView))
                {
                    Test->AddInfo(FString::Printf(TEXT("%s: %d frames saved in %s"), *Current.Name, Frame, *Directory));
                    Frame = 0;
                    ++View;
                    Stage = 0;
                    return false;
                }
                if (Current.bPan)
                    Camera->AddActorWorldOffset(Camera->GetActorRightVector() * PanCmPerFrame);
                ReadyAt = GetCurrentRunTime() + 0.1;
                Stage = 4;
                return false;
            }
            if (Stage == 4 && GetCurrentRunTime() < ReadyAt)
                return false;
            Filename = Directory / FString::Printf(TEXT("%s-Frame%02d.png"), *Current.Name, Frame);
            if (IFileManager::Get().FileExists(*Filename))
            {
                Test->AddError(TEXT("Capture file already exists; refusing stale evidence"));
                return true;
            }
            FScreenshotRequest::RequestScreenshot(Filename, false, false, false, FIntRect(), true);
            Stage = 3;
            return false;
        }

        FAutomationTestBase* Test;
        bool bTrial;
        ACameraActor* Camera = nullptr;
        TArray<FView> ViewList;
        int32 View = 0, Frame = 0, Stage = 0, TimedFrames = 0;
        double ReadyAt = 0, TimedSeconds = 0, TimedGpuMs = 0;
        FString Directory, Filename;
    };
} // namespace HunterVisualTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHunterVisualTest, "UOpenGolf.Visual.HunterRanch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FHunterVisualTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::HunterRanch, false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<HunterVisualTestDetail::FCaptureHunter>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCampestreVisualTest, "UOpenGolf.Visual.CampestreSanJose",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCampestreVisualTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TEXT("/CampestreSanJose/Course/L_CampestreSanJose"), false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<HunterVisualTestDetail::FCaptureHunter>(this, true));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
