// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

class AUOpenGolfGameMode;

/**
 * The player's aim. A tap of A or D turns the exact step (OpenGolfPlay::AimTapStepDeg); held, they turn faster the longer
 * they are held (OpenGolfPlay::AimTurnDegPerSecond); Shift makes both fine. A click on the hole map aims at the point and
 * keeps its distance as the map's target until the ball has a new lie. Only a ball waiting at address turns.
 */
class UOPENGOLF_API FPlayerAim
{
public:
    /**
     * Turns the ball's aim to Degrees clockwise (seen from above) from world +X, in any direction, and faces the ball
     * along it. Only while the ball waits at address; false otherwise.
     */
    static bool AimBall(const AUOpenGolfGameMode* Mode, float Degrees);
    /** The ball's aim in degrees; 0 without a ball. */
    static float GetYaw(const AUOpenGolfGameMode* Mode);
    /** The aim off the target line in degrees, positive to the right: the range's line, a tee's opening aim, or the line to the cup. */
    static float GetOffsetDeg(const AUOpenGolfGameMode* Mode);

    /** One tap toward Direction's sign: the exact step, or the fine step with Shift. */
    float TapStepDeg(int32 Direction) const;
    /** A or D held: -1 left, +1 right. */
    void Hold(float Direction) { TurnInput = FMath::Sign(Direction); }
    void Release() { TurnInput = 0.0f; }
    void SetFine(bool bInFine) { bFine = bInFine; }
    bool IsFine() const { return bFine; }
    /** This frame's turn in degrees while A or D is held, ramping with the time held; 0, and the ramp reset, when neither is. */
    float Turn(float DeltaTime);
    /** Lets go of A, D and Shift, as when a menu, dialog or the scorecard takes the keys. */
    void Stop();

    /**
     * Aims from the ball toward a world XY point (AimBall) and keeps its distance as the hole map's target from this lie.
     * False when the ball cannot aim now, or the point is within MinDistanceCm of the ball (it has no direction).
     */
    bool AimToward(const AUOpenGolfGameMode* Mode, const FVector2D& WorldPoint, double MinDistanceCm);
    void SetMapTarget(const FVector2D& Lie, double DistanceCm);
    void ClearMapTarget() { TargetLie.Reset(); }
    /**
     * How far along the aim (cm) the hole map draws its target: the picked distance from the lie it was picked at (a
     * re-tee to the same spot keeps it), else the distance to the cup.
     */
    double GetTargetDistanceCm(const FVector2D& BallLie, double CupDistanceCm) const;
    /** The same for the game mode's ball; 0 without one. */
    double GetTargetDistanceCm(const AUOpenGolfGameMode* Mode) const;

private:
    double TargetDistanceCm = 0.0;
    TOptional<FVector2D> TargetLie;
    // How long A or D has been held, for the turn-rate ramp.
    float HeldSeconds = 0.0f;
    // -1 while A is held, +1 while D is held, 0 otherwise.
    float TurnInput = 0.0f;
    bool bFine = false;
};
