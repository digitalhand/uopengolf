// SPDX-License-Identifier: MIT
#include "OpenGolfTerrainBuilder.h"
#include "OpenGolfAssetNames.h"
#include "OpenGolfCourseTurf.h"
#include "OpenGolfTerrain.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedSlowTask.h"
#include "StaticMeshCompiler.h"

const FName UOpenGolfTerrainBuilder::CourseTurfTag(TEXT("OpenGolf.CourseTurf"));

namespace OpenGolfTurfPreviewDetail
{
    const FName PreviewTag(TEXT("OpenGolf.TurfPreview"));
    // The course's ground squares; tiles anchor to whole metres, so no tile straddles a square's edge.
    constexpr double SquareM = UOpenGolfTerrainDefinition::SquareM;

    using OpenGolfCourseTurf::FBatches;
    using OpenGolfCourseTurf::SquareBox;

    double DistanceToPath(const TArray<FVector2D>& PathM, FVector2D PointM)
    {
        double Best = PathM.IsEmpty() ? TNumericLimits<double>::Max() : FVector2D::Distance(PathM[0], PointM);
        for (int32 I = 1; I < PathM.Num(); ++I)
            Best = FMath::Min(Best, FMath::Sqrt(FMath::PointDistToSegmentSquared(FVector(PointM, 0), FVector(PathM[I - 1], 0), FVector(PathM[I], 0))));
        return Best;
    }

    FString PresetLabel(const UOpenGolfVegetationPreset& Preset)
    {
        FString Name = Preset.GetName();
        Name.RemoveFromStart(TEXT("DA_"));
        return Name;
    }

    /** Scatters every preset on one square, each blade grounded by a trace onto the built squares. */
    bool ScatterSquare(const AOpenGolfTerrainArea& Area, const UOpenGolfTerrainDefinition& Window, FIntPoint Square,
        const TArray<UOpenGolfVegetationPreset*>& Presets, FBatches& Batches, FString& Error)
    {
        return OpenGolfCourseTurf::ScatterSquare(Window, Square, TArray<const UOpenGolfVegetationPreset*>(Presets), Area.GetActorTransform(),
            [&Area](const FVector& World, FVector& Position, FVector& Normal) { return Area.GroundAt(World, Position, Normal); }, Batches, Error);
    }

    UInstancedStaticMeshComponent* NewBlades(AActor& Actor, const UOpenGolfVegetationPreset& Preset, UStaticMesh* Mesh,
        const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, FName Name = NAME_None)
    {
        return OpenGolfCourseTurf::NewBlades(Actor, Preset, Mesh, MaterialRemap, Name, RF_Transactional);
    }

    /**
     * Finishes every static mesh still building, so the course's squares answer the blades' ground traces. A map opened
     * on a cold cache builds its squares' meshes on workers, and a square gets its collision only when the game thread
     * finishes its mesh: a bake holding the game thread would otherwise trace through every square still building.
     */
    void FinishGroundBuilds()
    {
        FStaticMeshCompilingManager::Get().FinishAllCompilation();
    }

    /** Course turf actors of Area's map. */
    TArray<AActor*> CourseTurfActors(const AOpenGolfTerrainArea& Area)
    {
        TArray<AActor*> Actors;
        for (TActorIterator<AActor> It(Area.GetWorld()); It; ++It)
            if (It->ActorHasTag(UOpenGolfTerrainBuilder::CourseTurfTag) && It->GetOwner() == &Area)
                Actors.Add(*It);
        return Actors;
    }

    void DestroyCourseTurf(AOpenGolfTerrainArea& Area, const TArray<AActor*>& Actors)
    {
        Area.Modify();
        for (AActor* Actor : Actors)
        {
            Area.GeneratedActors.Remove(Actor);
            Actor->Modify();
            Actor->Destroy();
        }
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
    FinishGroundBuilds();
    const UOpenGolfTerrainDefinition& Definition = *Area->Definition;
    // How far beyond a square a region can still change its blades.
    const double Margin = UOpenGolfTerrainBuilder::GrassReachM(TArray<const UOpenGolfVegetationPreset*>(Presets));
    const FBox2D Reach = FBox2D(PathM).ExpandBy(RadiusM);
    FBatches Batches;
    int32 Squares = 0;
    const double StartS = FPlatformTime::Seconds();
    for (int32 Y = FMath::FloorToInt(Reach.Min.Y / SquareM); Y <= FMath::FloorToInt(Reach.Max.Y / SquareM); ++Y)
    {
        for (int32 X = FMath::FloorToInt(Reach.Min.X / SquareM); X <= FMath::FloorToInt(Reach.Max.X / SquareM); ++X)
        {
            const FBox2D Box = SquareBox({X, Y});
            if (DistanceToPath(PathM, Box.GetCenter()) > RadiusM + SquareM * 0.5 * UE_SQRT_2)
                continue;
            ++Squares;
            if (!ScatterSquare(*Area, *Definition.MakeWindow(Box, Margin), {X, Y}, Presets, Batches, Error))
                return false;
        }
    }
    UWorld* World = Area->GetWorld();
    TMap<const UOpenGolfVegetationPreset*, int32> Numbers;
    for (auto& [Key, Transforms] : Batches)
    {
        const UOpenGolfVegetationPreset* Preset = Key.Key;
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transactional;
        AActor* Actor = World->SpawnActor<AActor>(Params);
        UInstancedStaticMeshComponent* Blades = NewBlades(*Actor, *Preset, Key.Value, MaterialRemap, TEXT("Blades"));
        Actor->SetRootComponent(Blades);
        Actor->AddInstanceComponent(Blades);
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

bool UOpenGolfTerrainBuilder::PlaceCourseTurf(AOpenGolfTerrainArea* Area, const TArray<UOpenGolfVegetationPreset*>& Presets,
    const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, const FString& Folder, int32& Instances, int32& Actors,
    FString& Error)
{
    using namespace OpenGolfTurfPreviewDetail;
    Instances = 0;
    Actors = 0;
    Error.Reset();
    if (!IsValid(Area) || !Area->Definition || !Area->GetWorld() || Area->GetWorld()->IsGameWorld() || Presets.IsEmpty() ||
        Presets.Contains(nullptr))
    {
        Error = TEXT("Pick an editor terrain area with a definition and presets.");
        return false;
    }
    FinishGroundBuilds();
    const UOpenGolfTerrainDefinition& Definition = *Area->Definition;
    const double Margin = GrassReachM(TArray<const UOpenGolfVegetationPreset*>(Presets));
    // A square with no play surface within the reach of its farthest corner gets no blades, so it needs no scatter.
    const bool bNearPlayOnly = OpenGolfCourseTurf::PlacesNearPlayOnly(TArray<const UOpenGolfVegetationPreset*>(Presets));
    const FIntPoint Low(FMath::FloorToInt(Definition.MinimumM.X / SquareM), FMath::FloorToInt(Definition.MinimumM.Y / SquareM));
    const FIntPoint High(FMath::CeilToInt(Definition.MaximumM.X / SquareM), FMath::CeilToInt(Definition.MaximumM.Y / SquareM));
    const TArray<AActor*> Previous = CourseTurfActors(*Area);
    TArray<AActor*> Placed;
    UWorld* World = Area->GetWorld();
    int32 Squares = 0;
    const double StartS = FPlatformTime::Seconds();
    FScopedSlowTask Task(float(FMath::Max(1, (High.X - Low.X) * (High.Y - Low.Y))), FText::FromString(TEXT("Placing course turf")));
    Task.MakeDialogDelayed(1.0f);
    for (int32 Y = Low.Y; Y < High.Y; ++Y)
    {
        for (int32 X = Low.X; X < High.X; ++X)
        {
            Task.EnterProgressFrame();
            const FBox2D Box = SquareBox({X, Y});
            UOpenGolfTerrainDefinition* Window = Definition.MakeWindow(Box, Margin);
            // Each window copies its regions and elevation; hundreds of them should not wait for the next collection.
            ON_SCOPE_EXIT { Window->MarkAsGarbage(); };
            if (!OpenGolfCourseTurf::SquareMayHaveBlades(*Window, {X, Y}, Margin, bNearPlayOnly))
                continue;
            ++Squares;
            FBatches Batches;
            if (!ScatterSquare(*Area, *Window, {X, Y}, Presets, Batches, Error))
            {
                // A failed run keeps the previous turf.
                DestroyCourseTurf(*Area, Placed);
                Instances = 0;
                return false;
            }
            if (Batches.IsEmpty())
                continue;
            FActorSpawnParameters Params;
            Params.ObjectFlags |= RF_Transactional;
            AActor* Actor = World->SpawnActor<AActor>(Params);
            auto* Root = NewObject<USceneComponent>(Actor, TEXT("Root"), RF_Transactional);
            // Static, as the blades are: a static component can't attach to a movable one.
            Root->SetMobility(EComponentMobility::Static);
            Actor->SetRootComponent(Root);
            Actor->SetActorTransform(Area->GetActorTransform());
            Actor->AddInstanceComponent(Root);
            Root->RegisterComponent();
            // One component per mesh keeps each component's bounds to its square, so whole squares cull.
            for (auto& [Key, Transforms] : Batches)
            {
                UInstancedStaticMeshComponent* Blades = NewBlades(*Actor, *Key.Key, Key.Value, MaterialRemap);
                Blades->SetupAttachment(Root);
                Actor->AddInstanceComponent(Blades);
                Blades->RegisterComponent();
                Blades->AddInstances(Transforms, false, true);
                Instances += Transforms.Num();
            }
            Actor->SetOwner(Area);
            Actor->Tags.Append({AOpenGolfTerrainArea::GeneratedTag, AOpenGolfTerrainArea::VegetationTag, CourseTurfTag});
            // Named after the square, as its ground meshes are (SM_Rough_Tile_0_-10), but without the Tile_ tag that keys
            // the square's ground rebuild.
            Actor->SetActorLabel(TEXT("CourseTurf_") + OpenGolfAssetNames::TileTag({X, Y}));
            Actor->SetFolderPath(FName(*Folder));
            Placed.Add(Actor);
        }
    }
    if (Squares > 0 && Instances == 0)
    {
        // Squares near play that place nothing mean the ground answered no trace: in a map just opened, physics has not
        // run yet. Replacing the turf with nothing would lose it.
        Error = FString::Printf(TEXT("No blade found ground in %d squares near play. Let the map tick a few frames after it "
            "opens, then place again."), Squares);
        return false;
    }
    DestroyCourseTurf(*Area, Previous);
    Area->GeneratedActors.Append(Placed);
    Actors = Placed.Num();
    World->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("Course turf: %d squares, %d instances in %d actors, %.1f s"), Squares, Instances, Actors,
        FPlatformTime::Seconds() - StartS);
    return true;
}

int32 UOpenGolfTerrainBuilder::RemoveCourseTurf(AOpenGolfTerrainArea* Area)
{
    using namespace OpenGolfTurfPreviewDetail;
    if (!IsValid(Area) || !Area->GetWorld())
        return 0;
    const TArray<AActor*> Turf = CourseTurfActors(*Area);
    DestroyCourseTurf(*Area, Turf);
    if (!Turf.IsEmpty())
        Area->GetWorld()->MarkPackageDirty();
    return Turf.Num();
}
