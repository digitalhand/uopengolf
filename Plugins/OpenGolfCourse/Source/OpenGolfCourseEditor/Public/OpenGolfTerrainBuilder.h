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
class UInstancedStaticMeshComponent;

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
     * The meshes go to a folder named by their content (CourseTileKey), and a folder that already holds that content is
     * used as it is, so building a square again unchanged writes no files. Unless bUpdateWaterZone is false the water
     * zone is fitted again afterwards (UpdateWaterZone): a caller building many squares updates it once, at the end.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BuildCourseTile(AOpenGolfTerrainArea* Area, FIntPoint Tile, const FString& OutputFolder, FString& Error,
        bool bUpdateWaterZone = true);

    /**
     * The content key of one course square's ground, which names its folder: 32 upper-case hex digits hashed from its
     * meshes (positions, normals and UVs), their names, materials and physical materials, and the mesh build settings.
     */
    static bool CourseTileKey(const UOpenGolfTerrainDefinition& Definition, FIntPoint Tile, FString& Key, FString& Error);

    /**
     * Fits the level's water zone to its water and gives the ground squares that reach it the water's ground component
     * (AOpenGolfWaterBody::EnsureWaterZone). False without a valid editor area.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool UpdateWaterZone(AOpenGolfTerrainArea* Area);

    /**
     * Builds the land and seabed around a course's squares, MinTile to MaxTile (exclusive, as the squares were built),
     * out to the edge of BackdropFile (an OGE1 grid of the course's surroundings, prepare_course_backdrop.py), and
     * replaces the previous backdrop. Inside the course's own elevation grid the ground follows the definition's heights,
     * meeting the squares' outer edge vertex for vertex, and has collision; beyond it the ground follows BackdropFile,
     * coarser with distance, and has none. Both use the definition's default surface.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BuildBackdrop(AOpenGolfTerrainArea* Area, FIntPoint MinTile, FIntPoint MaxTile, const FString& BackdropFile,
        const FString& OutputFolder, FString& Error);

    /**
     * Writes the level's water beds (AOpenGolfWaterBody::CollectBeds) into Area's terrain definition, so the ground
     * built next is carved under the water, then fills every water body in the level over the ground as carved. True
     * when the beds changed: the definition is then modified, for the caller to save with the rest of its build. The
     * water bodies are modified either way; save the level too.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool SyncWaterBeds(AOpenGolfTerrainArea* Area);

    // Saves new assets first. Existing generated actors are replaced only after a successful build.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BuildTerrain(AOpenGolfTerrainArea* Area, const FString& OutputFolder, bool ReplaceGenerated, FString& Error);

    // Rebuilds only the detailed ground meshes from the current definition, for example after its outlines change.
    // Each generated ground actor keeps its components, material overrides and collision; vegetation, trees,
    // Landscapes and course grass are untouched. Nothing changes unless every surface mesh builds and saves.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool RebuildSurfaceMeshes(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error);

    /**
     * Replaces the detailed ground with one mesh per boundary kind, cut from the definition's BoundaryFaces
     * (OpenGolfTerrainBoundaries.h), so every surface ends exactly on its boundary. Each actor and its component carry the
     * kind's tag (fairway, first_cut, collar, green, bunker_fairway, bunker or rough), the surface's OpenFairway.Surface
     * tag, BoundarySurfaceTag and the surface's physical material. It replaces BuildTerrain's SM_Surface ground and any
     * earlier boundary ground; Landscapes, vegetation and course grass are untouched. Nothing changes unless every mesh
     * builds and saves.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BuildBoundarySurfaces(AOpenGolfTerrainArea* Area, const FString& OutputFolder, FString& Error);

    /**
     * After a course grass bake, before saving: every baked tile of a preset with a BoundaryKind gets its kind's edge as
     * lines in per-instance custom data (OpenGolfTerrainBoundaries::TileEdgeData), which the blade material folds the
     * blades past; a tile that misses its kind is removed. RiseM is how far in from the line the rough rises. Count is
     * the number of tiles given lines.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool ApplyBoundaryGrassEdges(AOpenGolfTerrainArea* Area, float RiseM, int32& Count, FString& Error);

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

    /**
     * Places baked course grass again where boundaries changed and leaves every other tile as it is. ChangedM holds boxes
     * in terrain metres around what changed; each is grown by GrassReachM and covers some of the definition's 64 m
     * squares (UOpenGolfTerrainDefinition::SquareM). In those squares every tile is removed and placed afresh from the
     * current faces and regions, with its edge data (RiseM as for ApplyBoundaryGrassEdges). Tiled presets place exactly
     * the tiles a full rebuild would. Needs course grass baked with GrassJobTag from the area's current presets and no
     * boundary strip preset, and the squares must stay under MaxPatchShare of the detailed area. Otherwise it changes
     * nothing and returns false, and the Output Log says why: rebuild all course grass instead.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool PatchCourseGrass(AOpenGolfTerrainArea* Area, const TArray<FBox2D>& ChangedM, float RiseM, int32& Squares, int32& Count, FString& Error);

    /** The largest share of the detailed area's squares PatchCourseGrass places again; a bigger change is a full rebuild. */
    static constexpr double MaxPatchShare = 0.4;

    /** How far past a changed outline course grass can change: the widest distance band or taper of Presets, plus a tile. */
    static double GrassReachM(const TArray<const UOpenGolfVegetationPreset*>& Presets);

    /** A grass component set up as the vegetation bake sets one: no collision or shadows, wind, cull distances, BladeMaterial. */
    static void ConfigureGrassComponent(UInstancedStaticMeshComponent& Component, const UOpenGolfVegetationPreset& Preset, UStaticMesh* Mesh);

    // Call after PCG finishes. Baked actors load in packaged play without running PCG.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool BakeVegetation(AOpenGolfTerrainArea* Area, FString& Error);

    // Replaces the hidden canopy volumes of every baked tree that uses TreeMesh with CanopyMesh (one convex hull in
    // simple collision) at each tree's transform. Trees, colliders and other vegetation are untouched. Count is the
    // number of volumes placed; on failure the existing canopy is kept and the error is logged.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool RebuildTreeCanopy(AOpenGolfTerrainArea* Area, UStaticMesh* TreeMesh, UStaticMesh* CanopyMesh, int32& Count, FString& Error);

    /**
     * A one-hole review of turf blades on a course built in squares (PlaceCourseTurf bakes the whole course):
     * scatters each preset per 64 m square within RadiusM of PathM (terrain metres, such as a hole's tees, aim points
     * and cup), on region-culled windows, grounds every blade on the built squares, and spawns one instanced actor per
     * preset mesh in Folder with MaterialRemap applied. Earlier preview actors are removed first. Instances is the
     * number placed.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool PlaceTurfPreview(AOpenGolfTerrainArea* Area, const TArray<UOpenGolfVegetationPreset*>& Presets,
        const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, const TArray<FVector2D>& PathM, float RadiusM,
        const FString& Folder, int32& Instances, FString& Error);

    /** Removes the turf preview actors from the area's map; returns how many. */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static int32 RemoveTurfPreview(AOpenGolfTerrainArea* Area);

    /** Tag of the actors PlaceCourseTurf bakes. */
    static const FName CourseTurfTag;

    /**
     * Bakes turf blades over a whole course built in squares, as Training's are baked: scatters each preset on every
     * 64 m square of the definition's bounds that has play within reach (a square no preset can reach is skipped),
     * on region-culled windows, and grounds every blade on the built squares. Each square with blades becomes one
     * actor with an instanced component per preset mesh, with MaterialRemap applied, labelled CourseTurf_Tile_<x>_<y>
     * in Folder. The actors are owned by the area, listed in its GeneratedActors and tagged VegetationTag, so the
     * range's 3D grass switch hides them, and tagged CourseTurfTag. Earlier course turf is replaced only after every
     * square succeeds; a failed run keeps it. A run whose blades find no ground fails too: traces answer only once the
     * map has ticked after opening. Instances and Actors are the numbers placed.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool PlaceCourseTurf(AOpenGolfTerrainArea* Area, const TArray<UOpenGolfVegetationPreset*>& Presets,
        const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, const FString& Folder, int32& Instances, int32& Actors,
        FString& Error);

    /** Removes the area's course turf (PlaceCourseTurf) from its map and its GeneratedActors; returns how many actors. */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static int32 RemoveCourseTurf(AOpenGolfTerrainArea* Area);

    // An empty ground-cover actor owned by the area, for components placed by scripts (for example
    // understory). It is tagged and registered like baked vegetation, so the grass switch hides it
    // and the next vegetation rebuild removes it. Returns null, with a logged error, on failure.
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static AActor* AddVegetationHost(AOpenGolfTerrainArea* Area, const FString& Label);

    /**
     * Sets the view the editor opens the area's map at: StartViewBackM behind Tee and StartViewRiseM above the ground,
     * looking down the line to Aim. Tee and Aim are world positions; their heights are ignored. The editor opens a map
     * at the user's own last view of it when it has one (EditorPerProjectUserSettings), so that is replaced too, and so
     * are the cameras of the level viewports showing the map. Save the map afterwards.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Terrain")
    static bool SetStartView(AOpenGolfTerrainArea* Area, FVector Tee, FVector Aim, FString& Error);

    static constexpr double StartViewBackM = 25;
    static constexpr double StartViewRiseM = 12;
};
