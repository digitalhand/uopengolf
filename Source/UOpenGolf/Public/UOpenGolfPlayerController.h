// SPDX-License-Identifier: MIT
#pragma once

#include "GameFramework/PlayerController.h"
#include "PlayerAim.h"
#include "PlayerScreens.h"
#include "Play/OpenGolfRoundSetup.h"
#include "Play/OpenGolfWindSetting.h"
#include "UOpenGolfPlayerController.generated.h"

class ACameraActor;
class AOpenFairwayBall;
class AUOpenGolfGameMode;
class UBallPlacementComponent;
class SWidget;
class SMainMenu;
class UGolfCourseDefinition;
class UInputAction;
class UInputMappingContext;
class UShotCameraComponent;
class UShotFastForward;
struct FInputActionValue;
struct FKey;

/** A test shot typed into the Test shots panel. The defaults are a basic straight shot: 100 mph, 16°, 5000 rpm, no curve. */
struct UOPENGOLF_API FOpenGolfCustomShot
{
    float BallSpeedMps = 44.704f;
    float VerticalLaunchDeg = 16.0f;
    /** Negative is left, positive right. */
    float HorizontalLaunchDeg = 0.0f;
    int32 TotalSpinRpm = 5000;
    /** Negative curves the ball left, positive right. */
    float SpinAxisDeg = 0.0f;

    /** Each value moved inside the launch-monitor limits that UOpenLaunchMonitorSubsystem::InjectCustomShot checks. */
    FOpenGolfCustomShot Clamped() const;
};

/**
 * Play controls, course travel and the shot camera. Keys: C connect, T disconnect, H hit selected shot, P presets, Tab
 * next club, R tee up the ball again, B place the ball in Training (then click the ground), hold A/D to turn the aim
 * left/right, W the wind controls (Training), F9 record shots on/off, hold Space to fast-forward a rolling ball or tap
 * it to skip to where it stops (UShotFastForward), Escape menu (or cancel placing, or close the wind controls). A course
 * round opens the final scorecard when the game mode announces OnRoundComplete. The view is the shot camera
 * (UShotCameraComponent).
 */
UCLASS()
class UOPENGOLF_API AUOpenGolfPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    AUOpenGolfPlayerController();
    bool IsMainMenuOpen() const { return bMainMenuOpen; }
    /** Space on a rolling ball. */
    const UShotFastForward* GetFastForward() const { return FastForward; }
    /** The menu is the pause menu (Training was entered) rather than the main menu. */
    bool IsPauseMenu() const;
    void SetMainMenuOpen(bool bOpen);
    void OpenMainMenu();
    /** Opens the menu at Settings › Player: the HUD's settings cog does this when clicked. */
    void OpenGeneralSettings();
    bool CanUseManualShots() const;
    /**
     * Ends the Training session or course round and shows the main menu: opens the game's default map, so the ball,
     * round and session defaults start fresh and any recording is finalized. The launch monitor (game-instance) stays
     * connected.
     */
    void ReturnToMainMenu();
    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Launch Monitor")
    void ConnectLaunchMonitor();

    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Launch Monitor")
    void DisconnectLaunchMonitor();

    /** Hits the selected test shot (H): the custom shot when it is selected, otherwise the selected preset. */
    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Launch Monitor")
    void InjectReplayShot();

    /** Selects a preset, which also leaves the custom shot. */
    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Replay")
    bool SelectReplayShot(int32 Index);

    UFUNCTION(BlueprintPure, Category = "UOpenGolf|Replay")
    int32 GetSelectedReplayShot() const { return SelectedReplayIndex; }

    /**
     * Makes H hit the custom shot, which starts from the selected preset's values. Adjustments last until a preset is
     * selected or the map reloads (Exit training, or quitting); selecting Custom again keeps them.
     */
    void SelectCustomShot();
    bool IsCustomShotSelected() const { return bCustomShotSelected; }
    const FOpenGolfCustomShot& GetCustomShot() const { return CustomShot; }
    /** Stores the values limited by FOpenGolfCustomShot::Clamped. */
    void SetCustomShot(const FOpenGolfCustomShot& Shot) { CustomShot = Shot.Clamped(); }
    /** Back to the straight-shot defaults. */
    void ResetCustomShot() { CustomShot = FOpenGolfCustomShot(); }

    void ToggleReplayPanel();
    void SetReplayPanelOpen(bool bOpen);
    bool IsReplayPanelOpen() const { return bReplayPanelOpen; }

    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Launch Monitor")
    void SelectNextClub();

    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Range")
    void ResetBallToTee();

    /** A scored course round rather than Training; see AUOpenGolfGameMode::IsCourseRound. */
    bool IsCourseRound() const;
    /** A course round whose ball has dropped; see AUOpenGolfGameMode::IsRoundComplete. */
    bool IsRoundComplete() const;
    /** Travels to Course's map for a fresh round played with Setup (its tees, conditions and holes). */
    void StartCourse(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup);
    /** Ends the round and opens the main menu at the Courses browser. */
    void ReturnToCourses();

    /** In Training, the next click on the ground places the ball there; a right click or Escape cancels. */
    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Play")
    void SetPlacingBall(bool bPlacing);

    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Play")
    void TogglePlacingBall() { SetPlacingBall(!IsPlacingBall()); }

    UFUNCTION(BlueprintPure, Category = "UOpenGolf|Play")
    bool IsPlacingBall() const;

    void CancelPlacingBall() { SetPlacingBall(false); }

    /**
     * Placing the ball in Training (UBallPlacementComponent): where the pointer, a click, the gamepad's A or the hole map
     * puts it. Start and stop placing with SetPlacingBall, which keeps it off while the menu is open.
     */
    UBallPlacementComponent* GetBallPlacement() const { return Placement; }

    /** The view: see UShotCameraComponent. */
    const UShotCameraComponent* GetShotCamera() const { return ShotCamera; }

    /**
     * Turns the aim line, and the camera behind the ball, to Degrees clockwise (seen from above) from world +X, in any
     * direction. Only while the ball waits at address; returns false otherwise.
     */
    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Range")
    bool SetAimYaw(float Degrees);

    /** The ball's aim in degrees, positive to the right; 0 without a ball. */
    UFUNCTION(BlueprintPure, Category = "UOpenGolf|Range")
    float GetAimYaw() const;

    /** One tap of A (Direction -1) or D (+1): turns exactly OpenGolfPlay::AimTapStepDeg, or the fine step with Shift. */
    bool NudgeAim(int32 Direction);

    /**
     * Aims from the ball toward a world XY point, as SetAimYaw, for pointing at the hole map. False while placing a ball,
     * when the ball cannot aim now, or when the point is within MinDistanceCm of the ball (it has no direction).
     */
    bool AimToward(const FVector2D& WorldPoint, double MinDistanceCm = 1.0);

    /**
     * How far along the aim (cm) the hole map draws its target: where the map was last clicked from this lie, else the
     * distance to the cup. Turning the aim keeps it; a new lie (not the re-tee to the same spot) starts at the cup.
     */
    double GetAimTargetDistanceCm() const;

    /** The aim off the target line in degrees, positive to the right: the range's line, or the line to the cup. */
    float GetAimOffsetDeg() const;

    /** Opens or closes the wind controls under the wind indicator (W, or a click on the indicator). */
    void ToggleWindPanel() { SetWindPanelOpen(!bWindPanelOpen); }
    void SetWindPanelOpen(bool bOpen) { bWindPanelOpen = bOpen && !IsCourseRound(); }
    bool IsWindPanelOpen() const { return bWindPanelOpen; }

    /** The wind the HUD sets. It follows wind set on the map, in Details or from the console until the player changes it. */
    const OpenGolfPlay::FOpenGolfWindSetting& GetWind() const { return Wind; }

    /**
     * Wind changes from the HUD. Each reaches the range at once, which passes it to the ball, flag and vegetation; a
     * shot in flight keeps the wind it was hit in. The map keeps its saved wind.
     */
    void SetWindOn(bool bOn);
    void SetWindSpeedMph(float Mph);
    void SetWindFromDeg(float FromDeg);

    /** Switches saving of real launch-monitor shots on or off; on the range only, since the hole never records. */
    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Recording")
    void ToggleRecordShots();

    /** Quits the game (ends Play in the editor). */
    UFUNCTION(BlueprintCallable, Category = "UOpenGolf|Range")
    void QuitGame();

    /** Escape: cancels the current tool, otherwise opens the menu. */
    void HandleEscape();
    bool InputKey(const FInputKeyEventArgs& Params) override;
    bool IsDrillDialogOpen() const { return Screens.DrillDialog.IsValid(); }
    /** The Exit/Restart dialog of the active drill, which also reports a finished drill's result. */
    void OpenDrillDialog();
    void CloseDrillDialog();
    void ClearMapAim() { Aim.ClearMapTarget(); }
    void HandleMenuBack();
    bool IsScorecardOpen() const { return Screens.Scorecard.IsValid(); }
    void ShowFinishedRound();
    void CloseScorecard();

    /**
     * Feeds a key from a HUD panel that holds keyboard focus into this controller's input, as the viewport would,
     * so every play key (and a held A/D) works there too. False when no action uses the key.
     */
    bool ForwardUIKey(const FKey& Key, bool bPressed);

    /** The play keys as Enhanced Input actions, built in code with the input component rather than as assets. */
    const UInputMappingContext* GetKeyMapping() const { return KeyMapping; }

    virtual void PlayerTick(float DeltaTime) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void SetupInputComponent() override;

private:
    void HandleLeftClick();
    /** A or D going down: one exact step, its sign the turn direction. */
    void StartTurn(const FInputActionValue& Value);
    /** While A or D is held, every frame: the direction PlayerTick turns the aim in. */
    void HoldTurn(const FInputActionValue& Value);
    void StopTurn() { Aim.Release(); }
    void StartFineAim() { Aim.SetFine(true); }
    void StopFineAim() { Aim.SetFine(false); }
    bool IsFineAim() const { return Aim.IsFine(); }
    /** Writes the HUD's wind to the range. */
    void ApplyWind();
    /** Takes wind the range got elsewhere (the map, Details, the console) into the HUD's setting. */
    void AdoptRangeWind();
    int32 CardRevision = 0;
    void ClearScoreWidgets();
    /** Opens the default map with one URL option (the main menu, or the Courses browser). */
    void TravelToMenu(const TCHAR* Option);
    FDelegateHandle RoundCompleteHandle;

    UPROPERTY(VisibleAnywhere, Category = "UOpenGolf")
    TObjectPtr<UShotCameraComponent> ShotCamera;

    UPROPERTY(VisibleAnywhere, Category = "UOpenGolf")
    TObjectPtr<UBallPlacementComponent> Placement;

    UPROPERTY(VisibleAnywhere, Category = "UOpenGolf")
    TObjectPtr<UShotFastForward> FastForward;

    TSharedPtr<class FHudNavigation> HudNavigation;
    // The menu, the test-shot panel, a drill's dialog and the scorecard on the viewport.
    FPlayerScreens Screens;
    bool bMainMenuOpen = false;
    int32 SelectedReplayIndex = 0;
    FOpenGolfCustomShot CustomShot;
    bool bCustomShotSelected = false;
    bool bReplayPanelOpen = false;
    // A/D turns, Shift, and the hole map's target.
    FPlayerAim Aim;
    bool bConsumedFrameRateKey = false;

    UPROPERTY(Transient)
    TObjectPtr<UInputMappingContext> KeyMapping;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UInputAction>> KeyActions;
    OpenGolfPlay::FOpenGolfWindSetting Wind;
    bool bWindPanelOpen = false;
    // The range's wind as this controller last applied or adopted it; any other value was set elsewhere.
    float AppliedWindMph = -1.0f;
    float AppliedWindFromDeg = -1.0f;
};
