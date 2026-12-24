// SPDX-License-Identifier: MIT
#pragma once

#include "GameFramework/PlayerController.h"
#include "Layout/Geometry.h"

/** Places HUD marks over points in the world. */
namespace HudProjection
{
    /**
     * World in the local units of a widget that fills Player's viewport, whatever DPI scale it sits under; unset when it
     * is behind the camera. It may lie outside the widget.
     */
    inline TOptional<FVector2D> ToLocal(const APlayerController& Player, const FGeometry& Geometry, const FVector& World)
    {
        int32 ViewportX = 0;
        int32 ViewportY = 0;
        Player.GetViewportSize(ViewportX, ViewportY);
        FVector2D Pixels;
        if (ViewportX <= 0 || ViewportY <= 0 || !Player.ProjectWorldLocationToScreen(World, Pixels, true))
            return {};
        return Pixels * (FVector2D(Geometry.GetLocalSize()) / FVector2D(ViewportX, ViewportY));
    }
} // namespace HudProjection
