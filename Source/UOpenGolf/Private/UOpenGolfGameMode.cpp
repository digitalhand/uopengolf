// SPDX-License-Identifier: MIT
#include "UOpenGolfGameMode.h"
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
#include "Training/TrainingSession.h"
#include "Online/CloudShotRecorder.h"
#include "OpenGolfOnlineSubsystem.h"
#include "TimerManager.h"
#include "UOpenGolfHUD.h"
#include "UOpenGolfPlayerController.h"
#include "OpenGolfFlagstickComponent.h"
#include "UOpenGolfRange.h"
#include "OpenGolfTurfStreamer.h"

DEFINE_LOG_CATEGORY_STATIC(LogUOpenGolfGameMode, Log, All);

AUOpenGolfGameMode::AUOpenGolfGameMode()
{
    HUDClass = AUOpenGolfHUD::StaticClass();
    PlayerControllerClass = AUOpenGolfPlayerController::StaticClass();
    DefaultPawnClass = nullptr;
    RangeClass = AUOpenGolfRange::StaticClass();
    Recorder = MakeShared<ShotRecording::FShotRecorder>();
}

void AUOpenGolfGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    if (auto* Settings = GEngine ? Cast<UOpenGolfGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr)
        Settings->ApplyUpscaling();
    Course = UGolfCourseSubsystem::FindCourse(Options);
    // The round's setup is read in StartPlay, once the player's preferences (its defaults) are loaded.
    RoundOptions = Options;
    PlayMode = Course ? EOpenGolfPlayMode::Hole : EOpenGolfPlayMode::Range;
    if (Course)
        UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Course round: %s."), *Course->DisplayName.ToString());
}

int32 AUOpenGolfGameMode::GetHoleNumber() const
{
    return Course ? Course->ScorecardNumber(HoleIndex) : HoleIndex + 1;
}

int32 AUOpenGolfGameMode::GetFirstHoleNumber() const
{
    const int32 First = HoleOrder.IsEmpty() ? 0 : HoleOrder[0];
    return Course ? Course->ScorecardNumber(First) : First + 1;
}

int32 AUOpenGolfGameMode::GetPar() const
{
    if (Course && Course->Layout.IsValidIndex(HoleIndex))
        return Course->Layout[HoleIndex].Par;
    return Course ? Course->Par : AUOpenGolfRange::Par;
}

bool AUOpenGolfGameMode::IsRoundComplete() const
{
    // A course without a layout, or Hole mode without a course, is a single hole.
    return IsCourseRound() && ActiveHole().bHoled && CompletedHoles.Num() == FMath::Max(HoleOrder.Num(), 1);
}

bool AUOpenGolfGameMode::GetRoundWind(float& OutMph, float& OutWorldFromDeg) const
{
    if (!Course)
        return false;
    OutMph = RoundSetup.WindMph();
    OutWorldFromDeg = RoundSetup.WindFromDeg;
    return true;
}

void AUOpenGolfGameMode::ReadRoundSetup(const OpenGolfPlay::FOpenGolfRoundSetup* Setup)
{
    HoleOrder.Reset();
    OrderPosition = 0;
    HoleIndex = 0;
    TeeIndex = 0;
    TeeSet = NAME_None;
    RoundSetup = {};
    Card = {};
    if (!Course)
        return;
    const int32 HoleCount = RoundConditions::HoleCount(*Course);
    const int32 TeeCount = RoundConditions::TeeCount(*Course);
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
    }
    // The group travels beside the URL options (UGolfCourseSubsystem::TravelRoster).
    if (!Setup)
        RoundSetup.Players = MoveTemp(GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>()->TravelRoster);
    StartGroup();
    TeeIndex = RoundSetup.TeeIndex;
    TeeSet = RoundConditions::TeeSetName(*Course, TeeIndex);
    HoleOrder = RoundConditions::HoleOrder(RoundSetup, *Course);
#if WITH_EDITOR
    // The Course Designer's preview plays from its hole to the last.
    if (!Setup && HoleCount > 0 && GetWorld()->WorldType == EWorldType::PIE && UGameplayStatics::HasOption(RoundOptions, TEXT("PreviewHole")))
    {
        HoleOrder.Reset();
        for (int32 Index = FMath::Clamp(UGameplayStatics::GetIntOption(RoundOptions, TEXT("PreviewHole"), 1) - 1, 0, HoleCount - 1); Index < HoleCount; ++Index)
            HoleOrder.Add(Index);
    }
#endif
    HoleIndex = HoleOrder.IsEmpty() ? 0 : HoleOrder[0];
    Card.StartHole(GetHoleNumber(), GetPar(), FVector::ZeroVector);
    UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Round setup:%s."), *RoundSetup.ToOptions().Replace(TEXT("?"), TEXT(" ")));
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

float AUOpenGolfGameMode::GetHoleLengthM() const
{
    if (Course && Course->Layout.IsValidIndex(HoleIndex))
        if (const auto* Tee = Course->Layout[HoleIndex].FindTee(TeeSet))
            return Tee->PublishedYards * 0.9144f;
    return Course ? Course->LengthM : AUOpenGolfRange::HoleDistanceM;
}

void AUOpenGolfGameMode::PrepareNextHole()
{
    UOpenGolfTurfStreamerSubsystem* Turf = GetWorld() ? GetWorld()->GetSubsystem<UOpenGolfTurfStreamerSubsystem>() : nullptr;
    if (!Turf || !Course || !HoleOrder.IsValidIndex(OrderPosition + 1) || !Course->Layout.IsValidIndex(HoleOrder[OrderPosition + 1]))
        return;
    // Where ActivateCourseHole will put the ball: the round's tee, or the first aim point of a hole without one.
    const FGolfCourseHole& Next = Course->Layout[HoleOrder[OrderPosition + 1]];
    const FGolfCourseTee* Tee = Next.FindTee(TeeSet);
    Turf->SetNextTee(Tee ? Tee->PositionCm : Next.RoutingCm.IsEmpty() ? Next.CupCm : Next.RoutingCm[0]);
}

void AUOpenGolfGameMode::ActivateCourseHole()
{
    if (!Course || !Course->Layout.IsValidIndex(HoleIndex))
        return;
    // On the card before anything can stop it from being set up: everything that reads the score looks this hole up.
    Card.StartHole(GetHoleNumber(), GetPar(), FVector::ZeroVector);
    ++CardRevision;
    if (!Range || !Ball)
        return;
    const auto& Hole = Course->Layout[HoleIndex];
    const auto* Tee = Hole.FindTee(TeeSet);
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
    Card.StartHole(GetHoleNumber(), GetPar(), Range->GetTeeLocation());
    ResetToTeeForPlay();
}

void AUOpenGolfGameMode::StartPlay()
{
    GolfSettings::Load();
    ReadRoundSetup(nullptr);
    if (auto* Online = GetGameInstance()->GetSubsystem<UOpenGolfOnlineSubsystem>())
    {
        TWeakObjectPtr<UOpenGolfOnlineSubsystem> WeakOnline(Online);
        CloudRecorder = MakeShared<OpenGolfOnline::FCloudShotRecorder>([WeakOnline](const auto& Shot, const FString& Owner)
        { return WeakOnline.IsValid() && WeakOnline->QueueShot(Shot,Owner); });
        CloudReadHandle = Online->OnBeforeReadProfile.AddWeakLambda(this,[this]{if(CloudRecorder)CloudRecorder->Release();});
        CloudAccountHandle = Online->OnAccountChanged.AddWeakLambda(this,[this]{if(CloudRecorder)CloudRecorder->Clear();});
    }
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
            PresentedBall->SetKeepsShotHistory(!IsCourseRound());
    }
    if (!IsCourseRound()) CreateTrainingSession();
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
        if (Recorder) Recorder->Tick();
        if (CloudRecorder) CloudRecorder->Retry();
        if (GimmieIndicator && Range)
            GimmieIndicator->UpdateIndicator(Range->Terrain, GetCupLocation(), SessionGimmieFeet,
                PlayMode == EOpenGolfPlayMode::Hole && !ActiveHole().bPractice && !ActiveHole().bHoled);
        // The hole's own cup, not a drill's moved one: the grid stays on the green while a target sits out on the range.
        if (GreenGrid && Range && Range->HasActorBegunPlay())
            GreenGrid->Update(Range->Terrain, Range->GetOriginalCup().Position, Range->GetTeeLocation(),
                IsBallAtAddress() ? TOptional<FVector>(Ball->GetActorLocation()) : TOptional<FVector>(), bShowGreenGrid); }),
        0.1f, true);

    // Spawn the range before players start so the controller can find the ball.
    GolfSettings::ApplyRuntime(World);
    Super::StartPlay();
    // Every actor's BeginPlay has run, so the sky's own reset to its defaults is behind us. Rounds are played in daylight.
    if (Course)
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
    if (Recorder)
    {
        Recorder->Shutdown();
    }
    if (auto* Online = GetGameInstance()->GetSubsystem<UOpenGolfOnlineSubsystem>())
    {
        if (CloudRecorder) CloudRecorder->Release();
        Online->OnBeforeReadProfile.Remove(CloudReadHandle);
        Online->OnAccountChanged.Remove(CloudAccountHandle);
        Online->Flush();
    }
    CloudRecorder.Reset();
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
    return !IsCourseRound() && (!IsDrillActive() || Training->Active()->AllowsPlacement());
}

void AUOpenGolfGameMode::ResetBallToTee()
{
    if (!IsDrillActive()) ResetToTeeForPlay();
}

void AUOpenGolfGameMode::ResetToTeeForPlay()
{
    ActiveHole().Start(GetPar());
    LastScoredShot = INDEX_NONE;
    if (PlayMode == EOpenGolfPlayMode::Hole) StartSessionDefaults();
    if (CloudRecorder) CloudRecorder->Cancel();
    if (Recorder)
        Recorder->CancelSimulation();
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
    if (CloudRecorder) CloudRecorder->Cancel();
    if (Recorder) Recorder->CancelSimulation();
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
        // A hole starts down the target line; on the range the aim stays set across shots.
        if (PlayMode == EOpenGolfPlayMode::Hole)
            Ball->AimYawDeg = OpeningAimDeg;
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
    if (!IsCourseRound()) CreateTrainingSession();
    if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
        PresentedBall->SetKeepsShotHistory(!IsCourseRound());
    Course = Mode == EOpenGolfPlayMode::Hole ? InCourse : nullptr;
    OpenGolfPlay::FOpenGolfRoundSetup Defaults = Course ? RoundConditions::Defaults(*Course, GolfSettings::Get()) : OpenGolfPlay::FOpenGolfRoundSetup();
    if (Course && !Setup)
        RoundConditions::RollWind(Defaults);
    ReadRoundSetup(Setup ? Setup : &Defaults);
    CompletedHoles.Reset();
    CompletedHoleNumbers.Reset();
    if (Course) RoundConditions::ApplyDaylight(GetWorld());
    if (Course && !Course->Layout.IsEmpty()) ActivateCourseHole();
    UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Play mode: %s."), Mode == EOpenGolfPlayMode::Hole ? TEXT("hole") : TEXT("range"));
    if (Mode != EOpenGolfPlayMode::Hole) StartSessionDefaults();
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
    if (CloudRecorder) CloudRecorder->Cancel();
    if (Recorder)
        Recorder->CancelSimulation();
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
    if (!Ball || Ball->IsMoving())
        return false;
    if (PlayMode == EOpenGolfPlayMode::Hole)
        return bAddressReady && !Ball->IsHoled() && !ActiveHole().bHoled;
    if (ActiveHole().bPractice)
        return bAddressReady && !Ball->IsHoled() && FVector::Dist2D(Ball->GetActorLocation(), PracticeOrigin) <= PracticeAddressToleranceCm;
    return !Range || FVector::Dist2D(Ball->GetActorLocation(), Range->GetTeeLocation()) <= TeeAddressToleranceCm;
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
    if (!Ball || Ball->IsMoving() || PlayMode != EOpenGolfPlayMode::Hole)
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
    return Course ? Course->GetLieRules() : *GetDefault<UOpenGolfLieRules>();
}

FOpenGolfLieCut AUOpenGolfGameMode::GetLieCut() const
{
    const UGameInstance* GameInstance = GetGameInstance();
    const auto* LaunchMonitor = GameInstance ? GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
    // Training penalises a lie too, by the standard rules (GetLieRules without a course), but only the lie the next shot
    // is hit from: a ball placed for practice, waiting at its spot. Any other Training shot is hit from the tee, and a
    // practice shot from where it was placed. A ball in the water is played again from its last lie.
    const bool bTrainingLie = PlayMode != EOpenGolfPlayMode::Range || (ActiveHole().bPractice && bAddressReady);
    if (!Ball || !LaunchMonitor || Ball->IsHoled() || Ball->IsInWater() || !bTrainingLie || IsBallOnTee())
        return FOpenGolfLieCut();
    // Sand out on the open range is never greenside, however near the end of the target line it lies.
    const float ToCupM = HasCupInPlay() ? GetDistanceToCupM() : TNumericLimits<float>::Max();
    return GetLieRules().CutFor(Ball->GetResult().Surface, ToCupM, CourseClubs::Group(LaunchMonitor->GetClub()));
}

void AUOpenGolfGameMode::SelectClubForLie()
{
    UGameInstance* GameInstance = GetGameInstance();
    auto* LaunchMonitor = GameInstance ? GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
    if (!IsCourseRound() || GolfSettings::Get().AutoClub == 0 || !Ball || !LaunchMonitor || Ball->IsMoving() || Ball->IsHoled())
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
    if (Recorder)
    {
        Recorder->SetEnabled(bRecord);
    }
}

bool AUOpenGolfGameMode::IsRecordingShots() const
{
    return Recorder && Recorder->IsEnabled();
}

int32 AUOpenGolfGameMode::GetRecordedShotCount() const
{
    return Recorder ? Recorder->GetShotCount() : 0;
}

int32 AUOpenGolfGameMode::GetFailedRecordingCount() const
{
    return Recorder ? Recorder->GetFailedSaveCount() : 0;
}

FString AUOpenGolfGameMode::GetRecordingError() const
{
    return Recorder ? Recorder->GetLastError() : FString();
}

FString AUOpenGolfGameMode::GetRecordingFolder() const
{
    return Recorder ? Recorder->GetSessionDir() : FString();
}

void AUOpenGolfGameMode::HandleBallAtRest(const FOpenFairwayShotResult& Result)
{
    if (Training) Training->RememberRest(Result);
    if (CloudRecorder) CloudRecorder->OnRest(Result);
    if (Recorder)
    {
        Recorder->OnBallAtRest(Result);
    }
    // Training has no penalties: a ball in the water is only named, and tees up as usual.
    if (ActiveHole().bPractice)
    {
        NoteHazard(Result);
        if (Result.bHoled) HoledTime = GetWorld()->GetTimeSeconds();
        if (GolfSettings::Get().AutoTee > 0)
            GetWorldTimerManager().SetTimer(ResetTimer, this, &ThisClass::ResetAfterShot, float(GolfSettings::Get().AutoTee), false);
        return;
    }
    if (PlayMode == EOpenGolfPlayMode::Hole)
    {
        if (ActiveHole().bHoled || LastScoredShot == Result.ShotNumber) return;
        LastScoredShot = Result.ShotNumber;
        ++CardRevision;
        ActiveHole().RecordStroke(bShotFromGreen, Result.bHoled);
        const EGolfPenalty Penalty = NoteHazard(Result);
        if (!Card.Players.IsEmpty() && Ball)
        {
            Card.RecordLie(GetHoleNumber(), PreviousLie, Ball->GetActorLocation(), GetCupLocation(),
                Result.Surface, bShotFromGreen, Result.bHoled, Penalty != EGolfPenalty::None,
                Result.TerminationReason != EOpenFairwayShotTermination::SafetyStop);
        }
        if (Penalty != EGolfPenalty::None)
        {
            // Stroke and distance: one penalty stroke, then play again from where the last shot was hit.
            ActiveHole().RecordStroke(false, false);
            Ball->PlaceAt(PreviousLie);
            SelectClubForLie();
            bAddressReady = true;
            // A group sees the penalty and the replay spot before the turn passes.
            if (IsGroupRound())
                GetWorldTimerManager().SetTimer(AddressTimer, this, &ThisClass::AddressNextShot, AddressDelayS, false);
            return;
        }
        ActiveHole().TryConcede(GetDistanceToCupM(), SessionGimmieFeet, Result.Surface == EOpenFairwaySurface::Green);
        if (ActiveHole().bHoled)
        {
            HoledTime = GetWorld()->GetTimeSeconds();
            UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Holed in %d (%d putts): %s."), ActiveHole().Strokes, ActiveHole().Putts, *ActiveHole().ResultName());
            GetWorldTimerManager().SetTimer(ResetTimer, this, &ThisClass::FinishRound, HoleOutDelayS, false);
            PrepareNextHole();
        }
        else
        {
            // Let the shot be seen where it stopped, then turn to the cup for the next one (in a group, the next golfer's).
            if (const auto* LaunchMonitor = GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>())
                ClubAtRest = LaunchMonitor->GetClub();
            GetWorldTimerManager().SetTimer(AddressTimer, this, &ThisClass::AddressNextShot, AddressDelayS, false);
        }
        return;
    }
    // Leave the ball where it stopped so the shot can be seen, then tee up for the next one.
    NoteHazard(Result);
    if (GolfSettings::Get().AutoTee > 0)
        GetWorldTimerManager().SetTimer(ResetTimer, this, &ThisClass::ResetAfterShot, float(GolfSettings::Get().AutoTee), false);
}

EGolfPenalty AUOpenGolfGameMode::NoteHazard(const FOpenFairwayShotResult& Result)
{
    const EGolfPenalty Hazard = Ball ? OpenGolfPlay::PenaltyAt(GetWorld(), Course, GetHoleNumber(), Result, Ball->GetActorLocation()) : EGolfPenalty::None;
    if (Hazard != EGolfPenalty::None)
    {
        LastPenalty = Hazard;
        LastPenaltyTime = GetWorld()->GetTimeSeconds();
    }
    return Hazard;
}

void AUOpenGolfGameMode::FinishRound()
{
    if (!IsCourseRound() || !ActiveHole().bHoled || CompletedHoles.Num() != OrderPosition)
        return;
    if (HandOff()) return;
    const OpenGolfPlay::FScoredHole* FirstGolfer = Card.Players.IsEmpty() ? nullptr : Card.Players[0].Holes.Find(GetHoleNumber());
    CompletedHoles.Add(FirstGolfer ? FirstGolfer->Score : ActiveHole());
    CompletedHoleNumbers.Add(GetHoleNumber());
    if (IsRoundComplete())
        OnRoundComplete.Broadcast();
    else if (HoleOrder.IsValidIndex(OrderPosition + 1))
    {
        HoleIndex = HoleOrder[++OrderPosition];
        ActivateCourseHole();
    }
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
    if (IsCourseRound() && ActiveHole().bHoled)
    {
        Reject(TEXT("The hole is complete"));
        return;
    }
    // A group's moving shot belongs to the golfer who hit it, and the turn passes only once it stops. A swing now would
    // count as that golfer's stroke and be played from their ball.
    if (IsGroupRound() && Ball->IsMoving())
    {
        Reject(TEXT("Wait for the ball to stop"));
        return;
    }
    // A ball sinking in the water is in the hazard: hit now, it would be played off the lake bed and skip the penalty.
    // Once it settles, stroke and distance puts it back at its last lie.
    if (PlayMode != EOpenGolfPlayMode::Range && Ball->IsMoving() && Ball->IsInWater())
    {
        Reject(TEXT("Wait for the ball to settle in the water"));
        return;
    }
    if (PlayMode == EOpenGolfPlayMode::Range && Training)
    {
        const FString DrillReason = Training->RejectReason();
        if (!DrillReason.IsEmpty())
        {
            Reject(*DrillReason);
            return;
        }
        Training->BeforeShot();
    }
    if (PlayMode == EOpenGolfPlayMode::Range)
        ResetForPlay();
    else if (Ball && Ball->IsMoving())
    {
        // A golfer playing alone may swing mid-roll: the shot is hit from where the ball is now, and the interrupted
        // shot still counts. A group's swing is refused above.
        if (OpenGolfPlay::FScoredHole* Hole = Card.FindActiveHole(GetHoleNumber()); Hole && Hole->Score.Strokes == 0)
            Hole->bDriveAttempt = GetPar() == 4 || GetPar() == 5;
        ActiveHole().RecordStroke(bShotFromGreen, false);
        Ball->PlaceAt(Ball->GetActorLocation());
    }
    else if (IsHandOffPending())
    {
        // A swing while a group's stopped shot shows is the next golfer's: the turn passes now, with the club in hand.
        if (!HandOff(false) && !bAddressReady)
            ReadyForNextShot();
    }
    else if (!bAddressReady)
        ReadyForNextShot();
    GetWorldTimerManager().ClearTimer(AddressTimer);
    // A course lie takes its penalty off the measured launch (Docs/Architecture.md); the recorders keep the shot as measured.
    const FOpenGolfLieCut LieCut = GetLieCut();
    const FOpenFairwayLaunch PlayedLaunch = OpenGolfPlay::ApplyLieCut(CheckedLaunch, LieCut);
    if (!LieCut.IsNone() && LaunchMonitor)
        UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Lie %s, %s: ball speed -%.0f%%, spin -%.0f%%."), *UEnum::GetValueAsString(Ball->GetResult().Surface),
            *UOpenLaunchMonitorSubsystem::GetClubDisplayName(LaunchMonitor->GetClub()).ToString(), LieCut.BallSpeedPct, LieCut.SpinPct);
    // Only Training shots are recorded; a course round never records.
    if (Recorder && LaunchMonitor && PlayMode == EOpenGolfPlayMode::Range)
    {
        // The club selected now is the club this shot was hit with.
        Recorder->Configure(GolfSettings::RecordingPath(GolfSettings::Get()), GolfSettings::Get().RecordingDetail != 0);
        Recorder->OnShot(Shot, LaunchMonitor->GetConnectionState(), LaunchMonitor->GetClub(), LaunchMonitor->IsLeftHanded(), LaunchMonitor->GetFirmware());
    }

    if (CloudRecorder && LaunchMonitor)
    {
        auto* Online = GetGameInstance()->GetSubsystem<UOpenGolfOnlineSubsystem>();
        OpenGolfOnline::FShotOwner ShotOwner;
        // Recording (F9) saves shots; while signed in they go to the online profile as well as to local files.
        if (Online) { ShotOwner.Key=Online->GetAccountKey(); ShotOwner.bSave=Online->HasSession() && IsRecordingShots(); }
        CloudRecorder->Begin(Shot,LaunchMonitor->GetClub(),ShotOwner,PlayMode==EOpenGolfPlayMode::Range && !ActiveHole().bPractice,
            ShotRecording::IsRecordable(Shot,LaunchMonitor->GetConnectionState()));
    }
    // Range mode hits from the tee; Hole mode from wherever the ball lies.
    PreviousLie = Ball->GetActorLocation();
    if (Ball->Launch(PlayedLaunch))
    {
        bAddressReady = false;
        FOpenFairwayShotResult Launched;
        bShotFromGreen = Ball->GetShotResult(Launched) && Launched.Surface == EOpenFairwaySurface::Green;
        FOpenFairwayShotResult Result;
        if (CloudRecorder && Ball->GetShotResult(Result))
            CloudRecorder->BindSimulation(Shot.ShotNumber,Result.ShotNumber);
        if (Recorder && Ball->GetShotResult(Result))
            Recorder->BindSimulation(Shot.ShotNumber, Result.ShotNumber);
        if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
            PresentedBall->StartShotTrail();
    }
    else
    {
        Reject(TEXT("The ball could not be launched"));
        if (CloudRecorder) CloudRecorder->Cancel();
        if (Recorder)
            Recorder->CancelSimulation();
    }
}

void AUOpenGolfGameMode::HandleClubData(const FLaunchMonitorClubData& ClubData)
{
    if (CloudRecorder) CloudRecorder->OnClubData(ClubData);
    if (Recorder)
    {
        Recorder->OnClubData(ClubData);
    }
}

void AUOpenGolfGameMode::SetRoundGimmie(int32 Feet)
{
    // Only a course round plays its setup's Gimmie (StartSessionDefaults).
    if (!Course)
        return;
    RoundSetup = RoundSetup.WithGimmie(Feet);
    SessionGimmieFeet = RoundSetup.AppliedGimmieFeet();
    UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Round Gimmie: %d ft."), RoundSetup.AppliedGimmieFeet());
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
