// SPDX-License-Identifier: MIT
#include "Play/PlayRules.h"

#include "Engine/World.h"
#include "GameModeLog.h"
#include "GolfCourseDefinition.h"
#include "OpenFairwayBall.h"
#include "OpenGolfSettings.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Play/OpenGolfScorecard.h"
#include "Training/TrainingSession.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"

/** Training on the range: nothing is scored, and the ball tees up again after each shot. */
class FRangeRules final : public IOpenGolfPlayRules
{
public:
    virtual EOpenGolfPlayMode GetPlayMode() const override { return EOpenGolfPlayMode::Range; }
    virtual bool IsTraining() const override { return true; }

    virtual bool IsBallAtAddress(const AUOpenGolfGameMode& Mode) const override
    {
        const AOpenFairwayBall* Ball = Mode.Ball;
        if (!Ball || Ball->IsMoving())
            return false;
        if (Mode.ActiveHole().bPractice)
            return Mode.bAddressReady && !Ball->IsHoled() &&
                FVector::Dist2D(Ball->GetActorLocation(), Mode.PracticeOrigin) <= AUOpenGolfGameMode::PracticeAddressToleranceCm;
        return !Mode.Range || FVector::Dist2D(Ball->GetActorLocation(), Mode.Range->GetTeeLocation()) <= AUOpenGolfGameMode::TeeAddressToleranceCm;
    }

    // Any other Training shot is hit from the tee, and a practice shot from where it was placed.
    virtual bool PenalisesLie(const AUOpenGolfGameMode& Mode) const override { return Mode.ActiveHole().bPractice && Mode.bAddressReady; }
    virtual bool ShowsGimmieRing(const AUOpenGolfGameMode&) const override { return false; }
    virtual void OnRestart(AUOpenGolfGameMode&) const override {}
    // The aim stays set across shots.
    virtual void OnTeedUp(AUOpenGolfGameMode&) const override {}

    virtual void OnBallAtRest(AUOpenGolfGameMode& Mode, const FOpenFairwayShotResult& Result) const override
    {
        // Leave the ball where it stopped so the shot can be seen, then tee up for the next one.
        Mode.NoteHazard(Result);
        if (GolfSettings::Get().AutoTee > 0)
            Mode.GetWorldTimerManager().SetTimer(Mode.ResetTimer, &Mode, &AUOpenGolfGameMode::ResetAfterShot, float(GolfSettings::Get().AutoTee), false);
    }

    virtual FString RejectShot(const AUOpenGolfGameMode& Mode) const override
    {
        return Mode.Training ? Mode.Training->RejectReason() : FString();
    }

    virtual void BeforeShot(AUOpenGolfGameMode& Mode) const override
    {
        if (Mode.Training)
            Mode.Training->BeforeShot();
        Mode.ResetForPlay();
    }
};

/** A hole of a course round: every stroke and penalty is scored, and the ball is played where it lies. */
class FHoleRules final : public IOpenGolfPlayRules
{
public:
    virtual EOpenGolfPlayMode GetPlayMode() const override { return EOpenGolfPlayMode::Hole; }
    virtual bool IsTraining() const override { return false; }

    virtual bool IsBallAtAddress(const AUOpenGolfGameMode& Mode) const override
    {
        const AOpenFairwayBall* Ball = Mode.Ball;
        return Ball && !Ball->IsMoving() && Mode.bAddressReady && !Ball->IsHoled() && !Mode.ActiveHole().bHoled;
    }

    virtual bool PenalisesLie(const AUOpenGolfGameMode&) const override { return true; }
    virtual bool ShowsGimmieRing(const AUOpenGolfGameMode& Mode) const override { return !Mode.ActiveHole().bPractice && !Mode.ActiveHole().bHoled; }
    virtual void OnRestart(AUOpenGolfGameMode& Mode) const override { Mode.StartSessionDefaults(); }
    virtual void OnTeedUp(AUOpenGolfGameMode& Mode) const override
    {
        if (Mode.Ball)
            Mode.Ball->AimYawDeg = Mode.OpeningAimDeg;
    }

    virtual void OnBallAtRest(AUOpenGolfGameMode& Mode, const FOpenFairwayShotResult& Result) const override
    {
        FOpenGolfHoleRound& Hole = Mode.ActiveHole();
        if (Hole.bHoled || Mode.LastScoredShot == Result.ShotNumber)
            return;
        Mode.LastScoredShot = Result.ShotNumber;
        Mode.Round.MarkCardChanged();
        Hole.RecordStroke(Mode.bShotFromGreen, Result.bHoled);
        const EGolfPenalty Penalty = Mode.NoteHazard(Result);
        if (!Mode.Round.GetCard().Players.IsEmpty() && Mode.Ball)
        {
            Mode.Round.GetCard().RecordLie(Mode.GetHoleNumber(), Mode.PreviousLie, Mode.Ball->GetActorLocation(), Mode.GetCupLocation(),
                Result.Surface, Mode.bShotFromGreen, Result.bHoled, Penalty != EGolfPenalty::None,
                Result.TerminationReason != EOpenFairwayShotTermination::SafetyStop);
        }
        FTimerManager& Timers = Mode.GetWorldTimerManager();
        if (Penalty != EGolfPenalty::None)
        {
            // Stroke and distance: one penalty stroke, then play again from where the last shot was hit.
            Hole.RecordStroke(false, false);
            Mode.Ball->PlaceAt(Mode.PreviousLie);
            Mode.SelectClubForLie();
            Mode.bAddressReady = true;
            // A group sees the penalty and the replay spot before the turn passes.
            if (Mode.IsGroupRound())
                Timers.SetTimer(Mode.AddressTimer, &Mode, &AUOpenGolfGameMode::AddressNextShot, AUOpenGolfGameMode::AddressDelayS, false);
            return;
        }
        Hole.TryConcede(Mode.GetDistanceToCupM(), Mode.SessionGimmieFeet, Result.Surface == EOpenFairwaySurface::Green);
        if (Hole.bHoled)
        {
            Mode.HoledTime = Mode.GetWorld()->GetTimeSeconds();
            UE_LOG(LogUOpenGolfGameMode, Log, TEXT("Holed in %d (%d putts): %s."), Hole.Strokes, Hole.Putts, *Hole.ResultName());
            Timers.SetTimer(Mode.ResetTimer, &Mode, &AUOpenGolfGameMode::FinishRound, AUOpenGolfGameMode::HoleOutDelayS, false);
            Mode.PrepareNextHole();
        }
        else
        {
            // Let the shot be seen where it stopped, then turn to the cup for the next one (in a group, the next golfer's).
            if (const auto* LaunchMonitor = Mode.GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>())
                Mode.ClubAtRest = LaunchMonitor->GetClub();
            Timers.SetTimer(Mode.AddressTimer, &Mode, &AUOpenGolfGameMode::AddressNextShot, AUOpenGolfGameMode::AddressDelayS, false);
        }
    }

    virtual FString RejectShot(const AUOpenGolfGameMode& Mode) const override
    {
        if (Mode.ActiveHole().bHoled)
            return TEXT("The hole is complete");
        // A group's moving shot belongs to the golfer who hit it, and the turn passes only once it stops. A swing now would
        // count as that golfer's stroke and be played from their ball.
        if (Mode.IsGroupRound() && Mode.Ball->IsMoving())
            return TEXT("Wait for the ball to stop");
        // A ball sinking in the water is in the hazard: hit now, it would be played off the lake bed and skip the penalty.
        // Once it settles, stroke and distance puts it back at its last lie.
        if (Mode.Ball->IsMoving() && Mode.Ball->IsInWater())
            return TEXT("Wait for the ball to settle in the water");
        return FString();
    }

    virtual void BeforeShot(AUOpenGolfGameMode& Mode) const override
    {
        if (Mode.Ball->IsMoving())
        {
            // A golfer playing alone may swing mid-roll: the shot is hit from where the ball is now, and the interrupted
            // shot still counts. A group's swing is refused (RejectShot).
            if (OpenGolfPlay::FScoredHole* Hole = Mode.Round.GetCard().FindActiveHole(Mode.GetHoleNumber()); Hole && Hole->Score.Strokes == 0)
                Hole->bDriveAttempt = OpenGolfPlay::IsDrivingHole(Mode.GetPar());
            Mode.ActiveHole().RecordStroke(Mode.bShotFromGreen, false);
            Mode.Ball->PlaceAt(Mode.Ball->GetActorLocation());
        }
        else if (Mode.IsHandOffPending())
        {
            // A swing while a group's stopped shot shows is the next golfer's: the turn passes now, with the club in hand.
            if (!Mode.HandOff(false) && !Mode.bAddressReady)
                Mode.ReadyForNextShot();
        }
        else if (!Mode.bAddressReady)
            Mode.ReadyForNextShot();
    }
};

const IOpenGolfPlayRules& OpenGolfPlayRules::For(EOpenGolfPlayMode Mode)
{
    static const FRangeRules RangeRules;
    static const FHoleRules HoleRules;
    return Mode == EOpenGolfPlayMode::Hole ? static_cast<const IOpenGolfPlayRules&>(HoleRules) : RangeRules;
}
