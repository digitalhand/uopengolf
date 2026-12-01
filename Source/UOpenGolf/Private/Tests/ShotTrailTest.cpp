// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "TestMaps.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Slate/SceneViewport.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"
#include "UnrealClient.h"
#include "ShaderCompiler.h"
#include "Tests/AutomationEditorCommon.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "RangePerformance.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Kismet/GameplayStatics.h"
#include "Course/RoundConditions.h"
#include "OpenGolfSettings.h"
#include "Play/OpenGolfRoundSetup.h"
#include "ShotTrailPath.h"
#include "Tests/BundledCourse.h"

namespace ShotTrailTestDetail
{
    struct FTrailShot
    {
        float SpeedMph, LaunchDeg, BackSpinRpm;
        /** Global time dilation while it plays: fast-forward runs many simulation steps a frame. */
        float WorldSpeed;
    };
    /** A drive, a wedge, a short roll, and the drive again at eight times speed. */
    constexpr FTrailShot Shots[] = {{150, 12.5f, 2300, 1}, {100, 25, 6500, 1}, {8, 0, 0, 1}, {150, 12.5f, 2300, 8}};
    constexpr int32 ShotCount = UE_ARRAY_COUNT(Shots);

    /** The longest step between consecutive samples (cm). */
    double LargestGapCm(TConstArrayView<FVector> Samples)
    {
        double Largest = 0;
        for (int32 Index = 1; Index < Samples.Num(); ++Index)
            Largest = FMath::Max(Largest, FVector::Dist(Samples[Index - 1], Samples[Index]));
        return Largest;
    }
} // namespace ShotTrailTestDetail

class FCheckShotTrail : public IAutomationLatentCommand
{
public:
    FCheckShotTrail(FAutomationTestBase* InTest, bool bInCapture)
        : Test(InTest), bCapture(bInCapture) {}
    ~FCheckShotTrail() { RangePerformance::bEnabled = false; }
    bool Update() override
    {
        if (GetCurrentRunTime() > 540)
        {
            Test->AddError(TEXT("Shot trail test timed out"));
            return true;
        }
        UWorld* World = GEditor->PlayWorld;
        auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        auto* Ball = Mode ? Cast<AUOpenGolfBall>(Mode->GetBall()) : nullptr;
        if (!Ball || !World->HasBegunPlay())
            return false;
        if (bCapture && !bSizedViewport)
        {
            FSceneViewport* Viewport = World->GetGameViewport() ? World->GetGameViewport()->GetGameViewport() : nullptr;
            if (!Viewport)
                return false;
            FParse::Value(FCommandLine::Get(), TEXT("RangeRenderWidth="), RenderWidth);
            FParse::Value(FCommandLine::Get(), TEXT("RangeRenderHeight="), RenderHeight);
            RenderWidth = FMath::Clamp(RenderWidth, 320, 7680);
            RenderHeight = FMath::Clamp(RenderHeight, 240, 4320);
            Viewport->SetFixedViewportSize(RenderWidth, RenderHeight);
            bSizedViewport = true;
            WarmupStarted = GetCurrentRunTime();
            return false;
        }
        if (bCapture && GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
        {
            WarmupStarted = GetCurrentRunTime();
            return false;
        }
        if (Stage == 0)
        {
            if (bCapture && GetCurrentRunTime() - WarmupStarted < 10)
                return false;
            if (bCapture)
            {
                const FIntPoint Size = World->GetGameViewport()->Viewport->GetSizeXY();
                Test->TestEqual(TEXT("Controlled render resolution"), Size, FIntPoint(RenderWidth, RenderHeight));
            }
            if (bCapture && FParse::Param(FCommandLine::Get(), TEXT("RangeCsvTiming")))
            {
                if (Shot == 0)
                    GEngine->Exec(World, TEXT("csvprofile start"));
                CSV_EVENT_GLOBAL(TEXT("RangeShotStart%d"), Shot);
            }
            RangePerformance::Reset();
            RangePerformance::bEnabled = bCapture;
            FrameSeconds = 0;
            FrameCount = 0;
            FrameTimes.Reset();
            const int32 HistoryBefore = Ball->GetHistoryTrailCount();
            Mode->ResetBallToTee();
            Test->TestEqual(TEXT("Reset clears trail"), Ball->GetTrailPointCount(), 0);
            Test->TestEqual(TEXT("Automatic re-tee keeps history tracers"), Ball->GetHistoryTrailCount(), HistoryBefore);
            const ShotTrailTestDetail::FTrailShot& Played = ShotTrailTestDetail::Shots[Shot];
            FOpenFairwayLaunch Launch;
            Launch.BallSpeedMph = Played.SpeedMph;
            Launch.VerticalLaunchDeg = Played.LaunchDeg;
            Launch.bHasBackSpin = true;
            Launch.BackSpinRpm = Played.BackSpinRpm;
            UGameplayStatics::SetGlobalTimeDilation(World, Played.WorldSpeed);
            Test->TestTrue(TEXT("Trail test launch accepted"), Ball->Launch(Launch));
            FOpenFairwayShotResult Result;
            ShotNumbers[Shot] = Ball->GetShotResult(Result) ? Result.ShotNumber : INDEX_NONE;
            Ball->StartShotTrail();
            PreviousOpacity = Ball->TrailOpacity;
            StartTime = World->GetTimeSeconds();
            NextCapture = StartTime + 0.25;
            Stage = 1;
            return false;
        }
        FrameSeconds += FApp::GetDeltaTime();
        ++FrameCount;
        if (bCapture)
            FrameTimes.Add(FApp::GetDeltaTime() * 1000.0);
        const float Opacity = Ball->GetTrailOpacity();
        Test->TestTrue(TEXT("Opacity stays bounded"), Opacity >= 0 && Opacity <= Ball->TrailOpacity);
        Test->TestTrue(TEXT("Trail never brightens during a shot"), Opacity <= PreviousOpacity + 0.0001f);
        PreviousOpacity = Opacity;
        if (Opacity > 0 && Opacity < Ball->TrailOpacity - 0.001f)
            bSawFade = true;
        if (Ball->GetTrailPointCount() > 2)
            bSawPath = true;
        if (bCapture && !FParse::Param(FCommandLine::Get(), TEXT("RangeTrailTimingOnly")) && World->GetTimeSeconds() >= NextCapture)
        {
            const FString Filename = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/ShotTrail") /
                                                                       FString::Printf(TEXT("%s-Shot%d-%03d.png"), *RunId, Shot, Frame++));
            IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
            FScreenshotRequest::RequestScreenshot(Filename, true, false, false, FIntRect(), true);
            Test->AddInfo(FString::Printf(TEXT("Shot %d t=%.2f speed=%.2f opacity=%.3f: %s"), Shot,
                World->GetTimeSeconds() - StartTime, Ball->GetSpeed(), Opacity, *Filename));
            NextCapture = World->GetTimeSeconds() + 0.5;
        }
        if (Ball->IsMoving())
            return false;
        if (bCapture)
        {
            if (FParse::Param(FCommandLine::Get(), TEXT("RangeCsvTiming")))
                CSV_EVENT_GLOBAL(TEXT("RangeShotEnd%d"), Shot);
            FrameTimes.Sort();
            const double P95 = FrameTimes.IsEmpty() ? 0 : FrameTimes[FMath::Clamp(FMath::CeilToInt(FrameTimes.Num() * 0.95) - 1, 0, FrameTimes.Num() - 1)];
            Test->AddInfo(FString::Printf(TEXT("Frame budget shot=%d resolution=%dx%d p95_ms=%.3f target_ms=16.667"), Shot, RenderWidth, RenderHeight, P95));
            const auto MeanUs = [](const RangePerformance::FSample& S)
            { return S.Count ? S.Seconds * 1e6 / S.Count : 0; };
            Test->AddInfo(FString::Printf(TEXT("Performance shot=%d frames=%d frame_ms=%.3f physics_us=%.3f trail_us=%.3f hud_us=%.3f physics_max_us=%.3f trail_max_us=%.3f"),
                Shot, FrameCount,
                FrameSeconds * 1000 / FMath::Max(FrameCount, 1), MeanUs(RangePerformance::Physics), MeanUs(RangePerformance::Trail), MeanUs(RangePerformance::Hud),
                RangePerformance::Physics.MaxSeconds * 1e6, RangePerformance::Trail.MaxSeconds * 1e6));
        }
        UGameplayStatics::SetGlobalTimeDilation(World, 1);
        Test->TestTrue(TEXT("Trail records path"), bSawPath);
        Test->TestTrue(TEXT("Trail fades before rest"), bSawFade);
        Test->TestEqual(TEXT("Trail invisible at rest"), Opacity, 0.0f);
        // The finished shot becomes the newest history tracer; at most two are kept.
        Test->TestEqual(TEXT("History tracer count"), Ball->GetHistoryTrailCount(), FMath::Min(Shot + 1, AUOpenGolfBall::MaxHistoryTrails));
        Test->TestEqual(TEXT("Newest history tracer is the finished shot"), Ball->GetHistoryTrailShotNumber(0), ShotNumbers[Shot]);
        if (Shot > 0)
            Test->TestEqual(TEXT("Older history tracer is the previous shot"), Ball->GetHistoryTrailShotNumber(1), ShotNumbers[Shot - 1]);
        {
            // The tracer follows the simulation's steps at any speed, and is drawn round through its bounces.
            const double GapCm = ShotTrailTestDetail::LargestGapCm(Ball->GetHistoryTrailSamples(0));
            const float TurnDeg = ShotTrailPath::MaxTurnDeg(Ball->GetHistoryTrailPath(0));
            Test->AddInfo(FString::Printf(TEXT("Trail shot=%d world_speed=%.0fx samples=%d drawn=%d largest_gap_cm=%.1f sharpest_turn_deg=%.2f"), Shot,
                ShotTrailTestDetail::Shots[Shot].WorldSpeed, Ball->GetHistoryTrailSamples(0).Num(), Ball->GetHistoryTrailPath(0).Num(), GapCm, TurnDeg));
            Test->TestTrue(TEXT("Samples stay within a simulation step of each other"), GapCm < 100.0);
            Test->TestTrue(TEXT("The drawn tracer has no sharp corners"), TurnDeg <= Ball->TrailMaxTurnDeg + 0.01f);
        }
        Mode->ResetBallToTee();
        Test->TestEqual(TEXT("Reset releases path"), Ball->GetTrailPointCount(), 0);
        bSawFade = bSawPath = false;
        Stage = 0;
        if (++Shot < ShotTrailTestDetail::ShotCount)
            return false;
        if (bCapture && FParse::Param(FCommandLine::Get(), TEXT("RangeCsvTiming")))
            GEngine->Exec(World, TEXT("csvprofile stop"));
        Ball->ClearShotTrailHistory();
        Test->TestEqual(TEXT("Clearing history removes history tracers"), Ball->GetHistoryTrailCount(), 0);
        return true;
    }

private:
    FAutomationTestBase* Test;
    bool bSizedViewport = false;
    int32 RenderWidth = 1280, RenderHeight = 720;
    TArray<double> FrameTimes;
    double WarmupStarted = 0;
    bool bCapture, bSawFade = false, bSawPath = false;
    int32 Stage = 0, Shot = 0, Frame = 0;
    int32 ShotNumbers[ShotTrailTestDetail::ShotCount] = {INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE};
    float PreviousOpacity = 0;
    double StartTime = 0, NextCapture = 0, FrameSeconds = 0;
    int32 FrameCount = 0;
    FString RunId = FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"));
};

// A course round shows only the shot in play: it fades out as the ball stops, and Training's tracers do not follow
// the player onto the course. Training keeps its finished tracers again afterwards.
class FCheckCourseShotTrail : public IAutomationLatentCommand
{
public:
    explicit FCheckCourseShotTrail(FAutomationTestBase* InTest) : Test(InTest) {}
    bool Update() override
    {
        if (GetCurrentRunTime() > 120)
        {
            Test->AddError(FString::Printf(TEXT("Course shot trail test timed out at stage %d"), Stage));
            return true;
        }
        UWorld* World = GEditor->PlayWorld;
        auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        auto* Ball = Mode ? Cast<AUOpenGolfBall>(Mode->GetBall()) : nullptr;
        if (!Ball)
            return false;
        if (Ball->IsMoving())
        {
            bSawTracer |= Ball->GetTrailOpacity() > 0 && Ball->GetTrailPointCount() > 2;
            return false;
        }
        switch (Stage)
        {
        case 0:
            Test->TestTrue(TEXT("Training keeps finished tracers"), Ball->KeepsShotHistory());
            Mode->ResetBallToTee();
            Launch(*Ball);
            break;
        case 1:
        {
            Test->TestEqual(TEXT("A Training shot stays on as a history tracer"), Ball->GetHistoryTrailCount(), 1);
            const UGolfCourseDefinition* Course = BundledCourse::Load();
            if (!Test->TestNotNull(TEXT("The bundled course loads"), Course))
                return true;
            OpenGolfPlay::FOpenGolfRoundSetup Round = RoundConditions::Defaults(*Course, GolfSettings::Get());
            Round.WindSpeedMph = 0;
            Test->TestTrue(TEXT("The course round starts"), Mode->SetPlayMode(EOpenGolfPlayMode::Hole, Course, &Round));
            Test->TestFalse(TEXT("A course round keeps no finished tracers"), Ball->KeepsShotHistory());
            Test->TestEqual(TEXT("Training's tracers do not follow onto the course"), Ball->GetHistoryTrailCount(), 0);
            bSawTracer = false;
            Launch(*Ball);
            break;
        }
        case 2:
            Test->TestTrue(TEXT("The course shot draws its tracer"), bSawTracer);
            Test->TestEqual(TEXT("The course tracer is gone at rest"), Ball->GetTrailPointCount(), 0);
            Test->TestEqual(TEXT("No previous-shot tracer on the course"), Ball->GetHistoryTrailCount(), 0);
            Test->TestEqual(TEXT("The course tracer is not shown at rest"), Ball->GetTrailOpacity(), 0.0f);
            Test->TestTrue(TEXT("Training resumes"), Mode->SetPlayMode(EOpenGolfPlayMode::Range));
            Test->TestTrue(TEXT("Training keeps finished tracers again"), Ball->KeepsShotHistory());
            return true;
        default:
            return true;
        }
        ++Stage;
        return false;
    }

private:
    void Launch(AUOpenGolfBall& Ball)
    {
        // A pitch that lands, bounces and rolls out within a few seconds.
        FOpenFairwayLaunch Shot;
        Shot.BallSpeedMph = 60;
        Shot.VerticalLaunchDeg = 30;
        Shot.bHasBackSpin = true;
        Shot.BackSpinRpm = 6000;
        Test->TestTrue(TEXT("Shot launched"), Ball.Launch(Shot));
    }

    FAutomationTestBase* Test;
    int32 Stage = 0;
    bool bSawTracer = false;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseShotTrailTest, "UOpenGolf.Range.CourseShotTrail",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCourseShotTrailTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckCourseShotTrail>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotTrailTest, "UOpenGolf.Range.ShotTrail",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotTrailVisualTest, "UOpenGolf.Visual.ShotTrail",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
static bool QueueTrail(FAutomationTestBase* Test, bool bCapture)
{
    FString Map = TestMaps::Range;
    if (bCapture)
        FParse::Value(FCommandLine::Get(), TEXT("RangeVisualMap="), Map);
    if (!FEditorFileUtils::LoadMap(Map, false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckShotTrail>(Test, bCapture));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
bool FShotTrailTest::RunTest(const FString&)
{
    return QueueTrail(this, false);
}
bool FShotTrailVisualTest::RunTest(const FString&)
{
    return QueueTrail(this, true);
}
#endif
