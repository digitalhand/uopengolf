// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "OpenGolfTerrainBuilder.generated.h"

class AOpenGolfTerrainArea;
class UStaticMesh;
class UOpenGolfTerrainDefinition;
class UMaterialInterface;
class UOpenGolfVegetationPreset;

UCLASS()
class OPENGOLFCOURSEEDITOR_API UOpenGolfTerrainBuilder : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool ImportElevation(UOpenGolfTerrainDefinition* Definition, const FString& Filename, FString& Error);

    /**
     * Builds one 64 m square of an imported course (see OpenGolfTerrainTiles.h) and replaces that square's ground.
     * Surface edges follow the region outlines; each region uses its own SpacingM and open ground the DetailSpacingM.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BuildCourseTile(AOpenGolfTerrainArea* Area, FIntPoint Tile, const FString& OutputFolder, FString& Error);

    /** A flat, collision-free water surface over a lake outline, at the lake's ground height plus 5 cm. Name keys a rebuild. */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BuildWaterSurface(AOpenGolfTerrainArea* Area, const TArray<FVector2D>& OutlineM, UMaterialInterface* Material,
        const FString& OutputFolder, const FString& Name, FString& Error);

    // Saves new assets first. Existing generated actors are replaced only after a successful build.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BuildTerrain(AOpenGolfTerrainArea* Area, const FString& OutputFolder, bool ReplaceGenerated, FString& Error);

    // Rebuilds only the detailed ground meshes from the current definition, for example after its outlines change.
    // Each generated ground actor keeps its components, material overrides and collision; vegetation, trees,
    // Landscapes and course grass are untouched. Nothing changes unless every surface mesh builds and saves.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool RebuildSurfaceMeshes(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error);

    // The surface index BuildTerrain gave a generated ground actor's mesh (SM_Surface_<index>), or INDEX_NONE.
    static int32 SurfaceMeshIndex(const AActor& Actor);

    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool StartVegetation(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error);

    // Removes only this area's vegetation, trees and trunk colliders, then starts vegetation again.
    // Terrain, tee, targets and the course grass layer are untouched. Bake afterwards as usual.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool RebuildVegetation(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error);

    // True for a generated actor that RebuildVegetation removes and places again. Course grass is
    // excluded: only RebuildCourseGrass places it.
    static bool IsReplacedByVegetationRebuild(const AActor& Actor);

    // Places the area's course grass layer (CourseGrassPresets plus boundary strips) through PCG. Other vegetation is kept.
    // BakeVegetation then replaces only the previous course grass layer; a failed or empty run keeps it.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool RebuildCourseGrass(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error);

    // Call after PCG finishes. Baked actors load in packaged play without running PCG.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BakeVegetation(AOpenGolfTerrainArea* Area, FString& Error);

    // Replaces the hidden canopy volumes of every baked tree that uses TreeMesh with CanopyMesh (one convex hull in
    // simple collision) at each tree's transform. Trees, colliders and other vegetation are untouched. Count is the
    // number of volumes placed; on failure the existing canopy is kept and the error is logged.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool RebuildTreeCanopy(AOpenGolfTerrainArea* Area, UStaticMesh* TreeMesh, UStaticMesh* CanopyMesh, int32& Count, FString& Error);

    /**
     * A look at turf blades on a course built in squares, until runtime placement lands: scatters each preset per 64 m
     * square within RadiusM of PathM (terrain metres, such as a hole's tees, aim points and cup), on region-culled
     * windows, grounds every blade on the built squares, and spawns one instanced actor per preset mesh in Folder with
     * MaterialRemap applied. Earlier preview actors are removed first. Instances is the number placed.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool PlaceTurfPreview(AOpenGolfTerrainArea* Area, const TArray<UOpenGolfVegetationPreset*>& Presets,
        const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, const TArray<FVector2D>& PathM, float RadiusM,
        const FString& Folder, int32& Instances, FString& Error);

    /** Removes the turf preview actors from the area's map; returns how many. */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static int32 RemoveTurfPreview(AOpenGolfTerrainArea* Area);

    // An empty ground-cover actor owned by the area, for components placed by scripts (for example
    // understory). It is tagged and registered like baked vegetation, so the grass switch hides it
    // and the next vegetation rebuild removes it. Returns null, with a logged error, on failure.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static AActor* AddVegetationHost(AOpenGolfTerrainArea* Area, const FString& Label);
};
