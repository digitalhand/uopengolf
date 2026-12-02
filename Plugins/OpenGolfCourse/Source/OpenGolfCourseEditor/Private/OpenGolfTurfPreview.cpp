// SPDX-License-Identifier: MIT
#include "OpenGolfTerrainBuilder.h"
#include "OpenGolfTerrain.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"

namespace OpenGolfTurfPreviewDetail
{
    const FName PreviewTag(TEXT("OpenGolf.TurfPreview"));
    // The course's ground squares; tiles anchor to whole metres, so no tile straddles a square's edge.
    constexpr double SquareM = 64;

    double DistanceToPath(const TArray<FVector2D>& PathM, FVector2D PointM)
    {
        double Best = PathM.IsEmpty() ? TNumericLimits<double>::Max() : FVector2D::Distance(PathM[0], PointM);
        for (int32 I = 1; I < PathM.Num(); ++I)
            Best = FMath::Min(Best, FMath::Sqrt(FMath::PointDistToSegmentSquared(FVector(PointM, 0), FVector(PathM[I - 1], 0), FVector(PathM[I], 0))));
        return Best;
    }

    /** How far beyond a square a region can still change its blades: the widest distance band, plus a tile. */
    double WindowMargin(const TArray<UOpenGolfVegetationPreset*>& Presets)
    {
        double Margin = 4;
        for (const UOpenGolfVegetationPreset* Preset : Presets)
            Margin = FMath::Max(Margin, FMath::Max(Preset->MaximumDistanceFromPlayM, Preset->MinimumDistanceFromPlayM) + 4.0);
        return Margin;
    }

    FString PresetLabel(const UOpenGolfVegetationPreset& Preset)
    {
        FString Name = Preset.GetName();
        Name.RemoveFromStart(TEXT("DA_"));
        return Name;
    }
} // namespace OpenGolfTurfPreviewDetail

int32 UOpenGolfTerrainBuilder::RemoveTurfPreview(AOpenGolfTerrainArea* Area)
{
    using namespace OpenGolfTurfPreviewDetail;
    if (!IsValid(Area) || !Area->GetWorld())
        return 0;
    TArray<AActor*> Preview;
    for (TActorIterator<AActor> It(Area->GetWorld()); It; ++It)
        if (It->ActorHasTag(PreviewTag))
            Preview.Add(*It);
    for (AActor* Actor : Preview)
    {
        Actor->Modify();
        Actor->Destroy();
    }
    return Preview.Num();
}

bool UOpenGolfTerrainBuilder::PlaceTurfPreview(AOpenGolfTerrainArea* Area, const TArray<UOpenGolfVegetationPreset*>& Presets,
    const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, const TArray<FVector2D>& PathM, float RadiusM,
    const FString& Folder, int32& Instances, FString& Error)
{
    using namespace OpenGolfTurfPreviewDetail;
    Instances = 0;
    if (!IsValid(Area) || !Area->Definition || !Area->GetWorld() || Area->GetWorld()->IsGameWorld() || PathM.IsEmpty() ||
        RadiusM <= 0 || Presets.IsEmpty() || Presets.Contains(nullptr))
    {
        Error = TEXT("Pick an editor terrain area with a definition, a path, a radius and presets.");
        return false;
    }
    RemoveTurfPreview(Area);
    const UOpenGolfTerrainDefinition& Definition = *Area->Definition;
    const double Margin = WindowMargin(Presets);
    const double Yaw = Area->GetActorRotation().Yaw;
    const FBox2D Reach = FBox2D(PathM).ExpandBy(RadiusM);
    TMap<TPair<UOpenGolfVegetationPreset*, UStaticMesh*>, TArray<FTransform>> Batches;
    int32 Squares = 0;
    const double StartS = FPlatformTime::Seconds();
    for (int32 Y = FMath::FloorToInt(Reach.Min.Y / SquareM); Y <= FMath::FloorToInt(Reach.Max.Y / SquareM); ++Y)
    {
        for (int32 X = FMath::FloorToInt(Reach.Min.X / SquareM); X <= FMath::FloorToInt(Reach.Max.X / SquareM); ++X)
        {
            const FBox2D Box(FVector2D(X, Y) * SquareM, FVector2D(X + 1, Y + 1) * SquareM);
            if (DistanceToPath(PathM, Box.GetCenter()) > RadiusM + SquareM * 0.5 * UE_SQRT_2)
                continue;
            ++Squares;
            const UOpenGolfTerrainDefinition* Window = Definition.MakeWindow(Box, Margin);
            const TArray<FVector2D> Outline = {Box.Min, FVector2D(Box.Max.X, Box.Min.Y), Box.Max, FVector2D(Box.Min.X, Box.Max.Y)};
            auto Ground = [Area, Window](FVector2D P, FVector& Position, FVector& Normal)
            {
                return Area->GroundAt(Area->GetActorTransform().TransformPosition(FVector(P.X * 100, P.Y * 100, Window->HeightAt(P) * 100)), Position, Normal);
            };
            for (UOpenGolfVegetationPreset* Preset : Presets)
            {
                TArray<FOpenGolfScatterPoint> Points;
                if (!Window->Scatter(*Preset, &Outline, Ground, Points, Error, Yaw))
                {
                    Error = FString::Printf(TEXT("%s, square %d,%d: %s"), *Preset->GetName(), X, Y, *Error);
                    return false;
                }
                for (const FOpenGolfScatterPoint& Point : Points)
                {
                    const TArray<TObjectPtr<UStaticMesh>>& Meshes = Preset->Tiles.IsValidIndex(Point.Tile) ? Preset->Tiles[Point.Tile].Meshes : Preset->Meshes;
                    if (!Meshes.IsEmpty() && Meshes[FMath::Abs(Point.Seed) % Meshes.Num()])
                        Batches.FindOrAdd({Preset, Meshes[FMath::Abs(Point.Seed) % Meshes.Num()]}).Add(Point.Transform);
                }
            }
        }
    }
    UWorld* World = Area->GetWorld();
    TMap<UOpenGolfVegetationPreset*, int32> Numbers;
    for (auto& [Key, Transforms] : Batches)
    {
        UOpenGolfVegetationPreset* Preset = Key.Key;
        UStaticMesh* Mesh = Key.Value;
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transactional;
        AActor* Actor = World->SpawnActor<AActor>(Params);
        auto* Blades = NewObject<UInstancedStaticMeshComponent>(Actor, TEXT("Blades"), RF_Transactional);
        Actor->SetRootComponent(Blades);
        Actor->AddInstanceComponent(Blades);
        Blades->SetMobility(EComponentMobility::Static);
        Blades->SetStaticMesh(Mesh);
        // As the editor's vegetation bake: grass never collides or casts shadows, and fades out at its cull distance.
        Blades->SetCollisionProfileName(TEXT("NoCollision"));
        Blades->SetCastShadow(false);
        Blades->bEvaluateWorldPositionOffset = Preset->bWindMotion;
        Blades->WorldPositionOffsetDisableDistance = Preset->bWindMotion ? FMath::RoundToInt(Preset->WindMotionDisableDistanceM * 100) : 0;
        Blades->InstanceStartCullDistance = FMath::RoundToInt(Preset->CullDistanceM * 75);
        Blades->InstanceEndCullDistance = FMath::RoundToInt(Preset->CullDistanceM * 100);
        for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
            if (UMaterialInterface* const* Course = MaterialRemap.Find(Mesh->GetMaterial(Slot)))
                Blades->SetMaterial(Slot, *Course);
        Blades->AddInstances(Transforms, false, true);
        Blades->RegisterComponent();
        Actor->Tags.Add(PreviewTag);
        Actor->SetActorLabel(FString::Printf(TEXT("TurfPreview_%s_%02d"), *PresetLabel(*Preset), ++Numbers.FindOrAdd(Preset)));
        Actor->SetFolderPath(FName(*Folder));
        Instances += Transforms.Num();
    }
    World->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("Turf preview: %d squares, %d instances in %d actors, %.1f s"), Squares, Instances, Batches.Num(),
        FPlatformTime::Seconds() - StartS);
    return true;
}
