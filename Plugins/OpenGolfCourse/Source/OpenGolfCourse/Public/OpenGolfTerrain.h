// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameFramework/Actor.h"
#include "OpenFairwayTypes.h"
#include "OpenGolfTerrain.generated.h"

class UMaterialInterface;
class UStaticMesh;

UENUM(BlueprintType)
enum class EOpenGolfVegetationKind : uint8
{
    /** Grass and low plants: tilted to the slope, no shadows, no collision. */
    GroundCover,
    /** Upright trees that cast shadows. Each gets a hidden trunk collider that the ball deflects off. */
    Tree
};

UENUM(BlueprintType)
enum class EOpenGolfPlacementPattern : uint8
{
    JitteredGrid,
    RandomSeparated,
    /** Seamless square tiles on a grid aligned to the terrain, halved near play edges and on curved ground. */
    Tiled
};

/** One footprint size of a tiled preset, with the meshes that fill exactly that square. */
USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfGrassTile
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vegetation", meta = (ClampMin = "0.05", Units = "m"))
    float SizeM = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vegetation")
    TArray<TObjectPtr<UStaticMesh>> Meshes;
};

UCLASS(BlueprintType)
class OPENGOLFCOURSE_API UOpenGolfSurfacePreset : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
    EOpenFairwaySurface Surface = EOpenFairwaySurface::Rough;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
    TObjectPtr<UMaterialInterface> Material;

    /**
     * Vegetation keeps off regions of this preset as it keeps off the level tee box, whatever surface they play as:
     * a course's tee pads play as fairway but stay finely cut, without blades.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
    bool bKeepVegetationOff = false;
};

UCLASS(BlueprintType)
class OPENGOLFCOURSE_API UOpenGolfVegetationPreset : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation")
    TArray<TObjectPtr<UStaticMesh>> Meshes;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation")
    EOpenGolfVegetationKind Kind = EOpenGolfVegetationKind::GroundCover;

    /** Optional wood-only mesh, placed at the visible tree's exact transform. Otherwise uses a cylinder. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tree", meta = (EditCondition = "Kind == EOpenGolfVegetationKind::Tree"))
    TObjectPtr<UStaticMesh> TreeCollisionMesh;

    /**
     * Optional foliage volume (one convex hull in simple collision), placed at the visible tree's exact transform.
     * Balls fly through it but are slowed and turned slightly; see AOpenFairwayBall::GetCanopyTag.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tree", meta = (EditCondition = "Kind == EOpenGolfVegetationKind::Tree"))
    TObjectPtr<UStaticMesh> TreeCanopyMesh;

    /** Trunk collider radius at instance scale 1. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tree", meta = (ClampMin = "0.05", Units = "m", EditCondition = "Kind == EOpenGolfVegetationKind::Tree"))
    float TrunkColliderRadiusM = 0.25f;

    /** Trunk collider height above the ground at instance scale 1. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tree", meta = (ClampMin = "0.5", Units = "m", EditCondition = "Kind == EOpenGolfVegetationKind::Tree"))
    float TrunkColliderHeightM = 7.0f;

    /** Closest placement to fairway, fringe, green or sand outlines. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "0", Units = "m"))
    float MinimumDistanceFromPlayM = 0;

    /** Limit distance bands to one surface type, such as fairway for its first cut. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation")
    bool bUseDistanceSurface = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (EditCondition = "bUseDistanceSurface"))
    EOpenFairwaySurface DistanceSurface = EOpenFairwaySurface::Fairway;

    /** Keep tall rough outside the maintained fairway band. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "0", Units = "m"))
    float FairwayClearanceM = 0;

    /** Farthest placement from fairway, fringe, green or sand outlines; 0 has no limit. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "0", Units = "m"))
    float MaximumDistanceFromPlayM = 0;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation")
    EOpenFairwaySurface Surface = EOpenFairwaySurface::Rough;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "0.1", Units = "m"))
    float SpacingM = 2.0f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation")
    EOpenGolfPlacementPattern PlacementPattern = EOpenGolfPlacementPattern::JitteredGrid;

    /** Random placement keeps this distance between plants within the same preset or area. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "0.1", Units = "m", EditCondition = "PlacementPattern == EOpenGolfPlacementPattern::RandomSeparated"))
    float MinimumSeparationM = 1;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation")
    FVector2D ScaleRange = FVector2D(0.8, 1.3);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "0", ClampMax = "60", Units = "deg"))
    float MaximumSlopeDeg = 30;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "0", Units = "m"))
    float BoundaryClearanceM = 0.5f;

    /** Ground cover fades out from 75% of this distance. Trees are never culled, so they always match their colliders. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation", meta = (ClampMin = "1", Units = "m"))
    float CullDistanceM = 100;

    /**
     * Evaluate the meshes' World Position Offset, so wind-enabled materials move (see vegetation_wind.py).
     * How a plant moves belongs to its material; this only lets the placed instances run it.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Wind")
    bool bWindMotion = false;

    /** Beyond this the instances hold still, which keeps distant shadows cached; 0 never stops. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Wind", meta = (ClampMin = "0", Units = "m", EditCondition = "bWindMotion"))
    float WindMotionDisableDistanceM = 150;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation")
    int32 Seed = 1731;

    /** Tiled pattern: largest first, each half the size of the one before (for example 1, 0.5, 0.25 m). */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles", meta = (EditCondition = "PlacementPattern == EOpenGolfPlacementPattern::Tiled"))
    TArray<FOpenGolfGrassTile> Tiles;

    /** A tile is halved when the ground normal across it turns more than this, so tiles hug curved ground. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles", meta = (ClampMin = "0", ClampMax = "45", Units = "deg", EditCondition = "PlacementPattern == EOpenGolfPlacementPattern::Tiled"))
    float MaximumTileTiltDeg = 6;

    /** Tiles sit this far into the ground so their edges never float on uneven ground. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles", meta = (ClampMin = "0", ClampMax = "0.2", Units = "m", EditCondition = "PlacementPattern == EOpenGolfPlacementPattern::Tiled"))
    float TileSinkM = 0.02f;

    /**
     * For blades whose material trims them along the course field (UseBladeMowing): a smallest tile centred on one of
     * EdgeOverlapSurfaces is kept when its footprint, grown by this distance, reaches the preset's surface. The material
     * then draws each edge instead of the tile grid. Needs a zero BoundaryClearanceM. Zero keeps the centre test.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles", meta = (ClampMin = "0", ClampMax = "0.25", Units = "m", EditCondition = "PlacementPattern == EOpenGolfPlacementPattern::Tiled"))
    float EdgeOverlapM = 0;

    /** The surfaces edge tiles may cross onto: only those the blade material lays this preset's blades flat on. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles", meta = (EditCondition = "EdgeOverlapM > 0"))
    TArray<EOpenFairwaySurface> EdgeOverlapSurfaces;

    /** Distance over which rough tiles rise to full height beside fairways and tees. Zero keeps full height. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles", meta = (ClampMin = "0", Units = "m", EditCondition = "PlacementPattern == EOpenGolfPlacementPattern::Tiled"))
    float RoughEdgeTaperM = 0;

    /** Width of the short visual band outside the fairway. The band stops one metre from the green fringe. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles", meta = (ClampMin = "0", ClampMax = "2", Units = "m"))
    float VisualFairwayCollarWidthM = 0;

    /** Place short tiles inside the fairway collar. Long rough stays outside the same band. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Tiles")
    bool bFillVisualFairwayCollar = false;

    /** Boundary grass: strip footprint, X along the play edge and Y into the rough. Its inner edge sits at BoundaryClearanceM. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Boundary", meta = (Units = "m"))
    FVector2D EdgeStripSizeM = FVector2D(1, 0.25);

    /**
     * A boundary kind (FOpenGolfBoundaryFace::Kind, such as first_cut or rough). On a terrain with boundary faces the
     * preset grows on that kind's faces instead of on Surface, and its tiles are judged against the faces' edges:
     * with EdgeOverlapM, an edge tile reaches across the line, which the blade material then draws (ApplyBoundaryGrassEdges);
     * without, a tile stays wholly inside. The distance band still applies. None keeps surface placement.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Boundary")
    FName BoundaryKind;

    /**
     * Optional material for every slot of the placed meshes, in place of the meshes' own: a course's instance of the
     * same blades that folds them along its boundary lines. None keeps the meshes' materials.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vegetation|Boundary")
    TObjectPtr<UMaterialInterface> BladeMaterial;
};

USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfTerrainMound
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contour", meta = (Units = "m"))
    FVector2D CenterM = FVector2D::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contour", meta = (Units = "m"))
    FVector2D RadiusM = FVector2D(20, 20);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Contour", meta = (Units = "m"))
    float HeightM = 1;
};

USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfTerrainRegion
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Region")
    FName Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Region")
    TObjectPtr<UOpenGolfSurfacePreset> Surface;
    // Closed outline in terrain-local meters. Later regions take precedence.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Region")
    TArray<FVector2D> OutlineM;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Region", meta = (ClampMin = "0.1", Units = "m"))
    float SpacingM = 1;
};

USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfVegetationArea
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vegetation")
    FName Name;
    // Closed outline in terrain-local meters, anywhere inside the Landscape bounds.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vegetation")
    TArray<FVector2D> OutlineM;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Vegetation")
    TObjectPtr<UOpenGolfVegetationPreset> Preset;
};

/** One closed loop of a boundary face, in terrain-local metres. */
USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfBoundaryLoop
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boundary")
    TArray<FVector2D> PointsM;
};

/**
 * One piece of ground of a single boundary kind, drawn from editable boundary splines. Faces never overlap and together
 * cover the detailed area; two faces that meet share the same points along their edge, so their ground meshes meet
 * exactly. BuildBoundarySurfaces makes one ground mesh per kind from them.
 */
USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfBoundaryFace
{
    GENERATED_BODY()
    /** fairway, first_cut, collar, green, bunker_fairway, bunker or rough: the tag its ground and grass carry. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boundary")
    FName Kind;
    /** Ground material and physical surface. Every face of one kind uses the same preset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boundary")
    TObjectPtr<UOpenGolfSurfacePreset> Surface;
    /** The outer edge first, then any holes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Boundary")
    TArray<FOpenGolfBoundaryLoop> Loops;
};

/**
 * A lake bed carved into the ground under a water body (AOpenGolfWaterBody), in terrain metres. Inside the water's edge
 * the ground eases from its own height at the edge down to DepthM below the surface, reached BankWidthM in; outside the
 * edge nothing changes, so the banks (and the level fitted to them) stay as they were.
 */
USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfWaterBed
{
    GENERATED_BODY()
    /** The water's edge. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
    TArray<FVector2D> OutlineM;
    /** Height of the water surface. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (Units = "m"))
    double LevelM = 0.0;
    /** Depth of the bed below the surface, away from the banks. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double DepthM = 1.5;
    /** Width of the bank, from the water's edge to the full depth: steepest at the edge, level where it meets the bed. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double BankWidthM = 4.0;
    /** The outline's plan bounds, for a quick miss; UpdateBounds fills it. */
    UPROPERTY()
    FBox2D BoundsM = FBox2D(ForceInit);

    void UpdateBounds();
    /** Ground at PointM, whose height without the bed is Ground, with the bed carved into it. */
    double Carve(FVector2D PointM, double Ground) const;
    /** Signed distance from the water's edge: negative inside. */
    double SignedDistance(FVector2D PointM) const;
};

/** One scattered vegetation instance: world transform and a seed for mesh selection. */
struct FOpenGolfScatterPoint
{
    FTransform Transform;
    int32 Seed = 0;
    /** Index into the preset's Tiles for tiled placement; otherwise none, and the preset's Meshes apply. */
    int32 Tile = INDEX_NONE;
};

UCLASS(BlueprintType)
class OPENGOLFCOURSE_API UOpenGolfTerrainDefinition : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (Units = "m"))
    FVector2D MinimumM = FVector2D(-1260, -1134);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (Units = "m"))
    FVector2D MaximumM = FVector2D(1260, 1134);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (Units = "m"))
    FVector2D DetailMinimumM = FVector2D(-252, -126);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (Units = "m"))
    FVector2D DetailMaximumM = FVector2D(504, 126);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (ClampMin = "0.25", Units = "m"))
    float LandscapeSpacingM = 4;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (ClampMin = "0.25", Units = "m"))
    float DetailSpacingM = 3;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain")
    TObjectPtr<UOpenGolfSurfacePreset> DefaultSurface;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain")
    TArray<FOpenGolfTerrainRegion> Regions;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain")
    TArray<FOpenGolfTerrainMound> Mounds;
    /**
     * Lake beds carved into the ground, one per water body in the level (AOpenGolfWaterBody::CollectBeds); the builders
     * write them before building ground. Vegetation keeps off them.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Terrain|Water")
    TArray<FOpenGolfWaterBed> WaterBeds;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (Units = "m"))
    FVector2D LevelTeeCenterM = FVector2D::ZeroVector;
    /** Half the tee box's sides in terrain axes: the ground is level across it and grass keeps off it. Zero disables both. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain", meta = (ClampMin = "0", Units = "m"))
    FVector2D LevelTeeHalfSizeM = FVector2D(2.5, 2.5);
    // Scattered across the detailed area.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain")
    TArray<TObjectPtr<UOpenGolfVegetationPreset>> Vegetation;
    // Scattered inside their own outlines, which may extend onto the Landscape.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain")
    TArray<FOpenGolfVegetationArea> VegetationAreas;
    /**
     * Ground cut along editable boundaries (Training's spline boundaries): one mesh per kind, with exact shared edges.
     * Empty for terrain built from Regions alone. Regions still answer SurfaceAt and paint the course field's gradients.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain|Boundaries")
    TArray<FOpenGolfBoundaryFace> BoundaryFaces;
    /**
     * The boundary actors' state BoundaryFaces were drawn from (AOpenGolfSurfaceBoundary::StateFingerprint). Set with
     * AOpenGolfTerrainArea::StampBoundaryState.
     */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Terrain|Boundaries", AdvancedDisplay)
    FString BoundaryStateFingerprint;

    /** Highest number of instances one preset or area may place. */
    static constexpr int32 MaxScatterPoints = 100000;

    /** Ground lookup for scattering: terrain-local meters in, world ground position and normal out. */
    using FGroundQuery = TFunctionRef<bool(FVector2D PointM, FVector& GroundPosition, FVector& GroundNormal)>;

    /**
     * Seeded grid, separated random or tiled placement over AreaOutlineM (or the detailed area when null),
     * filtered by surface, tee, boundary clearance, distance from play and slope. Trees stand upright; ground
     * cover follows the ground normal.
     */
    bool Scatter(const UOpenGolfVegetationPreset& Preset, const TArray<FVector2D>* AreaOutlineM, FGroundQuery Ground,
        TArray<FOpenGolfScatterPoint>& OutPoints, FString& Error, double TerrainYawDeg = 0, const TSet<FIntPoint>* Squares = nullptr) const;

    /** Grid squares (OpenGolfTerrainTiles::TileM wide) a tiled preset can be placed again in, one at a time. */
    static constexpr double SquareM = 64.0;
    static FIntPoint SquareAt(FVector2D PointM);

    /**
     * A continuous row of edge strips along the rough side of every play outline (fairway, fringe, green, tee, sand),
     * turned to follow the edge with local +Y towards play. Strips overlap slightly so bends leave no gap.
     */
    bool ScatterBoundary(const UOpenGolfVegetationPreset& Preset, FGroundQuery Ground, TArray<FOpenGolfScatterPoint>& OutPoints,
        FString& Error, double TerrainYawDeg = 0) const;

    /** First sample, at the southwest corner in terrain-local metres. */
    UPROPERTY(EditAnywhere, Category = "Elevation")
    FVector2D ElevationOriginM = FVector2D::ZeroVector;

    UPROPERTY(EditAnywhere, Category = "Elevation")
    FIntPoint ElevationSize = FIntPoint::ZeroValue;

    UPROPERTY(EditAnywhere, Category = "Elevation")
    float ElevationSpacingM = 1.0f;

    /** Rows run west to east, starting at the south edge. Heights are relative to the course datum. */
    UPROPERTY()
    TArray<float> ElevationM;

    /** The whole definition, as BuildTerrain needs it: bounds, Landscape alignment, sample budgets, regions and elevation. */
    bool Validate(FString& Error) const;
    /**
     * The elevation grid alone: its size, finite samples and coverage of the terrain bounds. Imported courses build in
     * squares (BuildCourseTile), so the single detailed area's alignment and sample budget do not apply to them.
     */
    bool ValidateElevation(FString& Error) const;
    double HeightAt(FVector2D PointM) const;
    FVector NormalAt(FVector2D PointM) const;
    UOpenGolfSurfacePreset* SurfaceAt(FVector2D PointM) const;
    /** Distance to the nearest region that is not rough; infinite when there is none. */
    double DistanceFromPlay(FVector2D PointM) const;
    /** Signed distance from the tee box: negative inside, infinite without one. */
    double TeeBoxDistance(FVector2D PointM) const;
    /**
     * Signed distance from the ground vegetation keeps off: the tee box, the regions whose preset sets
     * bKeepVegetationOff, and the water beds. Negative inside, infinite without any.
     */
    double KeepOutDistance(FVector2D PointM) const;
    /** Signed distance from the nearest water bed's edge: negative inside, infinite without any. */
    double WaterDistance(FVector2D PointM) const;
    UFUNCTION(BlueprintPure, Category = "Terrain")
    double DistanceFromSurface(FVector2D PointM, EOpenFairwaySurface Surface) const;
    static bool Contains(const TArray<FVector2D>& Outline, FVector2D Point);
    static double DistanceToOutline(const TArray<FVector2D>& Outline, FVector2D Point);
    /** 0 when Point is inside Outline or on its edge, else its distance to the edge: Contains and DistanceToOutline in one pass. */
    static double DistanceFromOutline(const TArray<FVector2D>& Outline, FVector2D Point);
    /**
     * A transient copy for scattering inside AreaM (terrain metres): the regions whose bounds come within MarginM of it,
     * in their order, and the elevation grid cut to the area and margin. Surface, height and distance queries inside
     * the area match this definition's, up to MarginM for distances, but scan only nearby regions. Game thread only.
     */
    UOpenGolfTerrainDefinition* MakeWindow(const FBox2D& AreaM, double MarginM, UObject* Outer = nullptr) const;

private:
    /**
     * Tiled placement, after Scatter has validated the preset: every grid cell whose whole footprint lies on the
     * preset's surface and BoundaryClearanceM from every region edge and the tee gets one tile. Other cells are halved
     * down to the smallest tile, which needs only its centre to pass, or with EdgeOverlapM, a corner of its grown
     * footprint on the surface. Cells on curved ground are halved too. The
     * distance band is judged at cell centres, so its outer edge stays soft. Yaw turns in 90 degree steps.
     */
    bool ScatterTiles(const UOpenGolfVegetationPreset& Preset, const TArray<FVector2D>* AreaOutlineM, FGroundQuery Ground,
        TArray<FOpenGolfScatterPoint>& OutPoints, FString& Error, double TerrainYawDeg, const TSet<FIntPoint>* Squares) const;
};

UCLASS(BlueprintType)
class OPENGOLFCOURSE_API AOpenGolfTerrainArea : public AActor
{
    GENERATED_BODY()
public:
    AOpenGolfTerrainArea();

    /** Every actor a build creates. */
    static const FName GeneratedTag;
    /** Baked ground cover, hidden by the range's 3D grass switch. */
    static const FName VegetationTag;
    /** Baked tree meshes. */
    static const FName TreesTag;
    /** Hidden trunk colliders, one per tree, also tagged as ball obstacles. */
    static const FName TreeCollidersTag;
    /** Hidden canopy volumes, one per tree, tagged as ball canopy; they overlap and never block. */
    static const FName TreeCanopyTag;
    /** Ground built from boundary faces (BuildBoundarySurfaces), one actor per kind. */
    static const FName BoundarySurfaceTag;
    /** Tag of baked course grass placed for a boundary kind: OpenGolf.BoundaryGrass.first_cut. */
    static FName BoundaryGrassTag(FName Kind);
    /** The kind a BoundaryGrassTag names, or NAME_None. */
    static FName BoundaryGrassKind(const AActor& Actor);
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain")
    TObjectPtr<UOpenGolfTerrainDefinition> Definition;
    /** Course grass layer: ground-cover presets (for example dense tiles near play, sparse beyond), rebuilt on their own. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain|Course grass")
    TArray<TObjectPtr<UOpenGolfVegetationPreset>> CourseGrassPresets;
    /** Course grass layer: edge strips along every play outline. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain|Course grass")
    TObjectPtr<UOpenGolfVegetationPreset> BoundaryGrassPreset;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Terrain")
    TArray<TObjectPtr<AActor>> GeneratedActors;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Terrain")
    FGuid GenerationId;
    /** The boundary actors' state the generated turf was drawn from; the definition keeps the same value. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Terrain|Boundaries", AdvancedDisplay)
    FString BoundaryStateFingerprint;
    /**
     * Records State (AOpenGolfSurfaceBoundary::StateFingerprint) as the boundary state the turf was just drawn from, on
     * this area and on its definition. The fingerprints show in the Details panel but can't be edited there.
     */
    UFUNCTION(BlueprintCallable, Category = "Terrain|Boundaries")
    void StampBoundaryState(const FString& State);
    /** Starts every GrassJobTag. */
    static const TCHAR* GrassJobPrefix;
    /** Tag of baked course grass from one preset and tile size: OpenGolf.GrassJob.<preset path>#<tile>; tile -1 untiled. */
    static FName GrassJobTag(const UOpenGolfVegetationPreset& Preset, int32 Tile);
    /** The preset path and tile a GrassJobTag names; false when the actor has none. */
    static bool GrassJob(const AActor& Actor, FString& PresetPath, int32& Tile);

    /**
     * Line trace on Channel for the ground beneath WorldPosition. Ball obstacles such as trunk colliders are ignored.
     * A game whose ball has its own contact channel passes it, so this finds the ground the ball lands on.
     */
    UFUNCTION(BlueprintCallable, Category = "Terrain")
    bool GroundAt(FVector WorldPosition, FVector& GroundPosition, FVector& GroundNormal, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) const;

    /** The same ground query, with the component and physical material for surface lookup. */
    bool GroundHitAt(FVector WorldPosition, FHitResult& Hit, TEnumAsByte<ECollisionChannel> Channel) const;
};
