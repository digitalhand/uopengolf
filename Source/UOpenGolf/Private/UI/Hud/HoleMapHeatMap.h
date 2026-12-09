// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GreenGrid/GreenHeatMap.h"
#include "HoleMap/HoleMapCompositor.h"
#include "Styling/SlateBrush.h"
#include "Tasks/Task.h"
#include "UObject/StrongObjectPtr.h"

class AOpenGolfTerrainArea;
class UOpenGolfTerrainDefinition;
class UTexture2D;

/**
 * The minimap's heat map of the green under the cup (GreenHeatMap::Build), as a mipmapped texture lined up with the hole
 * map. The minimap calls Update every tick while the heat map is shown. A change of green, terrain or map direction
 * starts a new picture: the game thread cuts the terrain definition down to the cup's surroundings
 * (UOpenGolfTerrainDefinition::MakeWindow) and a worker samples it and builds the mips, so no frame waits for the
 * ground. The old picture goes at once. A terrain without a definition, or a cup off the green, gets no picture.
 */
class FHoleMapHeatMap
{
public:
    FHoleMapHeatMap();
    ~FHoleMapHeatMap();

    void Update(const AOpenGolfTerrainArea* Terrain, const FVector& Cup, FVector2D Up);

    /** The picture to draw, null while there is none. */
    const FSlateBrush* GetBrush() const { return Texture ? &Brush : nullptr; }
    /** World XY of the picture's top-left corner (its far end, on the left) and its size in cm, across and along up. */
    FVector2D GetCorner() const { return Corner; }
    FVector2D GetSizeCm() const { return SizeCm; }
    bool IsBuilding() const { return Building.IsValid(); }

private:
    /** What a picture is for: the green under Cup on Terrain as it stands, lined up with Up. */
    struct FKey
    {
        TWeakObjectPtr<const AOpenGolfTerrainArea> Terrain;
        FTransform TerrainTransform = FTransform::Identity;
        FVector Cup = FVector::ZeroVector;
        FVector2D Up = FVector2D::ZeroVector;
        bool bSet = false;

        bool Matches(const FKey& Other) const;
    };

    /** A finished picture from the worker: its placement and its mip chain, empty for no green. */
    struct FBuilt
    {
        GreenHeatMap::FRaster Raster;
        TArray<HoleMapCompositor::FPicture> Mips;
        double WorkerMs = 0;
    };

    void StartBuild(const FKey& Key);
    void Publish(FBuilt& Built);
    void ClearPicture();

    /** The picture last started, and the one finished (its texture null when it found no green). */
    FKey Requested, Published;
    UE::Tasks::TTask<FBuilt> Building;
    /** The terrain around the cup that the worker reads; kept alive until it finishes. */
    TStrongObjectPtr<UOpenGolfTerrainDefinition> Window;
    TStrongObjectPtr<UTexture2D> Texture;
    FSlateBrush Brush;
    FVector2D Corner = FVector2D::ZeroVector;
    FVector2D SizeCm = FVector2D::ZeroVector;
};
