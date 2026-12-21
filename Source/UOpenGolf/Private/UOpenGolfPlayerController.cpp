// SPDX-License-Identifier: MIT
#include "UOpenGolfPlayerController.h"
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
#include "UI/Hud/HoleMinimap.h"
#include "UI/Hud/FrameRateDisplay.h"
#include "UI/Hud/TrainingControls.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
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
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"
#include "UI/Common/HudLayers.h"
#include "UI/Common/HudPointer.h"
#include "Training/TrainingSession.h"
#include "UI/Hud/ReplayShotPanel.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Widgets/SViewport.h"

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

    // Camera placement in centimeters.
    const FVector TeeCameraOffset(-600.0f, 0.0f, 220.0f);
    const FVector TeeCameraTarget(6000.0f, 0.0f, 0.0f);
    // Low behind the ball, in flight and at rest.
    const FVector FollowOffset(-700.0f, 0.0f, 135.0f);
    // Degrees the follow view is tilted up from the ball, so the ball sits below the frame centre
    // with the horizon in view.
    constexpr float FollowFramingPitch = 8.0f;
    constexpr float FollowSpeed = 2.5f;
    // Respond promptly near the cup, where a firm putt can cross the zoom region in under a second.
    const FVector CupZoomOffset(-250.0f, 0.0f, 80.0f);
    constexpr float CupZoomInSpeed = 6.0f;
    // Fast enough that a ball rolling on past the cup is back at the follow distance by about 8 ft past.
    constexpr float CupZoomOutSpeed = 3.0f;
    constexpr float CupCameraFollowSpeed = 10.0f;
    // The camera holds the tee view this long after the ball leaves the tee.
    constexpr float FollowDelaySeconds = 0.5f;
    constexpr float TeeReturnSeconds = 2.0f;
    // Short game: low and close behind the ball, looking along the putt at the cup's height.
    const FVector ShortGameCameraOffset(-280.0f, 0.0f, 95.0f);
    constexpr float ShortGameMinLookCm = 300.0f;
    // Clicks reach this far to place the ball.
    constexpr float PlaceReachCm = 100000.0f;
    // The follow camera never goes nearer the water than this, so it never looks from below the surface.
    constexpr float WaterCameraClearanceCm = 60.0f;

    // At rest and waiting for the next shot.
    bool IsBallOnTee(const AUOpenGolfGameMode& Mode, const AOpenFairwayBall&)
    {
        return Mode.IsBallAtAddress();
    }

    // The line the aim is read against (GetAimOffsetDeg): the range's target line, a course tee's opening aim, or the
    // line to the cup.
    float AimCenterDeg(const AUOpenGolfGameMode& Mode, const AOpenFairwayBall& Ball)
    {
        if (Mode.IsCourseRound() && Mode.IsBallOnTee())
            return Mode.GetOpeningAimDeg();
        return (Mode.IsCourseRound() || Mode.IsPractice() || Mode.IsDrillActive()) ? OpenGolfPlay::BearingDeg(Ball.GetActorLocation(), Mode.GetCupLocation(), Ball.AimYawDeg) : 0.0f;
    }
} // namespace

AUOpenGolfPlayerController::AUOpenGolfPlayerController()
{
    FastForward = CreateDefaultSubobject<UShotFastForward>(TEXT("FastForward"));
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

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ShotCamera = GetWorld()->SpawnActor<ACameraActor>(Params);
    // There is no pawn; the shot camera stays the view target.
    bAutoManageActiveCameraTarget = false;
    if (ShotCamera)
    {
        ShotCamera->GetCameraComponent()->SetFieldOfView(70.0f);
        ShotCamera->GetCameraComponent()->bConstrainAspectRatio = false;
        UpdateShotCamera(0.0f, true);
        SetViewTarget(ShotCamera);
    }
    if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
    {
        ReplayPanel = SNew(SReplayShotPanel).Controller(this);
        Viewport->AddViewportWidgetContent(ReplayPanel.ToSharedRef(), HudLayers::TestShotPanel);
        bShowMouseCursor = true;
        // Placing a ball sets the crosshair pointer; it shows as the HUD's ball icon.
        Viewport->SetSoftwareCursorWidget(EMouseCursor::Crosshairs, HudPointer::MakeBall());
        FInputModeGameAndUI InputMode;
        InputMode.SetHideCursorDuringCapture(false);
        InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(InputMode);
        HudNavigation=MakeShared<FHudNavigation>(this);
        FSlateApplication::Get().RegisterInputPreProcessor(HudNavigation);
        MainMenu = SNew(SMainMenu).Controller(this);
        Viewport->AddViewportWidgetContent(MainMenu.ToSharedRef(), 100);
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
    ClearScoreWidgets();
    CloseDrillDialog();
    if (MainMenu.IsValid())
    {
        if (auto* Viewport = GetWorld()->GetGameViewport()) Viewport->RemoveViewportWidgetContent(MainMenu.ToSharedRef());
        MainMenu.Reset();
    }
    if (ReplayPanel.IsValid())
    {
        if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
        {
            Viewport->RemoveViewportWidgetContent(ReplayPanel.ToSharedRef());
        }
        ReplayPanel.Reset();
    }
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
    TurnInput = FMath::Sign(Value.Get<float>());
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
    else if (bPlacingBall)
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
    TurnInput = 0;
    AimHeldSeconds = 0;
    bFineAimHeld = false;
    if (PlayerInput) PlayerInput->FlushPressedKeys();
    FSlateApplication::Get().DismissAllMenus();
    auto Dialog = SNew(SDrillDialog).Player(this);
    DrillDialog = Dialog;
    Viewport->AddViewportWidgetContent(Dialog, 90);
    FInputModeUIOnly InputMode;
    InputMode.SetWidgetToFocus(Dialog->FirstButton());
    InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(InputMode);
}

void AUOpenGolfPlayerController::CloseDrillDialog()
{
    if (!DrillDialog) return;
    // A game picked while another ran waits only in the open prompt.
    if (AUOpenGolfGameMode* Mode = GetRangeMode(*this); Mode && Mode->GetTrainingSession())
        Mode->GetTrainingSession()->CancelPendingDrill();
    if (auto* Viewport = GetWorld()->GetGameViewport()) Viewport->RemoveViewportWidgetContent(DrillDialog.ToSharedRef());
    DrillDialog.Reset();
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
    if (MainMenu && MainMenu->IsOpen()) MainMenu->EnterSession();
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
    SAssignNew(Scorecard,SCourseScorecard,Mode->GetScorecard(),Pars,Mode->GetHoleNumber(),Mode->IsRoundComplete()).Presentation(Info);
    Viewport->AddViewportWidgetContent(Scorecard.ToSharedRef(),110);
    TurnInput=0; AimHeldSeconds=0;
    if(PlayerInput)PlayerInput->FlushPressedKeys();
    FInputModeUIOnly Input;
    Input.SetWidgetToFocus(Scorecard); Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Input); bShowMouseCursor=true;
}

void AUOpenGolfPlayerController::ClearScoreWidgets()
{
    if(auto* Viewport=GetWorld()->GetGameViewport();Viewport && Scorecard)
        Viewport->RemoveViewportWidgetContent(Scorecard.ToSharedRef());
    Scorecard.Reset();
}

void AUOpenGolfPlayerController::CloseScorecard()
{
    if(!Scorecard)return;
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
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const bool bCanPlace = bPlacing && !bMainMenuOpen && Mode && Mode->CanPlaceTrainingBall();
    if (bPlacingBall == bCanPlace)
        return;
    bPlacingBall = bCanPlace;
    CurrentMouseCursor = bPlacingBall ? EMouseCursor::Crosshairs : EMouseCursor::Default;
    if (ULocalPlayer* LocalPlayer = GetLocalPlayer(); LocalPlayer && FSlateApplication::IsInitialized())
    {
        auto& Slate = FSlateApplication::Get();
        if (bPlacingBall && LocalPlayer->ViewportClient)
        {
            // The viewport queries the controller's cursor only while it has focus or mouse capture.
            // Clicking the Place Ball button can leave focus on the toolbar until the next ground click.
            const TSharedPtr<SViewport> Viewport = LocalPlayer->ViewportClient->GetGameViewportWidget();
            const TSharedPtr<FSlateUser> User = LocalPlayer->GetSlateUser();
            if (Viewport && User)
                Slate.SetUserFocus(User->GetUserIndex(), Viewport, EFocusCause::SetDirectly);
        }
        Slate.OnCursorSet();
    }
}

void AUOpenGolfPlayerController::HandleLeftClick()
{
    PlaceBallAtPointer();
}

bool AUOpenGolfPlayerController::PlaceBallAtPointer()
{
    if (!bPlacingBall)
        return false;
    if (const TOptional<FVector2D> OnMap = GetMapPointer())
        return PlaceBallOnMap(*OnMap);
    FVector2D ScreenPosition;
    if (!GetMousePosition(ScreenPosition.X, ScreenPosition.Y) || !PlaceBallAtScreen(ScreenPosition))
        return false;
    SetPlacingBall(false);
    return true;
}

TOptional<FVector2D> AUOpenGolfPlayerController::GetMapPointer() const
{
    const TSharedPtr<SHoleMinimap> Map = HoleMap.Pin();
    return Map ? Map->GetPointerWorld() : TOptional<FVector2D>();
}

bool AUOpenGolfPlayerController::PlaceBallAtScreen(const FVector2D& ScreenPosition)
{
    AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    FHitResult Ground;
    return Mode && FindBallPlacementGround(*Mode, ScreenPosition, Ground) && Mode->PlaceBallAt(Ground.ImpactPoint);
}

bool AUOpenGolfPlayerController::GetBallPlacementPreview(FHitResult& Ground) const
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!IsPlacingBall() || !Ball || Ball->IsMoving() || !Mode->CanPlaceTrainingBall())
        return false;
    // Over the hole map, the ground at the point the map shows, as a click or A there places it; not the world behind it.
    if (const TOptional<FVector2D> OnMap = GetMapPointer())
        return FindMapPlacementGround(*Mode, *OnMap, Ground) && Mode->CanPlaceBallAt(Ground.ImpactPoint);
    FVector2D ScreenPosition;
    return IsInViewportClient(GetWorld()->GetGameViewport()) && GetMousePosition(ScreenPosition.X, ScreenPosition.Y) &&
        FindBallPlacementGround(*Mode, ScreenPosition, Ground) && Mode->CanPlaceBallAt(Ground.ImpactPoint);
}

bool AUOpenGolfPlayerController::FindBallPlacementGround(const AUOpenGolfGameMode& Mode, const FVector2D& ScreenPosition, FHitResult& Ground) const
{
    const AUOpenGolfRange* Range = Mode.GetRange();
    FVector Origin, Direction;
    if (!Range || !IsValid(Range->Terrain) || !DeprojectScreenPositionToWorld(ScreenPosition.X, ScreenPosition.Y, Origin, Direction))
        return false;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(UOpenGolfPlaceBall), false, Mode.GetBall());
    FHitResult Hit;
    if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * PlaceReachCm, ECC_Visibility, Params))
        return false;
    return FindGroundBelow(Mode, Hit.ImpactPoint, Ground);
}

bool AUOpenGolfPlayerController::FindGroundBelow(const AUOpenGolfGameMode& Mode, const FVector& Point, FHitResult& Ground) const
{
    // Find the ground under the point, through any trees.
    const AUOpenGolfRange* Range = Mode.GetRange();
    return Range && IsValid(Range->Terrain) && Range->Terrain->GroundHitAt(Point, Ground, AUOpenGolfBall::ContactChannel)
        && Ground.ImpactNormal.Z > 0.7;
}

bool AUOpenGolfPlayerController::FindMapPlacementGround(const AUOpenGolfGameMode& Mode, const FVector2D& World, FHitResult& Ground) const
{
    // The ground query traces well above and below the point, so the map's sampled height only has to be close.
    const AUOpenGolfRange* Range = Mode.GetRange();
    const AOpenFairwayBall* Ball = Mode.GetBall();
    if (!Range || !Ball)
        return false;
    const FHoleMapField& Heights = Range->GetHoleMapHeights();
    const double Z = Heights.IsValid() ? Heights.At(World) : Ball->GetActorLocation().Z;
    return FindGroundBelow(Mode, FVector(World, Z), Ground);
}

bool AUOpenGolfPlayerController::PlaceBallOnMap(const FVector2D& World)
{
    AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    FHitResult Ground;
    if (!bPlacingBall || !Mode || !FindMapPlacementGround(*Mode, World, Ground) || !Mode->PlaceBallAt(Ground.ImpactPoint))
        return false;
    SetPlacingBall(false);
    return true;
}

bool AUOpenGolfPlayerController::IsShortGameView() const
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Ball || (!Mode->IsCourseRound() && !Mode->IsPractice()))
        return false;
    return OpenGolfPlay::IsShortGame(Mode->GetDistanceToCupM(), Ball->GetResult().Surface == EOpenFairwaySurface::Green);
}

void AUOpenGolfPlayerController::QuitGame()
{
    // Closes a standalone or packaged game; in the editor it ends Play.
    UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void AUOpenGolfPlayerController::PlayerTick(float DeltaTime)
{
    // Input runs first (Super), so TurnInput is this frame's A/D.
    Super::PlayerTick(DeltaTime);
    if(Scorecard)
        if(auto* M=GetRangeMode(*this);M && M->GetCardRevision()!=CardRevision)
        { CardRevision=M->GetCardRevision();Scorecard->UpdateScores(M->GetScorecard(),M->GetHoleNumber()); }
    if (bReplayPanelOpen && !CanUseManualShots()) SetReplayPanelOpen(false);
    AimHeldSeconds = TurnInput != 0.0f ? AimHeldSeconds + DeltaTime : 0.0f;
    if (TurnInput != 0.0f)
    {
        SetAimYaw(GetAimYaw() + TurnInput * OpenGolfPlay::AimTurnDegPerSecond(AimHeldSeconds, IsFineAim()) * DeltaTime);
    }
    UpdateShotCamera(DeltaTime, false);
    AdoptRangeWind();
    if (const AUOpenGolfGameMode* Mode = GetRangeMode(*this); Mode && Mode->GetRange() && Mode->GetRange()->GetCup() && Mode->GetBall())
        Mode->GetRange()->GetCup()->UpdatePinLift(Mode->GetBall()->GetActorLocation(), DeltaTime);
}

void AUOpenGolfPlayerController::UpdateShotCamera(float DeltaTime, bool bSnap)
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!ShotCamera || !Ball)
    {
        return;
    }

    bSnap = bSnap || GolfSettings::Get().ReducedMotion;
    // A ball in the water is watched where it went in, never followed down under the surface.
    const FVector BallLocation = Ball->IsInWater() ? Ball->GetWaterEntryLocation() : Ball->GetActorLocation();
    // Both views sit behind the ball along the aim line.
    const FRotator Aim(0.0f, Ball->AimYawDeg, 0.0f);
    if (IsBallOnTee(*Mode, *Ball))
    {
        const bool bShortGame = IsShortGameView();
        const FVector Desired = BallLocation + Aim.RotateVector(bShortGame ? ShortGameCameraOffset : TeeCameraOffset);
        // Along the putt, at the cup's height, so the ball sits low in the frame with the cup ahead.
        const FVector LookAt = bShortGame ? BallLocation + Aim.Vector() * FMath::Max(Mode->GetDistanceToCupM() * 100.0f, ShortGameMinLookCm) +
                                                FVector(0, 0, Mode->GetCupLocation().Z - BallLocation.Z)
                                          : BallLocation + Aim.RotateVector(TeeCameraTarget);
        // Aim from the final camera spot, never from the camera's path, so the view cannot flip
        // while the camera passes over the aim point on its way back.
        const FQuat TeeRotation = (LookAt - Desired).Rotation().Quaternion();
        if (bSnap)
        {
            bReturningToTee = false;
        }
        else if (!bCameraAtTee)
        {
            bReturningToTee = true;
            ReturnElapsed = 0.0f;
            ReturnStartLocation = ShotCamera->GetActorLocation();
            ReturnStartRotation = ShotCamera->GetActorQuat();
        }
        bCameraAtTee = true;
        // The glide starts from wherever the cup zoom left the camera.
        CupZoom = 0.0f;

        if (!bReturningToTee)
        {
            // The teed ball is still, so the camera holds its spot exactly and A/D turns orbit without lag.
            ShotCamera->SetActorLocationAndRotation(Desired, TeeRotation);
            return;
        }
        ReturnElapsed += DeltaTime;
        const float Alpha = FMath::SmoothStep(0.0f, 1.0f, ReturnElapsed / TeeReturnSeconds);
        bReturningToTee = Alpha < 1.0f;
        ShotCamera->SetActorLocationAndRotation(FMath::Lerp(ReturnStartLocation, Desired, Alpha), FQuat::Slerp(ReturnStartRotation, TeeRotation, Alpha));
        return;
    }

    if (GolfSettings::Get().FixedCamera || GolfSettings::Get().ReducedMotion) return;
    if (bCameraAtTee)
    {
        FollowDelayElapsed = 0.0f;
    }
    bCameraAtTee = false;
    bReturningToTee = false;
    if (!bSnap && FollowDelayElapsed < FollowDelaySeconds)
    {
        FollowDelayElapsed += DeltaTime;
        return;
    }
    UpdateCupZoom(*Ball, DeltaTime, bSnap);
    const FVector Desired = BallLocation + Aim.RotateVector(FMath::Lerp(FollowOffset, CupZoomOffset, CupZoom));
    const float CameraSpeed = FMath::Lerp(FollowSpeed, CupCameraFollowSpeed, CupZoom);
    FVector Location = bSnap ? Desired : FMath::VInterpTo(ShotCamera->GetActorLocation(), Desired, DeltaTime, CameraSpeed);
    if (Ball->IsInWater())
        Location.Z = FMath::Max(Location.Z, Ball->GetWaterLevelCm() + WaterCameraClearanceCm);
    // Aim at the ball so it stays in frame while the camera catches up, then tilt up to frame it low.
    FRotator DesiredRotation = (BallLocation - Location).Rotation();
    DesiredRotation.Pitch += FollowFramingPitch;
    const FRotator Rotation = bSnap ? DesiredRotation : FMath::RInterpTo(ShotCamera->GetActorRotation(), DesiredRotation, DeltaTime, CameraSpeed * 2.0f);
    ShotCamera->SetActorLocationAndRotation(Location, Rotation);
}

void AUOpenGolfPlayerController::UpdateCupZoom(const AOpenFairwayBall& Ball, float DeltaTime, bool bSnap)
{
    // Close on a holed ball until it is teed up again. A moving ball only within CupZoomStartM of a cup, so the view
    // backs out as it rolls away, to the normal distance by 8 ft past, and once a miss stops.
    if (!GolfSettings::Get().CupZoom) { CupZoom = 0; return; }
    float Target = Ball.IsHoled() ? 1.0f : 0.0f;
    if (!Ball.IsHoled() && Ball.IsMoving())
    {
        // In 3D, so a shot flying over the flag does not close in.
        double NearestCm = TNumericLimits<double>::Max();
        for (const FVector& Cup : Ball.GetCupLocations())
            NearestCm = FMath::Min(NearestCm, FVector::Dist(Ball.GetActorLocation(), Cup));
        Target = OpenGolfPlay::CupZoomAmount(static_cast<float>(NearestCm / 100.0));
    }
    CupZoom = bSnap ? Target : FMath::FInterpTo(CupZoom, Target, DeltaTime, Target > CupZoom ? CupZoomInSpeed : CupZoomOutSpeed);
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
    if (bMainMenuOpen) return false;
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    // Turning mid-shot or under a stopped ball's result would change how its offline is measured.
    if (!Ball || !IsBallOnTee(*Mode, *Ball))
    {
        return false;
    }
    // Any direction: round a dogleg, out of trees, or back past the ball.
    Ball->AimYawDeg = FRotator::NormalizeAxis(Degrees);
    // Face the teed ball along the new line, as a re-tee does.
    Ball->SetActorRotation(FRotator(0.0f, Ball->AimYawDeg, 0.0f));
    return true;
}

bool AUOpenGolfPlayerController::NudgeAim(int32 Direction)
{
    return SetAimYaw(GetAimYaw() + FMath::Sign(Direction) * (IsFineAim() ? OpenGolfPlay::FineAimTapStepDeg : OpenGolfPlay::AimTapStepDeg));
}

bool AUOpenGolfPlayerController::AimToward(const FVector2D& WorldPoint, double MinDistanceCm)
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    // While placing, a click chooses the lie; SetAimYaw refuses the rest (menu open, ball not at address).
    if (!Ball || bPlacingBall)
        return false;
    const FVector2D Delta = WorldPoint - FVector2D(Ball->GetActorLocation());
    if (Delta.Size() <= MinDistanceCm || !SetAimYaw(FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X))))
        return false;
    AimTargetDistanceCm = Delta.Size();
    AimTargetLie = FVector2D(Ball->GetActorLocation());
    return true;
}

double AUOpenGolfPlayerController::GetAimTargetDistanceCm() const
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Ball)
        return 0.0;
    // Within a centimetre is the same lie: the re-tee puts the ball back exactly.
    if (AimTargetLie && AimTargetLie->Equals(FVector2D(Ball->GetActorLocation()), 1.0))
        return AimTargetDistanceCm;
    return Mode->GetDistanceToCupM() * 100.0;
}

float AUOpenGolfPlayerController::GetAimOffsetDeg() const
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    return Ball ? FRotator::NormalizeAxis(Ball->AimYawDeg - AimCenterDeg(*Mode, *Ball)) : 0.0f;
}

float AUOpenGolfPlayerController::GetAimYaw() const
{
    const AUOpenGolfGameMode* Mode = GetRangeMode(*this);
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    return Ball ? Ball->AimYawDeg : 0.0f;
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
    if (MainMenu.IsValid()) MainMenu->Open();
}

void AUOpenGolfPlayerController::OpenGeneralSettings()
{
    if (MainMenu.IsValid()) MainMenu->OpenGeneralSettings();
}

bool AUOpenGolfPlayerController::IsPauseMenu() const
{
    return MainMenu.IsValid() && MainMenu->IsPauseMenu();
}

void AUOpenGolfPlayerController::ReturnToMainMenu()
{
    // The MainMenu option makes the reloaded controller open the menu, even under -NoMainMenu (automation).
    TravelToMenu(ReturnToMainMenuOption);
}

void AUOpenGolfPlayerController::SetMainMenuOpen(bool bOpen)
{
    bMainMenuOpen = bOpen;
    TurnInput = 0; AimHeldSeconds = 0; bFineAimHeld = false;
    if (PlayerInput) PlayerInput->FlushPressedKeys();
    if (bOpen)
    {
        SetPlacingBall(false); SetWindPanelOpen(false); SetReplayPanelOpen(false);
        FInputModeUIOnly Mode;
        if (MainMenu.IsValid()) Mode.SetWidgetToFocus(MainMenu);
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

void AUOpenGolfPlayerController::HandleMenuBack() { if(Scorecard)CloseScorecard();else if(MainMenu.IsValid()) MainMenu->NavigateBack(); }
