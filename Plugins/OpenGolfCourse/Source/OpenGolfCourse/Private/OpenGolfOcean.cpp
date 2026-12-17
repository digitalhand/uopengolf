// SPDX-License-Identifier: MIT
#include "OpenGolfOcean.h"
#include "OpenGolfWaterBody.h"
#include "OpenGolfWaterLog.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GerstnerWaterWaves.h"
#include "Materials/MaterialInterface.h"
#include "WaterBodyOceanActor.h"
#include "WaterBodyOceanComponent.h"
#include "WaterRuntimeSettings.h"
#include "WaterSplineComponent.h"

const FName AOpenGolfOcean::OceanTag(TEXT("OpenGolf.Ocean"));

namespace
{
    const TCHAR* PluginOceanMaterialPath = TEXT("/Water/Materials/WaterSurface/Water_Material_Ocean.Water_Material_Ocean");
    const TCHAR* PluginOceanStaticMeshMaterialPath = TEXT("/Water/Materials/WaterSurface/LODs/Water_Material_Ocean_LOD.Water_Material_Ocean_LOD");
    const TCHAR* PluginFarMaterialPath = TEXT("/Water/Materials/WaterSurface/Water_FarMesh.Water_FarMesh");
    const TCHAR* PluginUnderwaterPath = TEXT("/Water/Materials/PostProcessing/M_UnderWater_PostProcess_Volume.M_UnderWater_PostProcess_Volume");
    /** How deep the plugin takes the sea to be under its surface; the seabed the backdrop carves is at most 40 m. */
    constexpr float ChannelDepthCm = 5000.0f;

    UMaterialInterface* LookOr(const TSoftObjectPtr<UMaterialInterface>& Chosen, const TCHAR* Fallback)
    {
        if (!Chosen.IsNull())
            if (UMaterialInterface* Material = Chosen.LoadSynchronous())
                return Material;
        return LoadObject<UMaterialInterface>(nullptr, Fallback);
    }
}

AOpenGolfOcean::AOpenGolfOcean()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
    Tags.Add(OceanTag);
#if WITH_EDITORONLY_DATA
    bIsSpatiallyLoaded = false;
#endif
}

void AOpenGolfOcean::SetShore(const TArray<FVector2D>& InLandCm, FVector2D ZoneMinCm, FVector2D ZoneMaxCm, double LevelCm, float SwellTowardDeg)
{
    Modify();
    LandCm = InLandCm;
    ZoneCm = FBox2D(ZoneMinCm, ZoneMaxCm);
    Swell.TowardDeg = FRotator::NormalizeAxis(SwellTowardDeg);
    SetActorLocation(FVector(ZoneCm.GetCenter(), LevelCm));
    RebuildOcean();
}

void AOpenGolfOcean::RebuildOcean()
{
#if WITH_EDITOR
    UWorld* World = GetWorld();
    // The plugin builds its meshes in the editor only; a play world has the ocean the level saved.
    if (!World || !GIsEditor || World->IsGameWorld() || IsTemplate() || HasAnyFlags(RF_ClassDefaultObject | RF_NeedLoad) || bIsEditorPreviewActor)
        return;
    if (!HasShore())
    {
        if (IsValid(Ocean))
            Ocean->Destroy();
        Ocean = nullptr;
        AOpenGolfWaterBody::EnsureWaterZone(World);
        return;
    }
    for (const FVector2D& Point : LandCm)
        if (!ZoneCm.IsInside(Point))
        {
            UE_LOG(LogOpenGolfWater, Warning, TEXT("%s: the land reaches the edge of its zone; prepare the shore again."), *GetActorNameOrLabel());
            return;
        }
    // The zone first: a new ocean fills the zone it finds.
    AOpenGolfWaterBody::EnsureWaterZone(World);
    const FVector Location(ZoneCm.GetCenter(), GetLevelCm());
    if (!IsValid(Ocean))
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transactional;
        Params.OverrideLevel = GetLevel();
        Ocean = World->SpawnActor<AWaterBodyOcean>(AWaterBodyOcean::StaticClass(), FTransform(Location), Params);
        if (!Ocean)
            return;
    }
    Ocean->Modify();
    Ocean->SetActorLabel(GetActorLabel() + TEXT("_Sea"));
    Ocean->SetFolderPath(GetFolderPath().IsNone() ? FName(TEXT("Water")) : GetFolderPath());
    Ocean->SetActorLocationAndRotation(Location, FRotator::ZeroRotator);
    Ocean->Tags.AddUnique(OceanTag);

    auto* Body = Cast<UWaterBodyOceanComponent>(Ocean->GetWaterBodyComponent());
    UWaterSplineComponent* Spline = Ocean->GetWaterSpline();
    if (!Body || !Spline)
        return;
    Body->Modify();
    // Our terrain is not a Landscape, and the backdrop carves its own seabed. The sea is out of play: nothing collides.
    Body->bAffectsLandscape = false;
    Body->CurveSettings.ChannelDepth = ChannelDepthCm;
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->SetWaterAndUnderWaterPostProcessMaterial(LookOr(WaterMaterial, PluginOceanMaterialPath),
        LoadObject<UMaterialInterface>(nullptr, PluginUnderwaterPath));
    Body->SetWaterStaticMeshMaterial(LookOr(StaticMeshMaterial, PluginOceanStaticMeshMaterialPath));
    Body->SetWaterInfoMaterial(GetDefault<UWaterRuntimeSettings>()->GetDefaultWaterInfoMaterial());

    // The land's outline, straight between its points, flat at the level; the plugin orders it itself.
    TArray<FVector> Points;
    Points.Reserve(LandCm.Num());
    for (const FVector2D& Point : LandCm)
        Points.Add(FVector(Point - ZoneCm.GetCenter(), 0.0));
    // Straight and closed before the plugin sees it. ResetSpline announces the change at once, while the points are
    // still curves, and the plugin then triangulates a curve that loops at the coast's sharp corners and warns.
    Spline->Modify();
    Spline->ClearSplinePoints(false);
    for (int32 Index = 0; Index < Points.Num(); ++Index)
        Spline->AddPoint(FSplinePoint(Index, Points[Index], ESplinePointType::Linear), false);
    Spline->SetClosedLoop(true, false);
    Spline->UpdateSpline();
    Spline->SynchronizeWaterProperties();

    ApplySwell();
    Body->SetOceanExtent(ZoneCm.GetSize());
    FOnWaterBodyChangedParams Changed;
    Changed.bShapeOrPositionChanged = true;
    Changed.bUserTriggered = true;
    Body->OnWaterBodyChanged(Changed);
    // The zone now holds the ocean: it sizes to it, gives it the far sea, and the ocean fills it.
    AOpenGolfWaterBody::EnsureWaterZone(World);
    Body->FillWaterZoneWithOcean();
#endif
}

UMaterialInterface* AOpenGolfOcean::GetFarMaterial() const
{
    return LookOr(FarMaterial, PluginFarMaterialPath);
}

bool AOpenGolfOcean::HasShore() const
{
    return LandCm.Num() >= 3 && ZoneCm.bIsValid && !IsActorBeingDestroyed();
}

void AOpenGolfOcean::ApplySwell()
{
    if (!IsValid(Ocean))
        return;
    UGerstnerWaterWaves* Waves = Cast<UGerstnerWaterWaves>(Ocean->GetWaterWaves());
    if (!Waves || Waves->GetOuter() != Ocean)
        Waves = NewObject<UGerstnerWaterWaves>(Ocean, NAME_None, RF_Transactional);
    auto* Generator = Cast<UGerstnerWaterWaveGeneratorSimple>(Waves->GerstnerWaveGenerator);
    if (!Generator)
        Waves->GerstnerWaveGenerator = Generator = NewObject<UGerstnerWaterWaveGeneratorSimple>(Waves, NAME_None, RF_Transactional);
    Generator->NumWaves = Swell.Waves;
    Generator->Seed = 11;
    Generator->MinWavelength = FMath::Min(Swell.MinWavelengthCm, Swell.MaxWavelengthCm);
    Generator->MaxWavelength = FMath::Max(Swell.MinWavelengthCm, Swell.MaxWavelengthCm);
    Generator->MinAmplitude = FMath::Min(Swell.MinAmplitudeCm, Swell.MaxAmplitudeCm);
    Generator->MaxAmplitude = FMath::Max(Swell.MinAmplitudeCm, Swell.MaxAmplitudeCm);
    Generator->WindAngleDeg = FRotator::NormalizeAxis(Swell.TowardDeg);
    Generator->DirectionAngularSpreadDeg = Swell.SpreadDeg;
    Generator->SmallWaveSteepness = Swell.Steepness;
    Generator->LargeWaveSteepness = Swell.Steepness * 0.6f;
    Waves->RecomputeWaves(false);
    Ocean->SetWaterWaves(Waves);
}

void AOpenGolfOcean::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    RebuildOcean();
}

void AOpenGolfOcean::Destroyed()
{
#if WITH_EDITOR
    // Deleting the sea in the editor deletes the plugin's ocean; a play world ends with its own copy.
    if (GIsEditor && GetWorld() && !GetWorld()->IsGameWorld() && IsValid(Ocean))
        Ocean->Destroy();
#endif
    Super::Destroyed();
}

void AOpenGolfOcean::PostDuplicate(bool bDuplicateForPIE)
{
    Super::PostDuplicate(bDuplicateForPIE);
    if (!bDuplicateForPIE)
        Ocean = nullptr;
}
