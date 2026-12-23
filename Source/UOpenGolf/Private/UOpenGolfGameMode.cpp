// SPDX-License-Identifier: MIT
#include "UOpenGolfGameMode.h"
#include "GameModeLog.h"
#include "OpenGolfSettings.h"
#include "GolfGimmieIndicator.h"
#include "GreenGrid/GreenGrid.h"
#include "GolfCourseDefinition.h"
#include "Kismet/GameplayStatics.h"
#include "Course/CourseClubs.h"
#include "Course/GolfCourseSubsystem.h"
#include "Course/RoundConditions.h"

#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "OpenGolfGameUserSettings.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "OpenFairwayBall.h"
#include "Hole/OpenGolfCupComponent.h"
#include "UOpenGolfBall.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "ShotRecording.h"
#include "ShotRecordingComponent.h"
#include "Training/TrainingSession.h"
#include "OpenGolfOnlineSubsystem.h"
#include "TimerManager.h"
#include "UOpenGolfHUD.h"
#include "UOpenGolfPlayerController.h"
#include "OpenGolfFlagstickComponent.h"
#include "UOpenGolfRange.h"
#include "OpenGolfTurfStreamer.h"

DEFINE_LOG_CATEGORY(LogUOpenGolfGameMode);

AUOpenGolfGameMode::AUOpenGolfGameMode()
{
    HUDClass = AUOpenGolfHUD::StaticClass();
    PlayerControllerClass = AUOpenGolfPlayerController::StaticClass();
    DefaultPawnClass = nullptr;
    RangeClass = AUOpenGolfRange::StaticClass();
    Recording = CreateDefaultSubobject<UShotRecordingComponent>(TEXT("ShotRecording"));
}

void AUOpenGolfGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    if (auto* Settings = GEngine ? Cast<UOpenGolfGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr)
        Settings->ApplyUpscaling();
    const UGolfCourseDefinition* Course = UGolfCourseSubsystem::FindCourse(Options);
    Round.Reset(Course);
    // The round's setup is read in StartPlay, once the player's preferences (its defaults) are loaded.
    RoundOptions = Options;
    PlayMode = Course ? EOpenGolfPlayMode::Hole : EOpenGolfPlayMode::Range;
    if (Course)
        UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Course round: %s."), *Course->DisplayName.ToString());
}

bool AUOpenGolfGameMode::IsRoundComplete() const
{
    // A course without a layout, or Hole mode without a course, is a single hole.
    return IsCourseRound() && Round.IsComplete();
}

bool AUOpenGolfGameMode::GetRoundWind(float& OutMph, float& OutWorldFromDeg) const
{
    if (!GetCourse())
        return false;
    OutMph = Round.GetSetup().WindMph();
    OutWorldFromDeg = Round.GetSetup().WindFromDeg;
    return true;
}

void AUOpenGolfGameMode::ReadRoundSetup(const OpenGolfPlay::FOpenGolfRoundSetup* Setup)
{
    const UGolfCourseDefinition* Course = GetCourse();
    Round.Reset(Course);
    if (!Course)
        return;
    const int32 HoleCount = RoundConditions::HoleCount(*Course);
    const int32 TeeCount = RoundConditions::TeeCount(*Course);
    OpenGolfPlay::FOpenGolfRoundSetup RoundSetup;
    if (Setup)
    {
        RoundSetup = *Setup;
        RoundSetup.Validate(HoleCount, TeeCount);
    }
    else
    {
        // A travel URL without a wind (a round started from the command line or the Course Designer) rolls its own.
        OpenGolfPlay::FOpenGolfRoundSetup Defaults = RoundConditions::Defaults(*Course, GolfSettings::Get());
        RoundConditions::RollWind(Defaults);
        RoundSetup = OpenGolfPlay::FOpenGolfRoundSetup::FromOptions(RoundOptions, Defaults, HoleCount, TeeCount);
        // The group travels beside the URL options (UGolfCourseSubsystem::TravelRoster).
        RoundSetup.Players = MoveTemp(GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>()->TravelRoster);
    }
    TArray<int32> Order;
#if WITH_EDITOR
    // The Course Designer's preview plays from its hole to the last.
    if (!Setup && HoleCount > 0 && GetWorld()->WorldType == EWorldType::PIE && UGameplayStatics::HasOption(RoundOptions, TEXT("PreviewHole")))
        for (int32 Index = FMath::Clamp(UGameplayStatics::GetIntOption(RoundOptions, TEXT("PreviewHole"), 1) - 1, 0, HoleCount - 1); Index < HoleCount; ++Index)
            Order.Add(Index);
#endif
    // A round started without a group (the Course Designer, the command line, tests) is played by the account signed in
    // here, or a guest.
    const UGameInstance* Instance = GetGameInstance();
    const UOpenGolfOnlineSubsystem* Online = Instance ? Instance->GetSubsystem<UOpenGolfOnlineSubsystem>() : nullptr;
    Round.Start(*Course, RoundSetup, Online ? Online->GetDisplayName() : FString(), MoveTemp(Order));
    UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Round setup:%s."), *Round.GetSetup().ToOptions().Replace(TEXT("?"), TEXT(" ")));
}

EGolfPenalty AUOpenGolfGameMode::GetRecentPenalty() const
{
    const float Seconds = GetPenaltySeconds();
    return Seconds >= 0 && Seconds < PenaltyNoticeS ? LastPenalty : EGolfPenalty::None;
}

float AUOpenGolfGameMode::GetPenaltySeconds() const
{
    const UWorld* World = GetWorld();
    return World && LastPenaltyTime >= 0 ? static_cast<float>(World->GetTimeSeconds() - LastPenaltyTime) : -1.0f;
}

void AUOpenGolfGameMode::PrepareNextHole()
{
    UOpenGolfTurfStreamerSubsystem* Turf = GetWorld() ? GetWorld()->GetSubsystem<UOpenGolfTurfStreamerSubsystem>() : nullptr;
    const FGolfCourseHole* Next = Round.GetNextHole();
    if (!Turf || !Next)
        return;
    // Where ActivateCourseHole will put the ball: the round's tee, or the first aim point of a hole without one.
    const FGolfCourseTee* Tee = Next->FindTee(Round.GetTeeSet());
    Turf->SetNextTee(Tee ? Tee->PositionCm : Next->RoutingCm.IsEmpty() ? Next->CupCm : Next->RoutingCm[0]);
}

void AUOpenGolfGameMode::ActivateCourseHole()
{
    const FGolfCourseHole* Played = Round.GetHole();
    if (!Played)
        return;
    // On the card before anything can stop it from being set up: everything that reads the score looks this hole up.
    Round.StartHole(FVector::ZeroVector);
    Round.MarkCardChanged();
    if (!Range || !Ball)
        return;
    const FGolfCourseHole& Hole = *Played;
    const auto* Tee = Hole.FindTee(Round.GetTeeSet());
    FVector TeeCm = Tee ? Tee->PositionCm : FVector::ZeroVector;
    FVector AimCm = Hole.RoutingCm.IsEmpty() ? Hole.CupCm : Hole.RoutingCm[0];
    if (!Tee)
    {
        // The course build refuses such a hole (course_validate.py). Should one ship, the round goes on from its first aim point.
        UE_LOG(LogUOpenGolfGameMode, Error, TEXT("Hole %d has no tees; it is played from its first aim point."), GetHoleNumber());
        TeeCm = AimCm;
        AimCm = Hole.CupCm;
    }
    Range->SetCourseHole(TeeCm, Hole.CupCm, Hole.RoutingCm);
    Ball->SetCups({Range->GetCup()->GetCupDescriptor()});
    OpeningAimDeg = OpenGolfPlay::BearingDeg(TeeCm, AimCm, 0);
    Round.StartHole(Range->GetTeeLocation());
    ResetToTeeForPlay();
}

void AUOpenGolfGameMode::StartPlay()
{
    GolfSettings::Load();
    ReadRoundSetup(nullptr);
    Recording->StartSession();
    UWorld* World = GetWorld();
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    UClass* SpawnClass = RangeClass ? RangeClass.Get() : AUOpenGolfRange::StaticClass();
    for (TActorIterator<AUOpenGolfRange> It(World); It; ++It)
    {
        if (Range)
        {
            // Play must still start (every actor's BeginPlay depends on it), so use the first one.
            UE_LOG(LogUOpenGolfGameMode, Error, TEXT("The map contains multiple range controllers; using %s and ignoring %s. Keep exactly one."),
                *Range->GetName(), *It->GetName());
            continue;
        }
        Range = *It;
    }
    if (!Range)
        Range = World->SpawnActor<AUOpenGolfRange>(SpawnClass, FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (ensure(Range))
    {
        Range->BuildDefaultLayout();
        Ball = World->SpawnActor<AUOpenGolfBall>(Range->GetTeeLocation() + FVector::UpVector * 10.0f, FRotator::ZeroRotator, Params);
    }
    if (Ball)
    {
        Ball->OnBallAtRest.AddDynamic(this, &ThisClass::HandleBallAtRest);
        Ball->PoleRadiusCm = UOpenGolfFlagstickComponent::PoleDiameterCm * 0.5f;
        // Training keeps the last shots' tracers; a course round shows only the shot in play.
        if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
            PresentedBall->SetKeepsShotHistory(GetPlayRules().IsTraining());
    }
    if (GetPlayRules().IsTraining()) CreateTrainingSession();
    ActiveHole().Start(GetPar());
    if (Range) { MapWindMph = Range->WindSpeedMph; MapWindFromDeg = Range->WindFromDeg; }
    StartSessionDefaults();
    SelectClubForLie();

    if (UOpenLaunchMonitorSubsystem* LaunchMonitor = GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>())
    {
        ShotHandle = LaunchMonitor->OnShotReceivedNative.AddUObject(this, &ThisClass::HandleShot);
        ClubDataHandle = LaunchMonitor->OnClubDataReceivedNative.AddUObject(this, &ThisClass::HandleClubData);
    }

    GetWorldTimerManager().SetTimer(RecordingTimer, FTimerDelegate::CreateWeakLambda(this, [this]
                                                        {
        Recording->Poll();
        if (GimmieIndicator && Range)
            GimmieIndicator->UpdateIndicator(Range->Terrain, GetCupLocation(), SessionGimmieFeet,
                GetPlayRules().ShowsGimmieRing(*this));
        // The hole's own cup, not a drill's moved one: the grid stays on the green while a target sits out on the range.
        if (GreenGrid && Range && Range->HasActorBegunPlay())
            GreenGrid->Update(Range->Terrain, Range->GetOriginalCup().Position, Range->GetTeeLocation(),
                IsBallAtAddress() ? TOptional<FVector>(Ball->GetActorLocation()) : TOptional<FVector>(), bShowGreenGrid); }),
        0.1f, true);

    // Spawn the range before players start so the controller can find the ball.
    GolfSettings::ApplyRuntime(World);
    Super::StartPlay();
    // Every actor's BeginPlay has run, so the sky's own reset to its defaults is behind us. Rounds are played in daylight.
    if (GetCourse())
        RoundConditions::ApplyDaylight(World);
    ActivateCourseHole();
    if (Ball && Range && Range->GetCup())
        Ball->SetCups({Range->GetCup()->GetCupDescriptor()});
}

void AUOpenGolfGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (IsValid(Ball))
        Ball->OnBallAtRest.RemoveDynamic(this, &ThisClass::HandleBallAtRest);
    GetWorldTimerManager().ClearTimer(ResetTimer);
    GetWorldTimerManager().ClearTimer(AddressTimer);
    GetWorldTimerManager().ClearTimer(RecordingTimer);
    if (UGameInstance* GameInstance = GetGameInstance())
    {
        if (UOpenLaunchMonitorSubsystem* LaunchMonitor = GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>())
        {
            LaunchMonitor->OnShotReceivedNative.Remove(ShotHandle);
            LaunchMonitor->OnClubDataReceivedNative.Remove(ClubDataHandle);
        }
    }
    Recording->StopSession();
    Super::EndPlay(EndPlayReason);
}

void AUOpenGolfGameMode::CreateTrainingSession()
{
    Training = GetWorld()->SpawnActor<ATrainingSession>();
}

bool AUOpenGolfGameMode::IsDrillActive() const
{
    return Training && Training->Active();
}

bool AUOpenGolfGameMode::CanPlaceTrainingBall() const
{
    return GetPlayRules().IsTraining() && (!IsDrillActive() || Training->Active()->AllowsPlacement());
}

void AUOpenGolfGameMode::ResetBallToTee()
{
    if (!IsDrillActive()) ResetToTeeForPlay();
}

void AUOpenGolfGameMode::ResetToTeeForPlay()
{
    ActiveHole().Start(GetPar());
    LastScoredShot = INDEX_NONE;
    GetPlayRules().OnRestart(*this);
    Recording->CancelShot();
    PlaceOnTee();
}

void AUOpenGolfGameMode::ResetBall()
{
    if (!IsDrillActive()) ResetForPlay();
}

void AUOpenGolfGameMode::ResetForPlay()
{
    if (!ActiveHole().bPractice)
    {
        ResetToTeeForPlay();
        return;
    }
    Recording->CancelShot();
    GetWorldTimerManager().ClearTimer(ResetTimer);
    GetWorldTimerManager().ClearTimer(AddressTimer);
    HoledTime = -1.0;
    if (Ball)
    {
        if (auto* Presented = Cast<AUOpenGolfBall>(Ball)) Presented->ResetShotTrail();
        // Keep the player's aim (A/D): placing aimed the ball at the cup once, and PlaceAt faces it down the aim line.
        if (Training) Training->LeaveFinishedBall();
        Ball->PlaceAt(PracticeOrigin);
    }
    bAddressReady = true;
}

void AUOpenGolfGameMode::PlaceOnTee(bool bSelectClub)
{
    GetWorldTimerManager().ClearTimer(ResetTimer);
    GetWorldTimerManager().ClearTimer(AddressTimer);
    HoledTime = -1.0;
    bAddressReady = true;
    if (Ball && Range)
    {
        if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
            PresentedBall->ResetShotTrail();
        GetPlayRules().OnTeedUp(*this);
        if (Training) Training->LeaveFinishedBall();
        Ball->PlaceAt(Range->GetTeeLocation() + FVector::UpVector * 10.0f);
        if (bSelectClub)
            SelectClubForLie();
    }
}

#if WITH_DEV_AUTOMATION_TESTS
bool AUOpenGolfGameMode::SetPlayMode(EOpenGolfPlayMode Mode, const UGolfCourseDefinition* InCourse, const OpenGolfPlay::FOpenGolfRoundSetup* Setup)
{
    if (Ball && Ball->IsMoving())
        return false;
    if (Training)
    {
        Training->ExitDrill();
        Training->Destroy();
        Training = nullptr;
    }
    PlayMode = Mode;
    if (GetPlayRules().IsTraining()) CreateTrainingSession();
    if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
        PresentedBall->SetKeepsShotHistory(GetPlayRules().IsTraining());
    Round.Reset(GetPlayRules().IsTraining() ? nullptr : InCourse);
    const UGolfCourseDefinition* Course = GetCourse();
    OpenGolfPlay::FOpenGolfRoundSetup Defaults = Course ? RoundConditions::Defaults(*Course, GolfSettings::Get()) : OpenGolfPlay::FOpenGolfRoundSetup();
    if (Course && !Setup)
        RoundConditions::RollWind(Defaults);
    // A new round: its card and holes done start empty.
    ReadRoundSetup(Setup ? Setup : &Defaults);
    if (Course) RoundConditions::ApplyDaylight(GetWorld());
    if (Course && !Course->Layout.IsEmpty()) ActivateCourseHole();
    UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Play mode: %s."), GetPlayRules().IsTraining() ? TEXT("range") : TEXT("hole"));
    if (GetPlayRules().IsTraining()) StartSessionDefaults();
    ResetBallToTee();
    return true;
}

#endif

bool AUOpenGolfGameMode::CanPlaceBallAt(const FVector& Location) const
{
    return CanPlaceTrainingBall() && Ball && !Ball->IsMoving() && OpenGolfPlay::CanPlaceBallAt(Location, Range ? Range->GetCupLocation() : FVector::ZeroVector);
}

bool AUOpenGolfGameMode::PlaceBallAt(const FVector& Location)
{
    if (!CanPlaceBallAt(Location))
        return false;
    GetWorldTimerManager().ClearTimer(ResetTimer);
    GetWorldTimerManager().ClearTimer(AddressTimer);
    Recording->CancelShot();
    // A finished hole starts over; either way the hole is now practice.
    ActiveHole().Start(GetPar());
    ActiveHole().bPractice = true;
    HoledTime = -1.0;
    if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
        PresentedBall->ResetShotTrail();
    if (Training) Training->LeaveFinishedBall();
    Ball->PlaceAt(Location + FVector::UpVector * 10.0f);
    PracticeOrigin = Ball->GetActorLocation();
    AimAtCup();
    bAddressReady = true;
    return true;
}

bool AUOpenGolfGameMode::HasCupInPlayFrom(const FVector& Location) const
{
    return Range && Range->GetCupInPlay(Location);
}

bool AUOpenGolfGameMode::HasCupInPlay() const
{
    return Range && HasCupInPlayFrom(Ball ? Ball->GetActorLocation() : Range->GetTeeLocation());
}

FVector AUOpenGolfGameMode::GetCupLocation() const
{
    if (!Range)
        return FVector::ZeroVector;
    return HasCupInPlay() ? Range->GetCupLocation() : Range->GetTargetLineEnd();
}

float AUOpenGolfGameMode::GetLineDeg() const
{
    if (!Ball || !Range)
        return 0.0f;
    if (HasCupInPlay())
        return OpenGolfPlay::BearingDeg(Ball->GetActorLocation(), Range->GetCupLocation(), Ball->AimYawDeg);
    // Parallel to the target line, not at its end: a ball placed to one side still plays straight down the range.
    return OpenGolfPlay::BearingDeg(Range->GetTeeLocation(), Range->GetTargetLineEnd());
}

float AUOpenGolfGameMode::GetDistanceToCupM() const
{
    return Ball ? DistanceToCupFromM(Ball->GetActorLocation()) : 0.0f;
}

float AUOpenGolfGameMode::DistanceToCupFromM(const FVector& Location) const
{
    if (!Range)
        return static_cast<float>(Location.Size2D()) / 100.0f;
    const FVector Cup = HasCupInPlayFrom(Location) ? Range->GetCupLocation() : Range->GetTargetLineEnd();
    return static_cast<float>(FVector::Dist2D(Location, Cup)) / 100.0f;
}

bool AUOpenGolfGameMode::IsBallAtAddress() const
{
    return GetPlayRules().IsBallAtAddress(*this);
}

float AUOpenGolfGameMode::GetHoledSeconds() const
{
    return HoledTime >= 0.0 && GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds() - HoledTime) : -1.0f;
}

void AUOpenGolfGameMode::AimAtCup()
{
    if (!Ball)
        return;
    Ball->AimYawDeg = GetLineDeg();
    Ball->SetActorRotation(FRotator(0.0f, Ball->AimYawDeg, 0.0f));
}

void AUOpenGolfGameMode::ReadyForNextShot()
{
    if (!Ball || Ball->IsMoving() || GetPlayRules().IsTraining())
        return;
    AimAtCup();
    bAddressReady = true;
}

void AUOpenGolfGameMode::AddressNextShot()
{
    // A group has seen the stopped shot; the next golfer takes the turn with the ball at their lie.
    if (HandOff())
        return;
    ReadyForNextShot();
    // Only here, never as a shot arrives: the club in hand then is the club the shot was hit with. A club the player
    // picked while the stopped shot was shown is kept.
    const UGameInstance* GameInstance = GetGameInstance();
    const auto* LaunchMonitor = GameInstance ? GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
    if (LaunchMonitor && LaunchMonitor->GetClub() == ClubAtRest)
        SelectClubForLie();
}

bool AUOpenGolfGameMode::IsBallOnTee() const
{
    return Ball && Range && FVector::Dist2D(Ball->GetActorLocation(), Range->GetTeeLocation()) <= OpenGolfPlay::TeeBoxRadiusM * 100.0;
}

const UOpenGolfLieRules& AUOpenGolfGameMode::GetLieRules() const
{
    return GetCourse() ? GetCourse()->GetLieRules() : *GetDefault<UOpenGolfLieRules>();
}

FOpenGolfLieCut AUOpenGolfGameMode::GetLieCut() const
{
    const UGameInstance* GameInstance = GetGameInstance();
    const auto* LaunchMonitor = GameInstance ? GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
    // Training penalises a lie too, by the standard rules (GetLieRules without a course), but only the lie the next shot
    // is hit from: a ball placed for practice, waiting at its spot. Any other Training shot is hit from the tee, and a
    // practice shot from where it was placed. A ball in the water is played again from its last lie.
    if (!Ball || !LaunchMonitor || Ball->IsHoled() || Ball->IsInWater() || !GetPlayRules().PenalisesLie(*this) || IsBallOnTee())
        return FOpenGolfLieCut();
    // Sand out on the open range is never greenside, however near the end of the target line it lies.
    const float ToCupM = HasCupInPlay() ? GetDistanceToCupM() : TNumericLimits<float>::Max();
    return GetLieRules().CutFor(Ball->GetResult().Surface, ToCupM, CourseClubs::Group(LaunchMonitor->GetClub()));
}

void AUOpenGolfGameMode::SelectClubForLie()
{
    UGameInstance* GameInstance = GetGameInstance();
    auto* LaunchMonitor = GameInstance ? GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
    if (GetPlayRules().IsTraining() || GolfSettings::Get().AutoClub == 0 || !Ball || !LaunchMonitor || Ball->IsMoving() || Ball->IsHoled())
        return;
    CourseClubs::FAdvice Advice;
    Advice.DistanceToCupM = GetDistanceToCupM();
    Advice.Surface = Ball->GetResult().Surface;
    Advice.bOnTee = IsBallOnTee();
    Advice.Rules = &GetLieRules();
    const ELaunchMonitorClub Club = CourseClubs::Recommend(Advice);
    // Unchanged, nothing is sent: SetClub also tells the launch monitor.
    if (Club != LaunchMonitor->GetClub())
        LaunchMonitor->SetClub(Club);
}

void AUOpenGolfGameMode::SetRecordShots(bool bRecord)
{
    Recording->SetRecording(bRecord);
}

bool AUOpenGolfGameMode::IsRecordingShots() const
{
    return Recording->IsRecording();
}

int32 AUOpenGolfGameMode::GetRecordedShotCount() const
{
    return Recording->GetSavedShotCount();
}

int32 AUOpenGolfGameMode::GetFailedRecordingCount() const
{
    return Recording->GetFailedSaveCount();
}

FString AUOpenGolfGameMode::GetRecordingError() const
{
    return Recording->GetLastError();
}

FString AUOpenGolfGameMode::GetRecordingFolder() const
{
    return Recording->GetSessionFolder();
}

void AUOpenGolfGameMode::HandleBallAtRest(const FOpenFairwayShotResult& Result)
{
    if (Training) Training->RememberRest(Result);
    Recording->OnBallAtRest(Result);
    // Training has no penalties: a ball in the water is only named, and tees up as usual.
    if (ActiveHole().bPractice)
    {
        NoteHazard(Result);
        if (Result.bHoled) HoledTime = GetWorld()->GetTimeSeconds();
        if (GolfSettings::Get().AutoTee > 0)
            GetWorldTimerManager().SetTimer(ResetTimer, this, &ThisClass::ResetAfterShot, float(GolfSettings::Get().AutoTee), false);
        return;
    }
    GetPlayRules().OnBallAtRest(*this, Result);
}

EGolfPenalty AUOpenGolfGameMode::NoteHazard(const FOpenFairwayShotResult& Result)
{
    const EGolfPenalty Hazard = Ball ? OpenGolfPlay::PenaltyAt(GetWorld(), GetCourse(), GetHoleNumber(), Result, Ball->GetActorLocation()) : EGolfPenalty::None;
    if (Hazard != EGolfPenalty::None)
    {
        LastPenalty = Hazard;
        LastPenaltyTime = GetWorld()->GetTimeSeconds();
    }
    return Hazard;
}

void AUOpenGolfGameMode::FinishRound()
{
    if (GetPlayRules().IsTraining() || !Round.IsHoleToFinish())
        return;
    if (HandOff()) return;
    Round.FinishHole();
    if (IsRoundComplete())
        OnRoundComplete.Broadcast();
    else if (Round.AdvanceHole())
        ActivateCourseHole();
}

void AUOpenGolfGameMode::ResetAfterShot()
{
    // A ball launched directly (not through HandleShot) during the wait finishes its shot.
    if (Ball && !Ball->IsMoving())
    {
        ResetForPlay();
    }
}

bool AUOpenGolfGameMode::ToLaunch(const FLaunchMonitorShot& Shot, FOpenFairwayLaunch& OutLaunch)
{
    if (Shot.BallSpeedSource == ELaunchMonitorValueSource::Missing || Shot.VerticalLaunchSource == ELaunchMonitorValueSource::Missing)
    {
        return false;
    }

    OutLaunch = FOpenFairwayLaunch();
    OutLaunch.BallSpeedMph = Shot.GetBallSpeedMph();
    OutLaunch.VerticalLaunchDeg = Shot.VerticalLaunchDeg;
    // An unmeasured direction is straight; unmeasured spin is derived or left out, never invented.
    OutLaunch.HorizontalLaunchDeg = Shot.HorizontalLaunchSource == ELaunchMonitorValueSource::Missing ? 0.0f : Shot.HorizontalLaunchDeg;
    OutLaunch.bHasBackSpin = Shot.BackSpinSource != ELaunchMonitorValueSource::Missing;
    OutLaunch.BackSpinRpm = Shot.BackSpinRpm;
    OutLaunch.bHasSideSpin = Shot.SideSpinSource != ELaunchMonitorValueSource::Missing;
    OutLaunch.SideSpinRpm = Shot.SideSpinRpm;
    OutLaunch.bHasTotalSpin = Shot.TotalSpinSource != ELaunchMonitorValueSource::Missing;
    OutLaunch.TotalSpinRpm = Shot.TotalSpinRpm;
    OutLaunch.bHasSpinAxis = Shot.SpinAxisSource != ELaunchMonitorValueSource::Missing;
    OutLaunch.SpinAxisDeg = Shot.SpinAxisDeg;
    return true;
}

void AUOpenGolfGameMode::HandleShot(const FLaunchMonitorShot& Shot)
{
    UOpenLaunchMonitorSubsystem* LaunchMonitor = GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>();
    // A refused shot is reported, so an Open Connect connector receives an error rather than a confirmation.
    auto Reject = [LaunchMonitor, &Shot](const TCHAR* Reason) { if (LaunchMonitor) LaunchMonitor->RejectShot(Shot.ShotNumber, Reason); };
    const auto* Player = Cast<AUOpenGolfPlayerController>(GetWorld()->GetFirstPlayerController());
    if (Player && (Player->IsMainMenuOpen() || Player->IsScorecardOpen() || Player->IsDrillDialogOpen()))
    {
        Reject(TEXT("UOpenGolf menu is open; shot ignored"));
        return;
    }
    const auto* OnlinePermission = GetGameInstance()->GetSubsystem<UOpenGolfOnlineSubsystem>();
    if (!(OnlinePermission && OnlinePermission->HasPermission(TEXT("ogolf:admin"))) &&
        !(LaunchMonitor && ShotRecording::IsRecordable(Shot, LaunchMonitor->GetConnectionState())))
    {
        Reject(TEXT("Connect a launch monitor to hit shots"));
        return;
    }
    FOpenFairwayLaunch CheckedLaunch;
    if (!Ball || !ToLaunch(Shot, CheckedLaunch))
    {
        Reject(TEXT("Shot needs ball speed and vertical launch angle"));
        return;
    }
    // A drill's reason, a finished hole, or a ball still moving.
    if (const FString RulesReason = GetPlayRules().RejectShot(*this); !RulesReason.IsEmpty())
    {
        Reject(*RulesReason);
        return;
    }
    GetPlayRules().BeforeShot(*this);
    GetWorldTimerManager().ClearTimer(AddressTimer);
    // A course lie takes its penalty off the measured launch (Docs/Architecture.md); the recorders keep the shot as measured.
    const FOpenGolfLieCut LieCut = GetLieCut();
    const FOpenFairwayLaunch PlayedLaunch = OpenGolfPlay::ApplyLieCut(CheckedLaunch, LieCut);
    if (!LieCut.IsNone() && LaunchMonitor)
        UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Lie %s, %s: ball speed -%.0f%%, spin -%.0f%%."), *UEnum::GetValueAsString(Ball->GetResult().Surface),
            *UOpenLaunchMonitorSubsystem::GetClubDisplayName(LaunchMonitor->GetClub()).ToString(), LieCut.BallSpeedPct, LieCut.SpinPct);
    // Only Training shots are saved to files; a course round never records.
    if (LaunchMonitor)
        Recording->OnShot(Shot, *LaunchMonitor, GetPlayRules().IsTraining(), GetPlayRules().IsTraining() && !ActiveHole().bPractice);
    // Range mode hits from the tee; Hole mode from wherever the ball lies.
    PreviousLie = Ball->GetActorLocation();
    if (Ball->Launch(PlayedLaunch))
    {
        bAddressReady = false;
        FOpenFairwayShotResult Launched;
        bShotFromGreen = Ball->GetShotResult(Launched) && Launched.Surface == EOpenFairwaySurface::Green;
        FOpenFairwayShotResult Result;
        if (Ball->GetShotResult(Result))
            Recording->BindSimulation(Shot.ShotNumber, Result.ShotNumber);
        if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
            PresentedBall->StartShotTrail();
    }
    else
    {
        Reject(TEXT("The ball could not be launched"));
        Recording->CancelShot();
    }
}

void AUOpenGolfGameMode::HandleClubData(const FLaunchMonitorClubData& ClubData)
{
    Recording->OnClubData(ClubData);
}

void AUOpenGolfGameMode::SetRoundGimmie(int32 Feet)
{
    // Only a course round plays its setup's Gimmie (StartSessionDefaults).
    if (!GetCourse())
        return;
    Round.SetGimmie(Feet);
    SessionGimmieFeet = Round.GetSetup().AppliedGimmieFeet();
    UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Round Gimmie: %d ft."), Round.GetSetup().AppliedGimmieFeet());
}

void AUOpenGolfGameMode::SetGreenGridShown(bool bShown)
{
    bShowGreenGrid = bShown;
    // At once, rather than at the next grid update.
    if (GreenGrid)
        GreenGrid->SetShown(bShown);
}

void AUOpenGolfGameMode::StartSessionDefaults()
{
    // A course round plays the conditions picked in its setup; Training plays the Game settings.
    const GolfSettings::FPreferences& Preferences = GolfSettings::Get();
    const UGolfCourseDefinition* Course = GetCourse();
    const OpenGolfPlay::FOpenGolfRoundSetup& RoundSetup = Round.GetSetup();
    SessionGimmieFeet = Course ? RoundSetup.AppliedGimmieFeet() : Preferences.GimmieFeet;
    if (Ball)
    {
        Ball->GreenStimpFeet = Course ? RoundSetup.GreenStimpFeet : Preferences.Stimp;
        Ball->FairwayStimpFeet = Course ? RoundSetup.FairwayStimpTenths / 10.0f : GolfSettings::FairwayStimpFeet(Preferences);
    }
    // A course round's wind is fixed (the range holds it there); Training starts from the preference.
    if (Range && Course) Range->SetWind(RoundSetup.WindMph(), RoundSetup.WindFromDeg);
    else if (Range) Range->SetWind(Preferences.WindMph >= 0 ? Preferences.WindMph : MapWindMph, MapWindFromDeg);
    if (!GimmieIndicator)
    {
        // The game mode is an AInfo, hidden in game, so its own components never render; the ring gets a visible host.
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        AActor* Host = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
        GimmieIndicator = NewObject<UGolfGimmieIndicator>(Host, TEXT("GimmieRing"));
        Host->SetRootComponent(GimmieIndicator);
        GimmieIndicator->RegisterComponent();
    }
    if (!GreenGrid)
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        GreenGrid = GetWorld()->SpawnActor<AGreenGrid>(AGreenGrid::StaticClass(), FTransform::Identity, Params);
        if (GreenGrid)
            GreenGrid->SetShown(bShowGreenGrid);
    }
}
