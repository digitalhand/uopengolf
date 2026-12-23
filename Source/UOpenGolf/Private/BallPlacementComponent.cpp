// SPDX-License-Identifier: MIT
#include "BallPlacementComponent.h"

#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/PlayerController.h"
#include "OpenFairwayBall.h"
#include "OpenGolfTerrain.h"
#include "UI/Hud/HoleMinimap.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"
#include "Widgets/SViewport.h"

namespace BallPlacementDetail
{
    // Clicks reach this far to place the ball.
    constexpr float PlaceReachCm = 100000.0f;
    // Steeper ground than this (the normal's Z) is no place for a ball.
    constexpr double MinGroundNormalZ = 0.7;
}

UBallPlacementComponent::UBallPlacementComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

APlayerController* UBallPlacementComponent::GetPlayer() const
{
    return Cast<APlayerController>(GetOwner());
}

AUOpenGolfGameMode* UBallPlacementComponent::GetMode() const
{
    const UWorld* World = GetWorld();
    return World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
}

void UBallPlacementComponent::SetPlacing(bool bInPlacing)
{
    const AUOpenGolfGameMode* Mode = GetMode();
    const bool bCanPlace = bInPlacing && Mode && Mode->CanPlaceTrainingBall();
    if (bPlacing == bCanPlace)
        return;
    bPlacing = bCanPlace;
    APlayerController* Player = GetPlayer();
    if (!Player)
        return;
    Player->CurrentMouseCursor = bPlacing ? EMouseCursor::Crosshairs : EMouseCursor::Default;
    if (ULocalPlayer* LocalPlayer = Player->GetLocalPlayer(); LocalPlayer && FSlateApplication::IsInitialized())
    {
        auto& Slate = FSlateApplication::Get();
        if (bPlacing && LocalPlayer->ViewportClient)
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

bool UBallPlacementComponent::PlaceAtPointer()
{
    if (!bPlacing)
        return false;
    if (const TOptional<FVector2D> OnMap = GetMapPointer())
        return PlaceOnMap(*OnMap);
    const APlayerController* Player = GetPlayer();
    FVector2D ScreenPosition;
    if (!Player || !Player->GetMousePosition(ScreenPosition.X, ScreenPosition.Y) || !PlaceAtScreen(ScreenPosition))
        return false;
    SetPlacing(false);
    return true;
}

TOptional<FVector2D> UBallPlacementComponent::GetMapPointer() const
{
    const TSharedPtr<SHoleMinimap> Map = HoleMap.Pin();
    return Map ? Map->GetPointerWorld() : TOptional<FVector2D>();
}

bool UBallPlacementComponent::PlaceAtScreen(const FVector2D& ScreenPosition)
{
    AUOpenGolfGameMode* Mode = GetMode();
    FHitResult Ground;
    return Mode && FindScreenGround(*Mode, ScreenPosition, Ground) && Mode->PlaceBallAt(Ground.ImpactPoint);
}

bool UBallPlacementComponent::IsPointerInViewport() const
{
    // As APlayerController::IsInViewportClient, which is protected.
    const APlayerController* Player = GetPlayer();
    const ULocalPlayer* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
    const UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
    const TSharedPtr<const FSlateUser> User = LocalPlayer ? LocalPlayer->GetSlateUser() : nullptr;
    return Viewport && User && User->IsWidgetDirectlyUnderCursor(Viewport->GetGameViewportWidget());
}

bool UBallPlacementComponent::GetPreview(FHitResult& Ground) const
{
    const AUOpenGolfGameMode* Mode = GetMode();
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!bPlacing || !Ball || Ball->IsMoving() || !Mode->CanPlaceTrainingBall())
        return false;
    // Over the hole map, the ground at the point the map shows, as a click or A there places it; not the world behind it.
    if (const TOptional<FVector2D> OnMap = GetMapPointer())
        return FindMapGround(*Mode, *OnMap, Ground) && Mode->CanPlaceBallAt(Ground.ImpactPoint);
    const APlayerController* Player = GetPlayer();
    FVector2D ScreenPosition;
    return Player && IsPointerInViewport() && Player->GetMousePosition(ScreenPosition.X, ScreenPosition.Y) &&
        FindScreenGround(*Mode, ScreenPosition, Ground) && Mode->CanPlaceBallAt(Ground.ImpactPoint);
}

bool UBallPlacementComponent::FindScreenGround(const AUOpenGolfGameMode& Mode, const FVector2D& ScreenPosition, FHitResult& Ground) const
{
    const AUOpenGolfRange* Range = Mode.GetRange();
    const APlayerController* Player = GetPlayer();
    FVector Origin, Direction;
    if (!Range || !IsValid(Range->Terrain) || !Player || !Player->DeprojectScreenPositionToWorld(ScreenPosition.X, ScreenPosition.Y, Origin, Direction))
        return false;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(UOpenGolfPlaceBall), false, Mode.GetBall());
    FHitResult Hit;
    if (!GetWorld()->LineTraceSingleByChannel(Hit, Origin, Origin + Direction * BallPlacementDetail::PlaceReachCm, ECC_Visibility, Params))
        return false;
    return FindGroundBelow(Mode, Hit.ImpactPoint, Ground);
}

bool UBallPlacementComponent::FindGroundBelow(const AUOpenGolfGameMode& Mode, const FVector& Point, FHitResult& Ground) const
{
    // Find the ground under the point, through any trees.
    const AUOpenGolfRange* Range = Mode.GetRange();
    return Range && IsValid(Range->Terrain) && Range->Terrain->GroundHitAt(Point, Ground, AUOpenGolfBall::ContactChannel)
        && Ground.ImpactNormal.Z > BallPlacementDetail::MinGroundNormalZ;
}

bool UBallPlacementComponent::FindMapGround(const AUOpenGolfGameMode& Mode, const FVector2D& World, FHitResult& Ground) const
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

bool UBallPlacementComponent::PlaceOnMap(const FVector2D& World)
{
    AUOpenGolfGameMode* Mode = GetMode();
    FHitResult Ground;
    if (!bPlacing || !Mode || !FindMapGround(*Mode, World, Ground) || !Mode->PlaceBallAt(Ground.ImpactPoint))
        return false;
    SetPlacing(false);
    return true;
}
