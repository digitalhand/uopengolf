// SPDX-License-Identifier: MIT
#pragma once

#include "Containers/Ticker.h"
#include "Course/CourseLoadProgress.h"
#include "Engine/EngineBaseTypes.h"
#include "Play/OpenGolfRoundSetup.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "CourseLoadingSubsystem.generated.h"

class SCourseLoadingScreen;
class UGolfCourseDefinition;
class UTexture2D;
class UWorld;
struct FWorldContext;

/**
 * The loading screen of a course round, from the Start click until the course is ready to play.
 *
 * It lives as long as the game instance, so its screen stays in the game viewport across the level travel (the
 * viewport keeps its widgets; only the player controller's are removed). The level load itself blocks the game thread,
 * so a second copy of the screen is handed to the movie player, which draws it on its own thread until the level has
 * loaded. The movie player is off in the editor's Play, where the screen stands still during the load instead.
 *
 * After the level loads, the screen stays up while the scene settles (ECourseLoadStage), each stage for at most its
 * CourseLoad::StageTimeoutS and all of them for at most CourseLoad::PostLoadCapS, then fades out.
 *
 * For as long as the game runs, the engine's own text in the top-left corner of the screen is hidden; what it would say
 * about loading (the assets still being prepared) is part of the screen's status line instead.
 */
UCLASS()
class UCourseLoadingSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    /** Over every other viewport widget, the scorecard (110) included. */
    static constexpr int32 ZOrder = 200;
    static constexpr float FadeInS = 0.15f;
    static constexpr float FadeOutS = 0.25f;
    /** Frames drawn after the last stage, so the first view of the course is not its first frame. */
    static constexpr int32 SettleFrames = 3;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /**
     * Shows the loading screen, then opens Course's map with Options once the screen covers the view. Without a game
     * viewport it only travels. A call while a load is under way is ignored.
     */
    void BeginCourseLoad(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup, const FString& Options);

    /** The screen is up: from BeginCourseLoad until it has faded out. */
    bool IsShowing() const { return Overlay.IsValid(); }
    /** What the screen shows as loading; Done while it is not showing. */
    ECourseLoadStage GetStage() const { return Stage; }

    /** The course facts the screen shows for a round of Course played with Setup. */
    static FCourseLoadInfo MakeInfo(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup);

private:
    enum class EPhase : uint8
    {
        Idle,
        /** The screen fades in over the menu; the travel waits until it covers the view. */
        FadingIn,
        /** The travel is issued; the level loads (blocking) once the engine starts it. */
        Traveling,
        /** The level has loaded; the screen waits for the scene to settle. */
        Settling,
        FadingOut
    };

    bool Tick(float DeltaTime);
    void Travel();
    /** Moves Stage on when its work is done, or it has waited its time. */
    void Settle(UWorld* World, double Now);
    bool IsStageDone(ECourseLoadStage Which, UWorld& World) const;
    void StartFadeOut(double Now);
    void Publish();
    /** Takes the screen down. From inside Tick, the ticker is removed by Tick returning false instead. */
    void Hide(bool bRemoveTicker = true);

    void HandlePreLoadMap(const FWorldContext& Context, const FString& MapName);
    void MapMilestone(UWorld* World, const TCHAR* Status);
    void HandlePostLoadMap(UWorld* World);
    void HandleTravelFailure(UWorld* World, ETravelFailure::Type Type, const FString& Error);

    FCourseLoadInfo Info;
    TSharedPtr<FCourseLoadState> State;
    TSharedPtr<SCourseLoadingScreen> Overlay;
    /** Keeps the card loaded for both copies of the screen. */
    TStrongObjectPtr<UTexture2D> Preview;
    TSoftObjectPtr<UWorld> PendingMap;
    FString PendingOptions;
    FTSTicker::FDelegateHandle TickHandle;
    FDelegateHandle PreLoadHandle;
    FDelegateHandle PreWorldHandle;
    FDelegateHandle PostWorldHandle;
    FDelegateHandle ActorsHandle;
    FDelegateHandle PostLoadHandle;
    FDelegateHandle TravelFailureHandle;
    EPhase Phase = EPhase::Idle;
    ECourseLoadStage Stage = ECourseLoadStage::Done;
    double PhaseStart = 0.0;
    double StageStart = 0.0;
    /** The frame the fade-in completed, or the last stage finished; 0 until then. */
    uint64 FrameMark = 0;
    float Opacity = 0.0f;
    /** The engine has started loading the level (PreLoadMap). */
    bool bMapLoading = false;
    /** The movie player holds a copy of the screen it has not shown yet; cleared when it has, or it would show for the next level. */
    bool bMovieSetUp = false;
    /** What the engine is still preparing, as last published, and which of its asset kinds that lists (CourseLoad::EnginePreparing). */
    FText Preparing;
    uint64 PreparingKinds = 0;
};
