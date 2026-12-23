// SPDX-License-Identifier: MIT
#pragma once

#include "Components/ActorComponent.h"
#include "BallPlacementComponent.generated.h"

class AUOpenGolfGameMode;
class APlayerController;
class SHoleMinimap;

/**
 * Placing the ball in Training. While placing, the pointer is the ball crosshair and the next click on the ground, or A
 * on a gamepad, places the ball there and ends placing; a spot the ball cannot go keeps placing. Over the HUD's hole map
 * the ball goes on the ground at the point the map shows, not the world behind it. Ground is level enough ground for the
 * ball, found through any trees.
 */
UCLASS(ClassGroup = UOpenGolf)
class UOPENGOLF_API UBallPlacementComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UBallPlacementComponent();

    /** Starts or ends placing; it starts only where the game mode lets a Training ball be placed. */
    void SetPlacing(bool bPlacing);
    bool IsPlacing() const { return bPlacing; }

    /** Places the ball on the ground under a viewport position, in Training; false when no ground is there. */
    bool PlaceAtScreen(const FVector2D& ScreenPosition);
    /** While placing, places the ball where the pointer is and ends placing; false, still placing, where it cannot go. */
    bool PlaceAtPointer();
    /** While placing, places the ball under a world XY point picked on the hole map and ends placing. */
    bool PlaceOnMap(const FVector2D& World);
    /** Where the ball would go at the current pointer, without placing it. */
    bool GetPreview(FHitResult& Ground) const;

    /** The HUD's hole map: while the pointer is over it, placing the ball uses the point it shows. */
    void SetHoleMap(const TSharedRef<SHoleMinimap>& Map) { HoleMap = Map; }

private:
    APlayerController* GetPlayer() const;
    AUOpenGolfGameMode* GetMode() const;
    /** The world XY the pointer is over on the hole map; unset while it is elsewhere. */
    TOptional<FVector2D> GetMapPointer() const;
    /** The pointer is over the game's viewport, not over a panel or outside the window. */
    bool IsPointerInViewport() const;
    bool FindScreenGround(const AUOpenGolfGameMode& Mode, const FVector2D& ScreenPosition, FHitResult& Ground) const;
    /** Level enough ground for the ball under Point, through any trees. */
    bool FindGroundBelow(const AUOpenGolfGameMode& Mode, const FVector& Point, FHitResult& Ground) const;
    /** The ground under a hole map pick at World, traced from the map's sampled height there. */
    bool FindMapGround(const AUOpenGolfGameMode& Mode, const FVector2D& World, FHitResult& Ground) const;

    bool bPlacing = false;
    TWeakPtr<SHoleMinimap> HoleMap;
};
