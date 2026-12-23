// SPDX-License-Identifier: MIT
#pragma once

#include "Components/ActorComponent.h"
#include "ShotCameraComponent.generated.h"

class ACameraActor;
class AOpenFairwayBall;
class AUOpenGolfGameMode;

/**
 * The player's shot camera. It waits behind the ball along the aim line, holds that view for half a second after the
 * hit, then follows low behind the ball in flight and at rest, and glides back to the address view when the ball is ready
 * for the next shot. On or near the green the address view is lower and closer, looking along the putt. Within 8 ft of the
 * cup the follow view slowly closes in on the ball and backs out as it rolls away, by 8 ft past or once it stops; a holed
 * ball keeps the close view until it is teed up again. In every view, and on the way between them, the camera stays above
 * the terrain, and above the water while it watches a ball that went in.
 */
UCLASS(ClassGroup = UOpenGolf)
class UOPENGOLF_API UShotCameraComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UShotCameraComponent();

    /** Spawns the camera at the address view and makes it the owning player's view target. */
    void Start();
    /** Moves the camera for this frame, after the ball has moved; bSnap puts it straight where it belongs. */
    void Update(float DeltaTime, bool bSnap);

    /** Lower, closer address view along the putt, for a short-game shot (OpenGolfPlay::IsShortGame) in a round or on a practice lie. */
    bool IsShortGameView() const;
    /** How far the follow view has closed in on a ball near the cup: 0 at the normal distance, 1 fully in. */
    float GetCupZoom() const { return CupZoom; }
    ACameraActor* GetCamera() const { return Camera; }

private:
    const AUOpenGolfGameMode* GetMode() const;
    void UpdateCupZoom(const AOpenFairwayBall& Ball, float DeltaTime, bool bSnap);

    UPROPERTY(Transient)
    TObjectPtr<ACameraActor> Camera;
    // The glide back to the address view after the ball is teed up again.
    FVector ReturnStartLocation = FVector::ZeroVector;
    FQuat ReturnStartRotation = FQuat::Identity;
    float ReturnElapsed = 0.0f;
    bool bReturningToTee = false;
    bool bCameraAtTee = true;
    // Time since the ball left the tee, for the delay before the camera follows it.
    float FollowDelayElapsed = 0.0f;
    // Near the cup: how far the follow view has closed in.
    float CupZoom = 0.0f;
};
