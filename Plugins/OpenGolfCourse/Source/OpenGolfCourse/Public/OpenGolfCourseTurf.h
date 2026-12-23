// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "OpenGolfTerrain.h"

class AActor;
class AOpenGolfTerrainArea;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Turf blades over a course built in 64 m squares. The editor's bake (UOpenGolfTerrainBuilder::PlaceCourseTurf) and
 * play (UOpenGolfTurfStreamer) place them the same way: each square is scattered on its own terrain window
 * (UOpenGolfTerrainDefinition::MakeWindow) and every blade is grounded on the built squares.
 */
namespace OpenGolfCourseTurf
{
    constexpr double SquareM = UOpenGolfTerrainDefinition::SquareM;

    using FBatchKey = TPair<const UOpenGolfVegetationPreset*, UStaticMesh*>;
    /** Blade transforms in world space, by the preset and mesh that place them. */
    using FBatches = TMap<FBatchKey, TArray<FTransform>>;

    /** Finds the ground under a world position, as a downward trace would: its position and normal, in world space. */
    using FGroundAtWorld = TFunctionRef<bool(const FVector& WorldPosition, FVector& GroundPosition, FVector& GroundNormal)>;

    /** The square's bounds in terrain metres. */
    OPENGOLFCOURSE_API FBox2D SquareBox(FIntPoint Square);

    /** How far past a square (or a changed outline) its blades can change: the widest distance band or taper of Presets, plus a tile. */
    OPENGOLFCOURSE_API double GrassReachM(TConstArrayView<const UOpenGolfVegetationPreset*> Presets);

    /** True when no preset can place blades far from play: each places on a play surface or within a rough's band. */
    OPENGOLFCOURSE_API bool PlacesNearPlayOnly(TConstArrayView<const UOpenGolfVegetationPreset*> Presets);

    /**
     * False when a square cannot get blades: every preset places near play only and no play surface, and no mapped rough
     * (bFillPlayBand), comes within ReachM of the square's farthest corner. Window is the square's window.
     */
    OPENGOLFCOURSE_API bool SquareMayHaveBlades(const UOpenGolfTerrainDefinition& Window, FIntPoint Square, double ReachM, bool bNearPlayOnly);

    /**
     * Scatters every preset on one square into Batches, each blade grounded by Ground. Window is the definition cut down
     * to the square's neighbourhood (MakeWindow), so each cell tests a few regions; Terrain is the terrain area's
     * transform. Reads only Window, the presets and what Ground reads, so it may run off the game thread while they stay
     * unchanged and loaded.
     */
    OPENGOLFCOURSE_API bool ScatterSquare(const UOpenGolfTerrainDefinition& Window, FIntPoint Square,
        TConstArrayView<const UOpenGolfVegetationPreset*> Presets, const FTransform& Terrain, FGroundAtWorld Ground,
        FBatches& Batches, FString& Error);

    /** A grass component set up as the vegetation bake sets one: no collision or shadows, wind, cull distances, BladeMaterial. */
    OPENGOLFCOURSE_API void ConfigureGrassComponent(UInstancedStaticMeshComponent& Component, const UOpenGolfVegetationPreset& Preset, UStaticMesh* Mesh);

    /**
     * A new grass component of Mesh's blades on Actor (ConfigureGrassComponent), not yet registered. Each slot's material,
     * the preset's blade material or else the mesh's own, is swapped for its entry in MaterialRemap.
     */
    OPENGOLFCOURSE_API UInstancedStaticMeshComponent* NewBlades(AActor& Actor, const UOpenGolfVegetationPreset& Preset, UStaticMesh* Mesh,
        const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, FName Name = NAME_None, EObjectFlags Flags = RF_NoFlags);

    /**
     * The ground the blades stand on, read from the collision triangles of the built squares' meshes. It answers as a
     * downward trace onto those meshes does, without tracing, so blades can be grounded off the game thread: the same
     * height, and the same face's normal, except where faces meet at the point, where a trace may take either and this
     * takes the one listed last. Add runs on the game thread. Finish, which reads the triangles, may run on any thread,
     * and GroundAt on any after it.
     */
    class OPENGOLFCOURSE_API FGroundMesh
    {
    public:
        /** Takes the collision triangles of Component whose plan bounds reach into WorldBox (world cm); Finish reads them. */
        void Add(const UStaticMeshComponent& Component, const FBox2D& WorldBox);
        /** Reads the triangles Add took and indexes them; call once, after the last Add. */
        void Finish();
        /** The highest ground under WorldPosition and its upward normal, as a downward trace finds them; false where there is none. */
        bool GroundAt(const FVector& WorldPosition, FVector& Position, FVector& Normal) const;
        int32 NumTriangles() const { return Triangles.Num(); }

    private:
        /** What Add took: each reads one mesh's triangles into Triangles. */
        TArray<TFunction<void(FGroundMesh&)>> Pending;
        struct FTriangle
        {
            FVector A, B, C;
            FVector Normal;
            FBox2D Bounds;
        };
        TArray<FTriangle> Triangles;
        FBox2D Bounds = FBox2D(ForceInit);
        FIntPoint Cells = FIntPoint::ZeroValue;
        /** Triangles by grid cell: CellItems[CellStart[Cell] .. CellStart[Cell + 1]). */
        TArray<int32> CellStart, CellItems;
        static constexpr double CellCm = 100.0;
    };

    /** The area's ground meshes by square: the components of its generated static mesh actors tagged Tile_<x>_<y>. */
    using FGroundSquares = TMap<FIntPoint, TArray<const UStaticMeshComponent*>>;
    OPENGOLFCOURSE_API FGroundSquares GroundSquares(const AOpenGolfTerrainArea& Area);

    /** The plan box (world cm) of Square, on a terrain standing at Terrain, grown by MarginCm. */
    OPENGOLFCOURSE_API FBox2D WorldBox(const FTransform& Terrain, FIntPoint Square, double MarginCm);

    /**
     * Adds to Ground the collision triangles of Square's ground meshes and its eight neighbours' that reach within a
     * metre of it: all a blade of the square can stand on. Game thread; then Finish Ground.
     */
    OPENGOLFCOURSE_API void AddSquareGround(FGroundMesh& Ground, const FGroundSquares& Squares, const FTransform& Terrain, FIntPoint Square);
} // namespace OpenGolfCourseTurf
