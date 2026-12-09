// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GreenGrid/GreenGridBuild.h"

/**
 * The hole map's heat map of one green, apart from any world: square cells over the green under the cup, each in the
 * green grid's height colour (GreenGrid::HeightColor) for the green's own height range, red low to green high, and
 * clear off the green. The cells line up with the hole map, so the minimap draws the picture as a plain box. Pure and
 * thread-safe; the ground comes from the two callbacks, as for GreenGrid::Build. All positions are world cm.
 */
namespace GreenHeatMap
{
    struct FParams
    {
        /** The cup: the heat map covers the green under it. */
        FVector2D Cup = FVector2D::ZeroVector;
        /** The hole map's up (FHoleMapFrame::Up): rows run across it, row 0 at its far end. Zero means +X. */
        FVector2D Up = FVector2D(1, 0);
        double CellCm = GreenGridLook::HeatMapCellCm;
        /** The fill reaches no further than this from the cup (cm), and covers at most MaxCells cells. */
        double MaxReachCm = GreenGridLook::MaxReachCm;
        int32 MaxCells = 60000;
    };

    struct FRaster
    {
        /** World XY of the picture's top-left corner: its far end (along Up) on the left (against Right). */
        FVector2D Corner = FVector2D::ZeroVector;
        /** Along the picture's rows' up; the picture's +X is FHoleMapFrame-style Right, (-Up.Y, Up.X). */
        FVector2D Up = FVector2D(1, 0);
        double CellCm = 0;
        int32 Width = 0;
        int32 Height = 0;
        /**
         * sRGB, row-major, row 0 at the far end. Off the green the alpha is 0 and the colour is the nearest green cell's,
         * so filtering and mips blend to clear rather than to black. One clear cell borders the green all round.
         */
        TArray<FColor> Pixels;
        /** Cells on the green. */
        int32 Cells = 0;
        /** The fill stopped at FParams::MaxCells. */
        bool bCapped = false;
        /** The lowest and highest ground (cm) on the green: the ends of the colours. */
        double LowCm = 0, HighCm = 0;

        bool IsEmpty() const { return Cells == 0; }
        /** The picture's size in world cm, across (along Right) and along Up. */
        FVector2D GetSizeCm() const { return FVector2D(Width, Height) * CellCm; }
        /** The pixel at column X, row Y. */
        const FColor& At(int32 X, int32 Y) const { return Pixels[Y * Width + X]; }
        /** The pixel whose cell holds a world XY position; null outside the picture. */
        const FColor* AtWorld(FVector2D World) const;
    };

    /**
     * The heat map of the green under Params.Cup: empty when the cup is not on the green. The green is filled from the
     * cup's cell outwards across neighbouring cells whose centres are on it, so another green nearby is left out.
     */
    FRaster Build(const FParams& Params, GreenGrid::FIsGreen IsGreen, GreenGrid::FHeight HeightCm);

    /**
     * Switches the heat map on as the ball comes to rest within ShowWithinCm of the cup and off as it comes to rest
     * beyond it. A new green (the cup moved) starts from whether the ball is near; otherwise the player's own choice
     * stands until the ball crosses ShowWithinCm.
     */
    class FAutoSwitch
    {
    public:
        explicit FAutoSwitch(double InShowWithinCm = GreenGridLook::HeatMapShowWithinCm)
            : ShowWithinCm(InShowWithinCm) {}

        /** The heat map's state with the ball at rest DistanceCm from Cup, given that it is bShown now. */
        bool Update(double DistanceCm, FVector2D Cup, bool bShown);

    private:
        double ShowWithinCm;
        TOptional<FVector2D> LastCup;
        bool bWasNear = false;
    };
} // namespace GreenHeatMap
