// SPDX-License-Identifier: MIT
#include "PlayerAim.h"

#include "OpenFairwayBall.h"
#include "Play/OpenGolfPlayRules.h"
#include "UOpenGolfGameMode.h"

namespace PlayerAimDetail
{
    // Within a centimetre is the same lie: the re-tee puts the ball back exactly.
    constexpr double SameLieCm = 1.0;

    // The line the aim is read against: the range's target line, a course tee's opening aim, or the line to the cup.
    float AimCenterDeg(const AUOpenGolfGameMode& Mode)
    {
        if (Mode.IsCourseRound() && Mode.IsBallOnTee())
            return Mode.GetOpeningAimDeg();
        return (Mode.IsCourseRound() || Mode.IsPractice() || Mode.IsDrillActive()) ? Mode.GetLineDeg() : 0.0f;
    }
}

bool FPlayerAim::AimBall(const AUOpenGolfGameMode* Mode, float Degrees)
{
    AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    // Turning mid-shot or under a stopped ball's result would change how its offline is measured.
    if (!Ball || !Mode->IsBallAtAddress())
        return false;
    // Any direction: round a dogleg, out of trees, or back past the ball.
    Ball->AimYawDeg = FRotator::NormalizeAxis(Degrees);
    // Face the teed ball along the new line, as a re-tee does.
    Ball->SetActorRotation(FRotator(0.0f, Ball->AimYawDeg, 0.0f));
    return true;
}

float FPlayerAim::GetYaw(const AUOpenGolfGameMode* Mode)
{
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    return Ball ? Ball->AimYawDeg : 0.0f;
}

float FPlayerAim::GetOffsetDeg(const AUOpenGolfGameMode* Mode)
{
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    return Ball ? FRotator::NormalizeAxis(Ball->AimYawDeg - PlayerAimDetail::AimCenterDeg(*Mode)) : 0.0f;
}

float FPlayerAim::TapStepDeg(int32 Direction) const
{
    return FMath::Sign(Direction) * (bFine ? OpenGolfPlay::FineAimTapStepDeg : OpenGolfPlay::AimTapStepDeg);
}

float FPlayerAim::Turn(float DeltaTime)
{
    HeldSeconds = TurnInput != 0.0f ? HeldSeconds + DeltaTime : 0.0f;
    return TurnInput != 0.0f ? TurnInput * OpenGolfPlay::AimTurnDegPerSecond(HeldSeconds, bFine) * DeltaTime : 0.0f;
}

void FPlayerAim::Stop()
{
    TurnInput = 0.0f;
    HeldSeconds = 0.0f;
    bFine = false;
}

bool FPlayerAim::AimToward(const AUOpenGolfGameMode* Mode, const FVector2D& WorldPoint, double MinDistanceCm)
{
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Ball)
        return false;
    const FVector2D Lie(Ball->GetActorLocation());
    const FVector2D Delta = WorldPoint - Lie;
    if (Delta.Size() <= MinDistanceCm || !AimBall(Mode, FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X))))
        return false;
    SetMapTarget(Lie, Delta.Size());
    return true;
}

void FPlayerAim::SetMapTarget(const FVector2D& Lie, double DistanceCm)
{
    TargetLie = Lie;
    TargetDistanceCm = DistanceCm;
}

double FPlayerAim::GetTargetDistanceCm(const FVector2D& BallLie, double CupDistanceCm) const
{
    return TargetLie && TargetLie->Equals(BallLie, PlayerAimDetail::SameLieCm) ? TargetDistanceCm : CupDistanceCm;
}

double FPlayerAim::GetTargetDistanceCm(const AUOpenGolfGameMode* Mode) const
{
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    return Ball ? GetTargetDistanceCm(FVector2D(Ball->GetActorLocation()), Mode->GetDistanceToCupM() * 100.0) : 0.0;
}
