// SPDX-License-Identifier: MIT
#include "UOpenGolfPlayerController.h"
#include "BallPlacementComponent.h"
#include "ShotCameraComponent.h"
#include "ShotFastForward.h"
#include "Course/CourseLoadingSubsystem.h"
#include "Course/GolfCourseSubsystem.h"
#include "GameMapsSettings.h"
#include "GolfCourseDefinition.h"
#include "TrainingWindSubsystem.h"
#include "OpenGolfSettings.h"
#include "OpenGolfOnlineSubsystem.h"
#include "GameFramework/PlayerInput.h"
#include "UI/Menu/MainMenu.h"
#include "UI/Menu/CourseScorecard.h"
#include "Course/RoundConditions.h"
#include "UI/Hud/HudNavigation.h"
#include "UI/Hud/FrameRateDisplay.h"
#include "UI/Hud/TrainingControls.h"

#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "OpenFairwayBall.h"
#include "Hole/OpenGolfCupComponent.h"
#include "OpenGolfTerrain.h"
#include "Play/OpenGolfPlayRules.h"
#include "LaunchMonitorLimits.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfCameraManager.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"
#include "UI/Common/HudLayers.h"
#include "UI/Common/HudPointer.h"
#include "Training/TrainingSession.h"
#include "UI/Hud/ReplayShotPanel.h"
#include "Framework/Application/SlateApplication.h"

namespace
{
    /** Level URL option: the map was reloaded by Exit game or Exit training, so open the main menu. */
    const TCHAR* ReturnToMainMenuOption = TEXT("MainMenu");

    UTrainingWindSubsystem* GetTrainingWind(const APlayerController& Controller)
    {
        const UGameInstance* GameInstance = Controller.GetGameInstance();
        return GameInstance ? GameInstance->GetSubsystem<UTrainingWindSubsystem>() : nullptr;
    }

    UOpenLaunchMonitorSubsystem* GetLaunchMonitor(const APlayerController& Controller)
    {
        const UGameInstance* GameInstance = Controller.GetGameInstance();
        return GameInstance ? GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
    }

    AUOpenGolfGameMode* GetRangeMode(const APlayerController& Controller)
    {
        const UWorld* World = Controller.GetWorld();
        return World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
    }


} // namespace

AUOpenGolfPlayerController::AUOpenGolfPlayerController()
{
    PlayerCameraManagerClass = AUOpenGolfCameraManager::StaticClass();
    FastForward = CreateDefaultSubobject<UShotFastForward>(TEXT("FastForward"));
    ShotCamera = CreateDefaultSubobject<UShotCameraComponent>(TEXT("ShotCamera"));
    Placement = CreateDefaultSubobject<UBallPlacementComponent>(TEXT("BallPlacement"));
}

void AUOpenGolfPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (!IsLocalController())
    {
        return;
    }

    if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()); Input && KeyMapping)
    {
        Input->AddMappingContext(KeyMapping, 0);
    }

    // The camera follows the ball, so it reads the ball's position only after the ball has moved this frame.
    if (AUOpenGolfGameMode* Mode = GetRangeMode(*this))
    {
        if (Mode->GetBall())
            AddTickPrerequisiteActor(Mode->GetBall());
        RoundCompleteHandle = Mode->OnRoundComplete.AddUObject(this, &ThisClass::ShowFinishedRound);
    }

    // There is no pawn; the shot camera stays the view target.
    bAutoManageActiveCameraTarget = false;
    ShotCamera->Start();
    if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
    {
        Screens.Show(Viewport, Screens.ReplayPanel, SNew(SReplayShotPanel).Controller(this), HudLayers::TestShotPanel);
        bShowMouseCursor = true;
        // Placing a ball sets the crosshair pointer; it shows as the HUD's ball icon.
        Viewport->SetSoftwareCursorWidget(EMouseCursor::Crosshairs, HudPointer::MakeBall());
        FInputModeGameAndUI InputMode;
        InputMode.SetHideCursorDuringCapture(false);
        InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(InputMode);
        HudNavigation=MakeShared<FHudNavigation>(this);
        FSlateApplication::Get().RegisterInputPreProcessor(HudNavigation);
        const TSharedRef<SMainMenu> MainMenu = SNew(SMainMenu).Controller(this);
        Screens.Show(Viewport, Screens.MainMenu, MainMenu, HudLayers::MainMenu);
        const AGameModeBase* Mode = GetWorld()->GetAuthGameMode();
        const bool bReturnedToMenu = Mode && UGameplayStatics::HasOption(Mode->OptionsString, ReturnToMainMenuOption);
        if (IsCourseRound())
            MainMenu->EnterSession();
        else
        {
            // Training picks up the wind the player left it with, unless the starting-wind preference changed.
            if (UTrainingWindSubsystem* Session = GetTrainingWind(*this))
                if (const TOptional<OpenGolfPlay::FOpenGolfWindSetting> Saved = Session->Restore(GolfSettings::Get().WindMph))
                {
                    Wind = Saved.GetValue();
                    ApplyWind();
                }
            if (Mode && UGameplayStatics::HasOption(Mode->OptionsString, UGolfCourseSubsystem::BrowserOption))
                MainMenu->OpenCourses();
            else if (!GolfSettings::BypassStartupMenu() || bReturnedToMenu) MainMenu->Open();
        }
    }
}

void AUOpenGolfPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (AUOpenGolfGameMode* Mode = GetRangeMode(*this))
        Mode->OnRoundComplete.Remove(RoundCompleteHandle);
    if(HudNavigation && FSlateApplication::IsInitialized())FSlateApplication::Get().UnregisterInputPreProcessor(HudNavigation);
    HudNavigation.Reset();
    // Closing a drill's dialog also lets go of a drill picked while another ran.
    CloseDrillDialog();
    Screens.CloseAll(GetWorld()->GetGameViewport());
    Super::EndPlay(EndPlayReason);
}

void AUOpenGolfPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    auto* Input = Cast<UEnhancedInputComponent>(InputComponent);
    if (!ensureMsgf(Input, TEXT("Config/DefaultInput.ini must select the Enhanced Input component.")))
        return;
    KeyMapping = NewObject<UInputMappingContext>(this, TEXT("RangeKeys"));
    KeyActions.Reset();
    auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type)
    {
        UInputAction* Action = NewObject<UInputAction>(this, Name);
        Action->ValueType = Type;
        KeyActions.Add(Action);
        return Action;
    };

    struct FPress
    {
        const TCHAR* Name;
        FKey Key;
        void (ThisClass::*Handler)();
    };
    const FPress Presses[] = {
        {TEXT("IA_Connect"), EKeys::C, &ThisClass::ConnectLaunchMonitor},
        {TEXT("IA_Disconnect"), EKeys::T, &ThisClass::DisconnectLaunchMonitor},
        {TEXT("IA_HitTestShot"), EKeys::H, &ThisClass::InjectReplayShot},
        {TEXT("IA_TestShots"), EKeys::P, &ThisClass::ToggleReplayPanel},
        {TEXT("IA_NextClub"), EKeys::Tab, &ThisClass::SelectNextClub},
        {TEXT("IA_TeeUp"), EKeys::R, &ThisClass::ResetBallToTee},
        {TEXT("IA_PlaceBall"), EKeys::B, &ThisClass::TogglePlacingBall},
        {TEXT("IA_Wind"), EKeys::W, &ThisClass::ToggleWindPanel},
        {TEXT("IA_Click"), EKeys::LeftMouseButton, &ThisClass::HandleLeftClick},
        {TEXT("IA_CancelPlacing"), EKeys::RightMouseButton, &ThisClass::CancelPlacingBall},
        {TEXT("IA_RecordShots"), EKeys::F9, &ThisClass::ToggleRecordShots},
        {TEXT("IA_Escape"), EKeys::Escape, &ThisClass::HandleEscape},
    };
    for (const FPress& Press : Presses)
    {
        UInputAction* Action = MakeAction(Press.Name, EInputActionValueType::Boolean);
        KeyMapping->MapKey(Action, Press.Key);
        Input->BindAction(Action, ETriggerEvent::Started, this, Press.Handler);
    }

    // A tap of A or D turns one step; holding them turns faster the longer they are down (PlayerTick).
    UInputAction* Turn = MakeAction(TEXT("IA_TurnAim"), EInputActionValueType::Axis1D);
    KeyMapping->MapKey(Turn, EKeys::D);
    KeyMapping->MapKey(Turn, EKeys::A).Modifiers.Add(NewObject<UInputModifierNegate>(KeyMapping));
    // Arrow keys moving camera left/right. 
    KeyMapping->MapKey(Turn, EKeys::Right);
    KeyMapping->MapKey(Turn, EKeys::Left).Modifiers.Add(NewObject<UInputModifierNegate>(KeyMapping));
    Input->BindAction(Turn, ETriggerEvent::Started, this, &ThisClass::StartTurn);
    Input->BindAction(Turn, ETriggerEvent::Triggered, this, &ThisClass::HoldTurn);
    Input->BindAction(Turn, ETriggerEvent::Completed, this, &ThisClass::StopTurn);
    // Shift makes both the tap and the held turn fine.
    UInputAction* FineAim = MakeAction(TEXT("IA_FineAim"), EInputActionValueType::Boolean);
    KeyMapping->MapKey(FineAim, EKeys::LeftShift);
    KeyMapping->MapKey(FineAim, EKeys::RightShift);
    Input->BindAction(FineAim, ETriggerEvent::Started, this, &ThisClass::StartFineAim);
    Input->BindAction(FineAim, ETriggerEvent::Completed, this, &ThisClass::StopFineAim);
    // Space speeds up a rolling ball while held; a tap skips to where it stops.
    UInputAction* Fast = MakeAction(TEXT("IA_FastForward"), EInputActionValueType::Boolean);
    KeyMapping->MapKey(Fast, EKeys::SpaceBar);
    Input->BindAction(Fast, ETriggerEvent::Started, FastForward.Get(), &UShotFastForward::Press);
    Input->BindAction(Fast, ETriggerEvent::Completed, FastForward.Get(), &UShotFastForward::Release);
}

void AUOpenGolfPlayerController::StartTurn(const FInputActionValue& Value)
{
    if (const float Direction = Value.Get<float>(); Direction != 0.0f)
        NudgeAim(Direction > 0.0f ? 1 : -1);
}

void AUOpenGolfPlayerController::HoldTurn(const FInputActionValue& Value)
{
    Aim.Hold(Value.Get<float>());
}

bool AUOpenGolfPlayerController::ForwardUIKey(const FKey& Key, bool bPressed)
{
    if (bMainMenuOpen) return false;
    if (!KeyMapping || !KeyMapping->GetMappings().ContainsByPredicate([&Key](const FEnhancedActionKeyMapping& Mapping) { return Mapping.Key == Key; }))
        return false;
    // The same path a key takes from the viewport, so taps, holds and Shift all behave as they do there.
    InputKey(FInputKeyEventArgs::CreateSimulated(Key, bPressed ? IE_Pressed : IE_Released, bPressed ? 1.0f : 0.0f));
    return true;
}

void AUOpenGolfPlayerController::HandleEscape()
{
    // Nothing under the course loading screen opens while it shows.
    if (const UCourseLoadingSubsystem* Loading = GetGameInstance() ? GetGameInstance()->GetSubsystem<UCourseLoadingSubsystem>() : nullptr;
        Loading && Loading->IsShowing())
        return;
    if (IsDrillDialogOpen())
    {
        CloseDrillDialog();
        return;
    }
    AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    if (Mode && Mode->IsDrillActive() && !bMainMenuOpen)
        OpenDrillDialog();
    else if (IsPlacingBall())
        SetPlacingBall(false);
    else if (bWindPanelOpen)
        SetWindPanelOpen(false);
    else if (bReplayPanelOpen)
        SetReplayPanelOpen(false);
    else
        OpenMainMenu();
}

void AUOpenGolfPlayerController::OpenDrillDialog()
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    auto* Viewport = GetWorld()->GetGameViewport();
    if (!Mode || !Mode->IsDrillActive() || bMainMenuOpen || IsDrillDialogOpen() || !Viewport)
        return;
    SetWindPanelOpen(false);
    SetReplayPanelOpen(false);
    Aim.Stop();
    if (PlayerInput) PlayerInput->FlushPressedKeys();
    FSlateApplication::Get().DismissAllMenus();
    const auto Dialog = SNew(SDrillDialog).Player(this);
    Screens.Show(Viewport, Screens.DrillDialog, Dialog, HudLayers::DrillDialog);
    FInputModeUIOnly InputMode;
    InputMode.SetWidgetToFocus(Dialog->FirstButton());
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(InputMode);
}

void AUOpenGolfPlayerController::CloseDrillDialog()
{
    if (!IsDrillDialogOpen()) return;
    // A game picked while another ran waits only in the open prompt.
    if (AUOpenGolfGameMode* Mode = GetRangeMode(*this); Mode && Mode->GetTrainingSession())
        Mode->GetTrainingSession()->CancelPendingDrill();
    Screens.Close(GetWorld()->GetGameViewport(), Screens.DrillDialog);
    SetMainMenuOpen(false);
}

bool AUOpenGolfPlayerController::IsCourseRound() const
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    return Mode && Mode->IsCourseRound();
}

bool AUOpenGolfPlayerController::IsRoundComplete() const
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    return Mode && Mode->IsRoundComplete();
}

void AUOpenGolfPlayerController::StartCourse(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup)
{
    UGameInstance* Instance = GetGameInstance();
    Instance->GetSubsystem<UGolfCourseSubsystem>()->TravelRoster = Setup.Players;
    // The loading screen covers the view first, then opens the course's map.
    Instance->GetSubsystem<UCourseLoadingSubsystem>()->BeginCourseLoad(Course, Setup, UGolfCourseSubsystem::TravelOptions(Course) + Setup.ToOptions());
}

bool AUOpenGolfPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    if (Params.Key == EKeys::H)
    {
        if (Params.Event == IE_Pressed)
        {
            const auto Modifiers = FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetModifierKeys() : FModifierKeysState();
            const bool bCtrl = Modifiers.IsControlDown() || IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
            const bool bShift = Modifiers.IsShiftDown() || IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
            bConsumedFrameRateKey = bCtrl && bShift && !bMainMenuOpen;
            if (bConsumedFrameRateKey)
            {
                if (auto* Display = ULocalPlayer::GetSubsystem<UFrameRateDisplay>(GetLocalPlayer()))
                    Display->bVisible = !Display->bVisible;
                return true;
            }
        }
        else if (bConsumedFrameRateKey)
        {
            if (Params.Event == IE_Released)
                bConsumedFrameRateKey = false;
            return true;
        }
    }
    if (Params.Key == EKeys::T && (Params.Event == IE_Pressed || Params.Event == IE_Repeat) &&
        (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl) ||
         (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsControlDown())))
    {
        if (Params.Event == IE_Pressed && IsCourseRound() && !bMainMenuOpen) ShowFinishedRound();
        return true;
    }
    return Super::InputKey(Params);
}

void AUOpenGolfPlayerController::ShowFinishedRound()
{
    auto* Mode = GetRangeMode(*this);
    auto* Viewport = GetWorld()->GetGameViewport();
    if (!Mode || !Mode->GetCourse() || !Viewport) return;
    if (Screens.MainMenu && Screens.MainMenu->IsOpen()) Screens.MainMenu->EnterSession();
    ClearScoreWidgets();
    const auto& Course=*Mode->GetCourse();
    const auto& Setup=Mode->GetRoundSetup();
    const FName Tee=RoundConditions::TeeSetName(Course,Setup.TeeIndex);
    FScorecardPresentation Info;
    Info.Course=Course.DisplayName.ToString(); Info.Designer=Course.Designer.ToString();
    TMap<int32,int32> Pars;
    for(int32 N:Setup.Holes)
        if(Course.Layout.IsValidIndex(N-1))
        {
            const int32 Number = Course.ScorecardNumber(N - 1);
            Pars.Add(Number,Course.Layout[N-1].Par);
            if(const auto* T=Course.Layout[N-1].FindTee(Tee))Info.Yards.Add(Number,T->PublishedYards);
        }
    if(Pars.IsEmpty())
    {
        Pars.Add(Mode->GetHoleNumber(),Mode->GetPar());
        Info.Yards.Add(Mode->GetHoleNumber(),FMath::RoundToInt(Mode->GetHoleLengthM()/RoundConditions::MetersPerYard));
    }
    Info.Close=FSimpleDelegate::CreateUObject(this,&ThisClass::CloseScorecard);
    if(Mode->IsRoundComplete())
    {
        Info.Courses=FSimpleDelegate::CreateUObject(this,&ThisClass::ReturnToCourses);
        Info.Replay=FSimpleDelegate::CreateWeakLambda(this,[this]{if(auto* M=GetRangeMode(*this);M&&M->GetCourse())
        {auto Next=M->GetRoundSetup();RoundConditions::RollWind(Next);StartCourse(*M->GetCourse(),Next);}});
    }
    CardRevision=Mode->GetCardRevision();
    const TSharedRef<SCourseScorecard> Scorecard = SNew(SCourseScorecard, Mode->GetScorecard(), Pars, Mode->GetHoleNumber(), Mode->IsRoundComplete()).Presentation(Info);
    Screens.Show(Viewport, Screens.Scorecard, Scorecard, HudLayers::Scorecard);
    Aim.Stop();
    if(PlayerInput)PlayerInput->FlushPressedKeys();
    FInputModeUIOnly Input;
    Input.SetWidgetToFocus(Scorecard); Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Input); bShowMouseCursor=true;
}

void AUOpenGolfPlayerController::ClearScoreWidgets()
{
    Screens.Close(GetWorld()->GetGameViewport(), Screens.Scorecard);
}

void AUOpenGolfPlayerController::CloseScorecard()
{
    if (!IsScorecardOpen()) return;
    ClearScoreWidgets();
    SetMainMenuOpen(false);
}

void AUOpenGolfPlayerController::ReturnToCourses()
{
    TravelToMenu(UGolfCourseSubsystem::BrowserOption);
}

void AUOpenGolfPlayerController::TravelToMenu(const TCHAR* Option)
{
    const TSoftObjectPtr<UWorld> MenuMap{FSoftObjectPath(UGameMapsSettings::GetGameDefaultMap())};
    UGameplayStatics::OpenLevelBySoftObjectPtr(this, MenuMap, true, Option);
}

void AUOpenGolfPlayerController::SetPlacingBall(bool bPlacing)
{
    Placement->SetPlacing(bPlacing && !bMainMenuOpen);
}

bool AUOpenGolfPlayerController::IsPlacingBall() const
{
    return Placement->IsPlacing();
}

void AUOpenGolfPlayerController::HandleLeftClick()
{
    Placement->PlaceAtPointer();
}

void AUOpenGolfPlayerController::QuitGame()
{
    // Closes a standalone or packaged game; in the editor it ends Play.
    UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void AUOpenGolfPlayerController::PlayerTick(float DeltaTime)
{
    // Input runs first (Super), so the turn is this frame's A/D.
    Super::PlayerTick(DeltaTime);
    if (Screens.Scorecard)
        if (auto* M = GetRangeMode(*this); M && M->GetCardRevision() != CardRevision)
        {
            CardRevision = M->GetCardRevision();
            Screens.Scorecard->UpdateScores(M->GetScorecard(), M->GetHoleNumber());
        }
    if (bReplayPanelOpen && !CanUseManualShots()) SetReplayPanelOpen(false);
    if (const float TurnDeg = Aim.Turn(DeltaTime); TurnDeg != 0.0f)
        SetAimYaw(GetAimYaw() + TurnDeg);
    ShotCamera->Update(DeltaTime, false);
    AdoptRangeWind();
    if (const AUOpenGolfGameMode* Mode = GetRangeMode(*this); Mode && Mode->GetRange() && Mode->GetBall())
        Mode->GetRange()->UpdatePinLift(Mode->GetBall()->GetActorLocation(), DeltaTime);
}

void AUOpenGolfPlayerController::ConnectLaunchMonitor()
{
    if (UOpenLaunchMonitorSubsystem* LaunchMonitor = GetLaunchMonitor(*this))
    {
        LaunchMonitor->Connect();
    }
}

void AUOpenGolfPlayerController::DisconnectLaunchMonitor()
{
    if (UOpenLaunchMonitorSubsystem* LaunchMonitor = GetLaunchMonitor(*this))
    {
        LaunchMonitor->Disconnect();
    }
}

bool AUOpenGolfPlayerController::CanUseManualShots() const
{
    const auto* Online = GetGameInstance() ? GetGameInstance()->GetSubsystem<UOpenGolfOnlineSubsystem>() : nullptr;
    return Online && Online->HasPermission(TEXT("ogolf:admin"));
}

void AUOpenGolfPlayerController::InjectReplayShot()
{
    if (!CanUseManualShots()) return;
    if (bMainMenuOpen) return;
    if (UOpenLaunchMonitorSubsystem* LaunchMonitor = GetLaunchMonitor(*this))
    {
        if (bCustomShotSelected)
            LaunchMonitor->InjectCustomShot(CustomShot.BallSpeedMps, CustomShot.VerticalLaunchDeg, CustomShot.HorizontalLaunchDeg,
                CustomShot.TotalSpinRpm, CustomShot.SpinAxisDeg);
        else
            LaunchMonitor->InjectReplayShotAt(SelectedReplayIndex);
        SetReplayPanelOpen(false);
    }
}

bool AUOpenGolfPlayerController::SelectReplayShot(int32 Index)
{
    if (!UOpenLaunchMonitorSubsystem::GetReplayShotNames().IsValidIndex(Index))
    {
        return false;
    }
    SelectedReplayIndex = Index;
    bCustomShotSelected = false;
    return true;
}

void AUOpenGolfPlayerController::SelectCustomShot()
{
    // Already on Custom: the values are the player's own adjustments.
    FLaunchMonitorShot Preset;
    if (!bCustomShotSelected && UOpenLaunchMonitorSubsystem::GetReplayShot(SelectedReplayIndex, Preset))
    {
        SetCustomShot({Preset.BallSpeedMps, Preset.VerticalLaunchDeg, Preset.HorizontalLaunchDeg, Preset.TotalSpinRpm, Preset.SpinAxisDeg});
    }
    bCustomShotSelected = true;
}

FOpenGolfCustomShot FOpenGolfCustomShot::Clamped() const
{
    using namespace LaunchMonitorLimits;
    // The subsystem rejects the limits themselves, so stay a step inside them; a non-finite value takes the default.
    const FOpenGolfCustomShot Default;
    auto Limit = [](float Value, float Fallback, float Min, float Max) { return FMath::IsFinite(Value) ? FMath::Clamp(Value, Min, Max) : Fallback; };
    FOpenGolfCustomShot Out;
    Out.BallSpeedMps = Limit(BallSpeedMps, Default.BallSpeedMps, 0.1f, MaxBallSpeedMps - 0.1f);
    Out.VerticalLaunchDeg = Limit(VerticalLaunchDeg, Default.VerticalLaunchDeg, -(MaxAbsVerticalAngleDeg - 0.1f), MaxAbsVerticalAngleDeg - 0.1f);
    Out.HorizontalLaunchDeg = Limit(HorizontalLaunchDeg, Default.HorizontalLaunchDeg, -(MaxAbsHorizontalAngleDeg - 0.1f), MaxAbsHorizontalAngleDeg - 0.1f);
    Out.TotalSpinRpm = FMath::Clamp(TotalSpinRpm, 0, MaxSpinRpm - 1);
    Out.SpinAxisDeg = Limit(SpinAxisDeg, Default.SpinAxisDeg, -MaxAbsSpinAxisDeg, MaxAbsSpinAxisDeg);
    return Out;
}

void AUOpenGolfPlayerController::ToggleReplayPanel()
{
    SetReplayPanelOpen(!bReplayPanelOpen);
}

void AUOpenGolfPlayerController::SetReplayPanelOpen(bool bOpen)
{
    bOpen = bOpen && CanUseManualShots();
    bReplayPanelOpen = bOpen;
    if (!bOpen && FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().SetAllUserFocusToGameViewport();
    }
}

void AUOpenGolfPlayerController::SelectNextClub()
{
    if (bMainMenuOpen) return;
    if (UOpenLaunchMonitorSubsystem* LaunchMonitor = GetLaunchMonitor(*this))
    {
        const int32 ClubCount = static_cast<int32>(ELaunchMonitorClub::Putter) + 1;
        LaunchMonitor->SetClub(static_cast<ELaunchMonitorClub>((static_cast<int32>(LaunchMonitor->GetClub()) + 1) % ClubCount));
    }
}

void AUOpenGolfPlayerController::ResetBallToTee()
{
    if (bMainMenuOpen || IsCourseRound()) return;
    if (AUOpenGolfGameMode* Mode = GetRangeMode(*this))
    {
        if (Mode->IsDrillActive()) return;
        // Only the player's tee-up clears the history tracers; the automatic re-tee keeps them.
        if (auto* PresentedBall = Cast<AUOpenGolfBall>(Mode->GetBall()))
            PresentedBall->ClearShotTrailHistory();
        Mode->ResetBall();
    }
}

bool AUOpenGolfPlayerController::SetAimYaw(float Degrees)
{
    return !bMainMenuOpen && FPlayerAim::AimBall(GetRangeMode(*this), Degrees);
}

bool AUOpenGolfPlayerController::NudgeAim(int32 Direction)
{
    return SetAimYaw(GetAimYaw() + Aim.TapStepDeg(Direction));
}

bool AUOpenGolfPlayerController::AimToward(const FVector2D& WorldPoint, double MinDistanceCm)
{
    // While placing, a click chooses the lie; the menu holds the aim as it is.
    return !IsPlacingBall() && !bMainMenuOpen && Aim.AimToward(GetRangeMode(*this), WorldPoint, MinDistanceCm);
}

double AUOpenGolfPlayerController::GetAimTargetDistanceCm() const
{
    return Aim.GetTargetDistanceCm(GetRangeMode(*this));
}

float AUOpenGolfPlayerController::GetAimOffsetDeg() const
{
    return FPlayerAim::GetOffsetDeg(GetRangeMode(*this));
}

float AUOpenGolfPlayerController::GetAimYaw() const
{
    return FPlayerAim::GetYaw(GetRangeMode(*this));
}

void AUOpenGolfPlayerController::SetWindOn(bool bOn)
{
    if (IsCourseRound()) return;
    AdoptRangeWind();
    Wind.bOn = bOn;
    ApplyWind();
}

void AUOpenGolfPlayerController::SetWindSpeedMph(float Mph)
{
    if (IsCourseRound()) return;
    AdoptRangeWind();
    Wind.SetSpeedMph(Mph);
    ApplyWind();
}

void AUOpenGolfPlayerController::SetWindFromDeg(float FromDeg)
{
    if (IsCourseRound()) return;
    AdoptRangeWind();
    Wind.SetFromDeg(FromDeg);
    ApplyWind();
}

void AUOpenGolfPlayerController::ApplyWind()
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
    if (!Range)
        return;
    // The same controls as Details; the range passes them to the ball, flag and vegetation straight away.
    if (UTrainingWindSubsystem* Session = GetTrainingWind(*this))
        Session->Save(Wind, GolfSettings::Get().WindMph);
    Range->SetWind(Wind.AppliedMph(), Wind.FromDeg);
    AppliedWindMph = Range->WindSpeedMph;
    AppliedWindFromDeg = Range->WindFromDeg;
}

void AUOpenGolfPlayerController::AdoptRangeWind()
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
    if (!Range || (Range->WindSpeedMph == AppliedWindMph && Range->WindFromDeg == AppliedWindFromDeg))
        return;
    Wind.Adopt(Range->WindSpeedMph, Range->WindFromDeg);
    AppliedWindMph = Range->WindSpeedMph;
    AppliedWindFromDeg = Range->WindFromDeg;
}

void AUOpenGolfPlayerController::ToggleRecordShots()
{
    if (bMainMenuOpen) return;
    // Recording is for the range; the hole never records, so F9 does nothing there.
    AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    if (Mode && Mode->GetPlayMode() == EOpenGolfPlayMode::Range)
    {
        Mode->SetRecordShots(!Mode->IsRecordingShots());
    }
}

void AUOpenGolfPlayerController::OpenMainMenu()
{
    if (IsScorecardOpen()) return;
    if (Screens.MainMenu) Screens.MainMenu->Open();
}

void AUOpenGolfPlayerController::OpenGeneralSettings()
{
    if (Screens.MainMenu) Screens.MainMenu->OpenGeneralSettings();
}

bool AUOpenGolfPlayerController::IsPauseMenu() const
{
    return Screens.MainMenu && Screens.MainMenu->IsPauseMenu();
}

void AUOpenGolfPlayerController::ReturnToMainMenu()
{
    // The MainMenu option makes the reloaded controller open the menu, even under -NoMainMenu (automation).
    TravelToMenu(ReturnToMainMenuOption);
}

void AUOpenGolfPlayerController::SetMainMenuOpen(bool bOpen)
{
    bMainMenuOpen = bOpen;
    Aim.Stop();
    if (PlayerInput) PlayerInput->FlushPressedKeys();
    if (bOpen)
    {
        SetPlacingBall(false); SetWindPanelOpen(false); SetReplayPanelOpen(false);
        FInputModeUIOnly Mode;
        if (Screens.MainMenu) Mode.SetWidgetToFocus(Screens.MainMenu);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
    }
    else
    {
        FInputModeGameAndUI Mode; Mode.SetHideCursorDuringCapture(false); Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock); SetInputMode(Mode);
        if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetAllUserFocusToGameViewport();
    }
    bShowMouseCursor = true;
}

void AUOpenGolfPlayerController::HandleMenuBack()
{
    if (IsScorecardOpen())
        CloseScorecard();
    else if (Screens.MainMenu)
        Screens.MainMenu->NavigateBack();
}
