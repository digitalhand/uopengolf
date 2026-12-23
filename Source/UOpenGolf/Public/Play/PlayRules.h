// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Play/OpenGolfPlayRules.h"

class AUOpenGolfGameMode;
struct FOpenFairwayShotResult;

/**
 * What differs between Training (the range) and a hole of a course round. The game mode plays by the rules of its play
 * mode (OpenGolfPlayRules::For). Rules keep no state of their own: changing the play mode changes the rules.
 */
class UOPENGOLF_API IOpenGolfPlayRules
{
public:
    virtual ~IOpenGolfPlayRules() = default;

    virtual EOpenGolfPlayMode GetPlayMode() const = 0;
    /**
     * Training: drills, placing the ball, the last shots' tracers, and shots saved while recording. Nothing is scored, and
     * no club is picked for the player.
     */
    virtual bool IsTraining() const = 0;
    /** At rest and waiting for the next shot. */
    virtual bool IsBallAtAddress(const AUOpenGolfGameMode& Mode) const = 0;
    /** The next shot takes the lie rules' cut: from every lie on a hole; in Training only from a ball placed for practice. */
    virtual bool PenalisesLie(const AUOpenGolfGameMode& Mode) const = 0;
    /** The ring round the cup that marks the gimmie distance: on a hole being scored, until it is holed. */
    virtual bool ShowsGimmieRing(const AUOpenGolfGameMode& Mode) const = 0;
    /** The hole starts over on the tee: a round's hole takes its setup's conditions again. */
    virtual void OnRestart(AUOpenGolfGameMode& Mode) const = 0;
    /** The ball is on the tee: a hole starts down its opening aim; Training keeps the aim across shots. */
    virtual void OnTeedUp(AUOpenGolfGameMode& Mode) const = 0;
    /** A shot that counts (not a practice one) has stopped: Training tees up again after a while; a hole scores it. */
    virtual void OnBallAtRest(AUOpenGolfGameMode& Mode, const FOpenFairwayShotResult& Result) const = 0;
    /** Why the next shot can't be played now (a drill's reason, a finished hole, a ball still moving), or empty. */
    virtual FString RejectShot(const AUOpenGolfGameMode& Mode) const = 0;
    /** Readies the ball for a shot that will be played: Training tees up; a hole plays it from where the ball lies. */
    virtual void BeforeShot(AUOpenGolfGameMode& Mode) const = 0;
};

namespace OpenGolfPlayRules
{
    /** The rules of a play mode. */
    UOPENGOLF_API const IOpenGolfPlayRules& For(EOpenGolfPlayMode Mode);
}
