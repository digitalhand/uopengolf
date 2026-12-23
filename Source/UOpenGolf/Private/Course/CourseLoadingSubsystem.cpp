// SPDX-License-Identifier: MIT
#include "Course/CourseLoadingSubsystem.h"
#include "ContentStreaming.h"
#include "Course/RoundConditions.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GolfCourseDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "MoviePlayer.h"
#include "OpenGolfSettings.h"
#include "OpenGolfSharedAssets.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "OpenGolfTurfStreamer.h"
#include "PipelineStateCache.h"
#include "ShaderPipelineCache.h"
#include "UI/Menu/CourseLoadingScreen.h"
#include "UOpenGolfAssetPaths.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfHUD.h"
#include "UOpenGolfRange.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogCourseLoading, Log, All);

namespace
{
    /** A travel the engine has not started by then never will (no such map): the screen comes down. */
    constexpr double TravelStartTimeoutS = 10.0;
} // namespace

void UCourseLoadingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    // What every round shows besides its course, read in the background while the menu is up and kept across travel.
    Collection.InitializeDependency<UOpenGolfSharedAssets>()->Preload({FSoftObjectPath(AUOpenGolfHUD::WindWidgetPath),
        FSoftObjectPath(UOpenGolfAssetPaths::ShotTrailMaterial), FSoftObjectPath(UOpenGolfAssetPaths::TargetRingLineMaterial)});
    // The engine's text in the top-left corner (asset preparation, map warnings, Blueprint print lines such as the Water
    // plugin's ripple sim) is hidden while the game runs; the loading screen's status line says what is being prepared.
    // The 'EnableAllScreenMessages' console command brings it back.
    CourseLoad::HoldScreenMessages();
    PreLoadHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &ThisClass::HandlePreLoadMap);
    PreWorldHandle = FWorldDelegates::OnPreWorldInitialization.AddWeakLambda(this, [this](UWorld* World, UWorld::InitializationValues)
    {
        MapMilestone(World, TEXT("Initializing the course world…"));
    });
    PostWorldHandle = FWorldDelegates::OnPostWorldInitialization.AddWeakLambda(this, [this](UWorld* World, UWorld::InitializationValues)
    {
        MapMilestone(World, TEXT("Preparing course objects…"));
    });
    ActorsHandle = FWorldDelegates::OnWorldInitializedActors.AddWeakLambda(this, [this](const FActorsInitializedParams& Params)
    {
        MapMilestone(Params.World, TEXT("Starting the round…"));
    });
    PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &ThisClass::HandlePostLoadMap);
    if (GEngine)
        TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &ThisClass::HandleTravelFailure);
}

void UCourseLoadingSubsystem::Deinitialize()
{
    Hide();
    FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadHandle);
    FWorldDelegates::OnPreWorldInitialization.Remove(PreWorldHandle);
    FWorldDelegates::OnPostWorldInitialization.Remove(PostWorldHandle);
    FWorldDelegates::OnWorldInitializedActors.Remove(ActorsHandle);
    FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
    if (GEngine)
        GEngine->OnTravelFailure().Remove(TravelFailureHandle);
    // The editor's own viewports show it again once the last play client has gone.
    CourseLoad::ReleaseScreenMessages();
    Super::Deinitialize();
}

FCourseLoadInfo UCourseLoadingSubsystem::MakeInfo(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup)
{
    // A setup without holes plays them all, as the game mode reads it.
    TArray<int32> Holes = Setup.Holes;
    if (Holes.IsEmpty())
        for (int32 Number = 1; Number <= Course.Layout.Num(); ++Number)
            Holes.Add(Number);
    const bool bSingleHole = Course.Layout.IsEmpty();
    const int32 HoleCount = bSingleHole ? 1 : Holes.Num();
    const float LengthM = bSingleHole ? Course.LengthM
        : RoundConditions::Yards(Course, Holes, RoundConditions::TeeSetName(Course, Setup.TeeIndex)) * RoundConditions::MetersPerYard;
    FString Detail = FString::Printf(TEXT("%d %s  ·  Par %d"), HoleCount, HoleCount == 1 ? TEXT("hole") : TEXT("holes"), RoundConditions::Par(Course, Holes));
    if (LengthM > 0.0f)
        Detail += TEXT("  ·  ") + GolfSettings::RoundDistance(LengthM);

    FCourseLoadInfo Result;
    Result.Name = Course.DisplayName;
    Result.Detail = FText::FromString(Detail);
    Result.FirstHole = Course.ScorecardNumber(Holes.IsEmpty() ? 0 : Holes[0] - 1);
    // A course installed a moment ago may still be loading its preview in the background: the screen is about to load
    // the whole course, so the small texture is loaded here rather than shown missing.
    Result.Preview = Course.Preview.IsNull() ? nullptr : Course.Preview.LoadSynchronous();
    return Result;
}

void UCourseLoadingSubsystem::BeginCourseLoad(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup, const FString& Options)
{
    if (Phase != EPhase::Idle)
        return;
    UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
    if (!Viewport)
    {
        UGameplayStatics::OpenLevelBySoftObjectPtr(GetGameInstance(), Course.Map, true, Options);
        return;
    }
    Info = MakeInfo(Course, Setup);
    Preview.Reset(Info.Preview);
    PendingMap = Course.Map;
    PendingOptions = Options;
    State = MakeShared<FCourseLoadState>();
    Phase = EPhase::FadingIn;
    Stage = ECourseLoadStage::Map;
    PhaseStart = FPlatformTime::Seconds();
    FrameMark = 0;
    Opacity = GolfSettings::Get().ReducedMotion ? 1.0f : 0.0f;
    bMapLoading = false;
    Publish();

    Overlay = SNew(SCourseLoadingScreen).Info(Info).State(State);
    Viewport->AddViewportWidgetContent(Overlay.ToSharedRef(), ZOrder);
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().SetAllUserFocus(Overlay, EFocusCause::SetDirectly);
    TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ThisClass::Tick));
}

bool UCourseLoadingSubsystem::Tick(float DeltaTime)
{
    const double Now = FPlatformTime::Seconds();
    const bool bReducedMotion = GolfSettings::Get().ReducedMotion != 0;
    switch (Phase)
    {
    case EPhase::FadingIn:
        Opacity = bReducedMotion ? 1.0f : FMath::Clamp(static_cast<float>(Now - PhaseStart) / FadeInS, 0.0f, 1.0f);
        if (Opacity >= 1.0f && FrameMark == 0)
            FrameMark = GFrameCounter;
        // One frame drawn fully covered, so the menu is not what stands still during the load.
        if (FrameMark != 0 && GFrameCounter > FrameMark + 1)
            Travel();
        break;
    case EPhase::Traveling:
        if (!bMapLoading && Now - PhaseStart > TravelStartTimeoutS)
        {
            UE_LOG(LogCourseLoading, Warning, TEXT("The course travel to %s did not start; the loading screen is closed."), *PendingMap.ToString());
            TickHandle.Reset();
            Hide(false);
            return false;
        }
        break;
    case EPhase::Settling:
        Settle(GetGameInstance()->GetWorld(), Now);
        break;
    case EPhase::FadingOut:
        Opacity = bReducedMotion ? 0.0f : 1.0f - FMath::Clamp(static_cast<float>(Now - PhaseStart) / FadeOutS, 0.0f, 1.0f);
        if (Opacity <= 0.0f)
        {
            TickHandle.Reset();
            Hide(false);
            return false;
        }
        break;
    default:
        break;
    }
    Publish();
    return true;
}

void UCourseLoadingSubsystem::Travel()
{
    Phase = EPhase::Traveling;
    PhaseStart = FPlatformTime::Seconds();
    Opacity = 1.0f;
    Publish();
    // The movie player starts on the engine's PreLoadMap only if its screen is set up by then, so it is set up now.
    if (IsMoviePlayerEnabled())
        if (IGameMoviePlayer* Movie = GetMoviePlayer())
        {
            FLoadingScreenAttributes Screen;
            Screen.bAutoCompleteWhenLoadingCompletes = true;
            Screen.bMoviesAreSkippable = false;
            Screen.MinimumLoadingScreenDisplayTime = -1.0f;
            Screen.WidgetLoadingScreen = SNew(SCourseLoadingScreen).Info(Info).State(State);
            Movie->SetupLoadingScreen(Screen);
            bMovieSetUp = true;
        }
    UE_LOG(LogCourseLoading, Log, TEXT("Opening %s"), *PendingMap.ToString());
    UGameplayStatics::OpenLevelBySoftObjectPtr(GetGameInstance(), PendingMap, true, PendingOptions);
}

void UCourseLoadingSubsystem::Settle(UWorld* World, double Now)
{
    if (Now - PhaseStart > CourseLoad::PostLoadCapS)
    {
        UE_LOG(LogCourseLoading, Warning, TEXT("The course loading screen closed after %.0f s with \"%s\" unfinished."), CourseLoad::PostLoadCapS,
            *CourseLoad::StatusText(Stage, Info.FirstHole).ToString());
        StartFadeOut(Now);
        return;
    }
    // A travel that ended somewhere else (the engine falls back to the menu when a level fails) has nothing to wait for.
    const AUOpenGolfGameMode* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
    if (World && World->HasBegunPlay() && (!Mode || !Mode->IsCourseRound()))
    {
        StartFadeOut(Now);
        return;
    }
    if (Stage != ECourseLoadStage::Done)
    {
        const bool bDone = World && IsStageDone(Stage, *World);
        const double Waited = Now - StageStart;
        if (!bDone && Waited < CourseLoad::StageTimeoutS(Stage))
            return;
        if (bDone)
        {
            UE_LOG(LogCourseLoading, Log, TEXT("\"%s\" finished in %.2f s."), *CourseLoad::StatusText(Stage, Info.FirstHole).ToString(), Waited);
        }
        else
        {
            UE_LOG(LogCourseLoading, Warning, TEXT("\"%s\" still pending after %.0f s; moving on."), *CourseLoad::StatusText(Stage, Info.FirstHole).ToString(), Waited);
        }
        Stage = static_cast<ECourseLoadStage>(static_cast<int32>(Stage) + 1);
        StageStart = Now;
        if (Stage == ECourseLoadStage::Done)
            FrameMark = GFrameCounter;
        return;
    }
    if (GFrameCounter >= FrameMark + SettleFrames)
        StartFadeOut(Now);
}

bool UCourseLoadingSubsystem::IsStageDone(ECourseLoadStage Which, UWorld& World) const
{
    const AUOpenGolfGameMode* Mode = World.GetAuthGameMode<AUOpenGolfGameMode>();
    switch (Which)
    {
    case ECourseLoadStage::Map:
        return !bMapLoading;
    case ECourseLoadStage::Hole:
        return World.HasBegunPlay() && Mode && Mode->GetBall();
    case ECourseLoadStage::Assets:
        return !IsAsyncLoading();
    case ECourseLoadStage::Turf:
    {
        // A course with baked blades, or none, streams nothing.
        const UOpenGolfTurfStreamerSubsystem* Turf = World.GetSubsystem<UOpenGolfTurfStreamerSubsystem>();
        return !Turf || !Turf->GetStreamer() || Turf->GetStreamer()->IsSettled();
    }
    case ECourseLoadStage::Shaders:
        // Editor builds compile shaders and assets after travel; packaged builds precompile pipelines.
        return AUOpenGolfRange::IsSceneReadyForHoleMap() && FShaderPipelineCache::NumPrecompilesRemaining() == 0
            && PipelineStateCache::NumActivePrecacheRequests() == 0;
    case ECourseLoadStage::Textures:
        return IStreamingManager::Get().GetNumWantingResources() == 0;
    case ECourseLoadStage::HoleMap:
    {
        const AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
        return !Range || Range->IsHoleMapCurrent();
    }
    default:
        return true;
    }
}

void UCourseLoadingSubsystem::StartFadeOut(double Now)
{
    Phase = EPhase::FadingOut;
    PhaseStart = Now;
    Stage = ECourseLoadStage::Done;
    // The screen stops taking clicks as it fades, so the course is playable at once.
    if (Overlay)
        Overlay->SetVisibility(EVisibility::HitTestInvisible);
}

void UCourseLoadingSubsystem::Publish()
{
    if (!State)
        return;
    FCourseLoadSnapshot Snapshot;
    Snapshot.Stage = Stage;
    Snapshot.Opacity = Opacity;
    if (Phase == EPhase::Traveling)
        Snapshot.MapStart = PhaseStart;
    Preparing = CourseLoad::EnginePreparing(PreparingKinds, Preparing);
    Snapshot.Preparing = Preparing;
    if (const UOpenLaunchMonitorSubsystem* Monitor = GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>())
        Snapshot.Monitor = Monitor->GetConnectionState();
    State->Set(Snapshot);
}

void UCourseLoadingSubsystem::Hide(bool bRemoveTicker)
{
    if (bRemoveTicker && TickHandle.IsValid())
        FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
    TickHandle.Reset();
    if (bMovieSetUp && IsMoviePlayerEnabled())
        if (IGameMoviePlayer* Movie = GetMoviePlayer())
            Movie->SetupLoadingScreen(FLoadingScreenAttributes());
    bMovieSetUp = false;
    if (Overlay)
    {
        if (UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient())
            Viewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
        Overlay.Reset();
    }
    State.Reset();
    Preview.Reset();
    Preparing = FText::GetEmpty();
    PreparingKinds = 0;
    Info = FCourseLoadInfo();
    Phase = EPhase::Idle;
    Stage = ECourseLoadStage::Done;
    bMapLoading = false;
}

void UCourseLoadingSubsystem::HandlePreLoadMap(const FWorldContext& Context, const FString& MapName)
{
    if (Phase == EPhase::Traveling && Context.OwningGameInstance == GetGameInstance())
        bMapLoading = true;
}

void UCourseLoadingSubsystem::MapMilestone(UWorld* World, const TCHAR* Status)
{
    if (!bMapLoading || !World || World != GetGameInstance()->GetWorld())
        return;
    // LoadMap blocks the ticker. Only update the status, without polling engine services mid-load.
    FCourseLoadSnapshot Snapshot = State->Get();
    Snapshot.MapStatus = FText::FromString(Status);
    State->Set(Snapshot);
    UE_LOG(LogCourseLoading, Log, TEXT("Map +%.2f s: %s"), FPlatformTime::Seconds() - PhaseStart, Status);
}

void UCourseLoadingSubsystem::HandlePostLoadMap(UWorld* World)
{
    if (Phase != EPhase::Traveling || !World || World->GetGameInstance() != GetGameInstance())
        return;
    // The movie player has taken its copy of the screen; it clears its own setup once it stops.
    bMovieSetUp = false;
    bMapLoading = false;
    Phase = EPhase::Settling;
    UE_LOG(LogCourseLoading, Log, TEXT("Map loaded in %.2f s."), FPlatformTime::Seconds() - PhaseStart);
    PhaseStart = StageStart = FPlatformTime::Seconds();
    Stage = ECourseLoadStage::Hole;
    FrameMark = 0;
    Publish();
}

void UCourseLoadingSubsystem::HandleTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error)
{
    if (Phase != EPhase::Traveling)
        return;
    UE_LOG(LogCourseLoading, Warning, TEXT("The course travel failed (%s): %s"), ETravelFailure::ToString(Type), *Error);
    Hide();
}
