// SPDX-License-Identifier: MIT
#include "OpenFairwayWater.h"
#include "OpenFairway/Polygon.h"

OpenFairway::Water::FWaterParams FOpenFairwayWaterSettings::ToCore() const
{
    OpenFairway::Water::FWaterParams Params;
    Params.DensityKgM3 = DensityKgM3;
    Params.DragCoefficient = DragCoefficient;
    Params.SpinDecayPerS = SpinDecayPerS;
    Params.SkipMinSpeedMps = SkipMinSpeedMps;
    Params.SkipRestitution = SkipRestitution;
    Params.SkipSpeedRetention = SkipSpeedRetention;
    Params.MaxSubmergedS = MaxSubmergedS;
    return Params;
}

bool FOpenFairwayWaterVolume::ContainsPlan(const FVector2D& PointCm) const
{
    return Bounds.IsInside(PointCm) && OpenFairway::Polygon::Contains(OutlineCm, PointCm);
}

namespace
{
    bool Prepare(FOpenFairwayWaterVolume& Volume)
    {
        if (Volume.OutlineCm.Num() < 3 || !FMath::IsFinite(Volume.LevelCm))
            return false;
        Volume.Bounds = FBox2D(Volume.OutlineCm);
        return true;
    }
}

int32 UOpenFairwayWaterSubsystem::Register(const FOpenFairwayWaterVolume& Volume)
{
    FOpenFairwayWaterVolume Prepared = Volume;
    if (!Prepare(Prepared))
        return INDEX_NONE;
    const int32 Handle = NextHandle++;
    Volumes.Add(Handle, MoveTemp(Prepared));
    return Handle;
}

bool UOpenFairwayWaterSubsystem::Update(int32 Handle, const FOpenFairwayWaterVolume& Volume)
{
    FOpenFairwayWaterVolume* Existing = Volumes.Find(Handle);
    FOpenFairwayWaterVolume Prepared = Volume;
    if (!Existing || !Prepare(Prepared))
        return false;
    *Existing = MoveTemp(Prepared);
    return true;
}

void UOpenFairwayWaterSubsystem::Unregister(int32 Handle)
{
    Volumes.Remove(Handle);
}

const FOpenFairwayWaterVolume* UOpenFairwayWaterSubsystem::VolumeAt(const FVector& PointCm) const
{
    const FOpenFairwayWaterVolume* Best = nullptr;
    for (const auto& [Handle, Volume] : Volumes)
        if (Volume.ContainsPlan(FVector2D(PointCm)) && (!Best || Volume.LevelCm > Best->LevelCm))
            Best = &Volume;
    return Best;
}

int32 UOpenFairwayWaterSubsystem::WetAt(const FVector& Point, double RadiusCm) const
{
    int32 Found = INDEX_NONE;
    for (const auto& [Handle, Volume] : Volumes)
        if (Point.Z - RadiusCm < Volume.LevelCm && Volume.ContainsPlan(FVector2D(Point)) && (Found == INDEX_NONE || Handle < Found))
            Found = Handle;
    return Found;
}

double UOpenFairwayWaterSubsystem::ImmersionAt(const FVector& PointCm, double RadiusCm, int32* OutHandle) const
{
    const int32 Handle = WetAt(PointCm, RadiusCm);
    if (OutHandle)
        *OutHandle = Handle;
    const FOpenFairwayWaterVolume* Volume = Handle == INDEX_NONE ? nullptr : Volumes.Find(Handle);
    return Volume ? FMath::Clamp(Volume->LevelCm - (PointCm.Z - RadiusCm), 0.0, 2.0 * RadiusCm) : 0.0;
}

TOptional<TPair<float, int32>> UOpenFairwayWaterSubsystem::FindEntry(const FVector& Start, const FVector& End, double RadiusCm) const
{
    if (Volumes.IsEmpty())
        return {};
    const FBox2D Move(TArray<FVector2D>{FVector2D(Start), FVector2D(End)});
    bool bNear = false;
    for (const auto& [Handle, Volume] : Volumes)
        bNear |= Volume.Bounds.Intersect(Move) && FMath::Min(Start.Z, End.Z) - RadiusCm < Volume.LevelCm;
    if (!bNear || WetAt(Start, RadiusCm) != INDEX_NONE || WetAt(End, RadiusCm) == INDEX_NONE)
        return {};
    // Dry at the start and wet at the end: halve the move until the first wet point is pinned to a few microns, whether
    // the ball came down through the surface or rolled in over the edge.
    float Dry = 0.0f, Wet = 1.0f;
    for (int32 Step = 0; Step < 20; ++Step)
    {
        const float Mid = (Dry + Wet) * 0.5f;
        (WetAt(FMath::Lerp(Start, End, Mid), RadiusCm) == INDEX_NONE ? Dry : Wet) = Mid;
    }
    return TPair<float, int32>(Wet, WetAt(FMath::Lerp(Start, End, Wet), RadiusCm));
}

bool UOpenFairwayWaterSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    // Preview worlds too: tests play shots in them.
    return Super::DoesSupportWorldType(WorldType) || WorldType == EWorldType::EditorPreview || WorldType == EWorldType::GamePreview;
}
