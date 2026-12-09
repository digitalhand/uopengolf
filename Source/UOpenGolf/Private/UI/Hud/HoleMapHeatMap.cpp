// SPDX-License-Identifier: MIT
#include "UI/Hud/HoleMapHeatMap.h"

#include "Engine/Texture2D.h"
#include "GreenGrid/GreenGround.h"
#include "HAL/PlatformTime.h"
#include "OpenGolfTerrain.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogUOpenGolfHeatMap, Log, All);

bool FHoleMapHeatMap::FKey::Matches(const FKey& Other) const
{
    return bSet && Other.bSet && Terrain == Other.Terrain && TerrainTransform.Equals(Other.TerrainTransform, 0.1)
        && Cup.Equals(Other.Cup, 1.0) && Up.Equals(Other.Up, 1e-6);
}

FHoleMapHeatMap::FHoleMapHeatMap()
{
    Brush.DrawAs = ESlateBrushDrawType::Image;
    Brush.Tiling = ESlateBrushTileType::NoTile;
}

FHoleMapHeatMap::~FHoleMapHeatMap()
{
    // The worker reads Window; it finishes before the window can go.
    if (Building.IsValid())
        Building.Wait();
}

void FHoleMapHeatMap::Update(const AOpenGolfTerrainArea* Terrain, const FVector& Cup, FVector2D Up)
{
    FKey Next;
    Next.Terrain = Terrain;
    Next.TerrainTransform = Terrain ? Terrain->GetActorTransform() : FTransform::Identity;
    Next.Cup = Cup;
    Next.Up = Up;
    Next.bSet = true;
    if (Building.IsValid() && Building.IsCompleted())
    {
        FBuilt Built = MoveTemp(Building.GetResult());
        Building = UE::Tasks::TTask<FBuilt>();
        Window.Reset();
        // A picture for an older request is dropped; a new one starts below.
        if (Requested.Matches(Next))
            Publish(Built);
    }
    // A picture of another green comes off at once, rather than wait for the new one.
    if (Published.bSet && !Published.Matches(Next))
        ClearPicture();
    if (!Building.IsValid() && !Published.Matches(Next))
        StartBuild(Next);
}

void FHoleMapHeatMap::StartBuild(const FKey& Key)
{
    Requested = Key;
    const AOpenGolfTerrainArea* Terrain = Key.Terrain.Get();
    const UOpenGolfTerrainDefinition* Definition = Terrain ? Terrain->Definition.Get() : nullptr;
    if (!Definition)
    {
        // A course of Landscape alone has no outlines to find its green by.
        Published = Key;
        return;
    }
    const FTransform ToWorld = Key.TerrainTransform;
    const FVector Scale = ToWorld.GetScale3D().GetAbs();
    const double ReachM = (GreenGridLook::MaxReachCm + 2 * GreenGridLook::HeatMapCellCm) / 100.0
        / FMath::Max(FMath::Min(Scale.X, Scale.Y), UE_KINDA_SMALL_NUMBER);
    const FVector2D CupM = GreenGrid::ToTerrainM(ToWorld, FVector2D(Key.Cup));
    // Only the outlines near the cup, so the worker's surface tests scan a handful rather than the whole course.
    Window.Reset(Definition->MakeWindow(FBox2D(CupM - FVector2D(ReachM), CupM + FVector2D(ReachM)), 1.0, GetTransientPackage()));
    const GreenGrid::FTerrainGround Ground{Window.Get(), ToWorld};
    GreenHeatMap::FParams Params;
    Params.Cup = FVector2D(Key.Cup);
    Params.Up = Key.Up;
    // The worker reads the window, which this keeps until the worker is done, and copies only.
    Building = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Ground, Params]
    {
        const double Start = FPlatformTime::Seconds();
        FBuilt Built;
        Built.Raster = GreenHeatMap::Build(Params,
            [&Ground](FVector2D World) { return Ground.IsGreen(World); },
            [&Ground](FVector2D World) { return Ground.HeightCm(World); });
        if (!Built.Raster.IsEmpty())
        {
            HoleMapCompositor::FPicture Picture;
            Picture.Width = Built.Raster.Width;
            Picture.Height = Built.Raster.Height;
            Picture.Pixels = MoveTemp(Built.Raster.Pixels);
            Built.Mips = HoleMapCompositor::BuildMips(Picture);
        }
        Built.WorkerMs = (FPlatformTime::Seconds() - Start) * 1000.0;
        return Built;
    });
}

void FHoleMapHeatMap::Publish(FBuilt& Built)
{
    Published = Requested;
    if (Built.Mips.IsEmpty())
    {
        UE_LOG(LogUOpenGolfHeatMap, Log, TEXT("Green heat map: no green under the cup."));
        return;
    }
    Texture.Reset(HoleMapCompositor::MakeTexture(Built.Mips, TEXT("GreenHeatMap")));
    Brush.SetResourceObject(Texture.Get());
    Corner = Built.Raster.Corner;
    SizeCm = Built.Raster.GetSizeCm();
    UE_LOG(LogUOpenGolfHeatMap, Log, TEXT("Green heat map: %d cells%s, %dx%d pixels, worker %.1f ms."), Built.Raster.Cells,
        Built.Raster.bCapped ? TEXT(" (capped)") : TEXT(""), Built.Raster.Width, Built.Raster.Height, Built.WorkerMs);
}

void FHoleMapHeatMap::ClearPicture()
{
    Brush.SetResourceObject(nullptr);
    Texture.Reset();
    Published = FKey();
}
