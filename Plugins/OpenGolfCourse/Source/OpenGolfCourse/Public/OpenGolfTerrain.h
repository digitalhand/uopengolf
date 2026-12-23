// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameFramework/Actor.h"
#include "OpenFairwayTypes.h"
#include "OpenGolfTerrain.generated.h"

class UMaterialInterface;
class UStaticMesh;
struct FOpenGolfRegionIndex;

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

    /**
     * Vegetation banded by its distance from play (MaximumDistanceFromPlayM, measured from all play) reaches all through
     * regions of this preset, however far they are from play: a mapped rough grows its rough's blades out to its edge.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Surface")
    bool bFillPlayBand = false;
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
 * the ground eases from its own height at the edge down to DepthM below the surface, reached BankWidthM in. Outside the
 * edge nothing changes, so the banks (and the level fitted to them) stay as they were, except that a natural bank's face
 * falls from the turf outside it (BankSlopeWidthM), and a bank taller than its face slopes down to it (GradeReachM).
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
    /**
     * Width of a cut at the water's edge, in from the outline: the ground drops steeply there to LipFootM below the
     * surface, so the water's freeboard stands as a short bank of soil, then the bank eases on to the bed. 0 has no
     * cut: the bank starts at the edge.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double LipWidthM = 0.0;
    /**
     * A rounded lip with the adjoining turf running to its shore. The turf surrounds the water as it does play: the
     * rough and its blades reach round it (UOpenGolfTerrainDefinition::DistanceFromPlay).
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water")
    bool bNaturalBank = false;
    /**
     * A natural bank's face: the turf rolls over a short lip (LipRollM) and the bank falls from it, curving inward
     * (steepest under the lip, easing to the water) to its foot FaceFootM under the water, then on down to the bed. This
     * is the face's run from the waterline to the turf where the bank stands BankHeightM; a taller bank runs further and
     * steeper. 0 keeps the turf at the ground's own height to the edge.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double BankSlopeWidthM = 0.0;
    /** The height of the bank BankSlopeWidthM is measured on: the lowest, where the level is fitted (the freeboard). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double BankHeightM = 0.0;
    /** Lowest a natural bank's face stands over the water at the water's edge. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double EdgeHeightMinM = 0.0;
    /** Highest a natural bank's face stands over the water at the water's edge; it wanders between the two with BankNoise. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double EdgeHeightMaxM = 0.0;
    /** How far below the surface a cut ends. */
    static constexpr double LipFootM = 0.1;
    /** How far below the surface a natural bank's face ends, where it is level. */
    static constexpr double FaceFootM = 0.05;
    /** Height over which a natural bank's face rolls into the turf at its top. */
    static constexpr double LipRollM = 0.06;
    /**
     * The tallest bank a natural bank's face reaches the turf on: past that its run (CrestReachM) leaves the turf as is,
     * unless the bed grades it (GradeReachM).
     */
    static constexpr double FaceTallestM = 1.0;
    /** A graded bank's slope above its face: GradeRunM out for each metre up (1 in 2). */
    static constexpr double GradeRunM = 2.0;
    /** Height over which a graded bank's face rolls into its slope. */
    static constexpr double GradeRollM = 0.15;
    /** Furthest out a bank is graded (MeasureGradeReach); ground still taller there keeps its step. */
    static constexpr double MaxGradeReachM = 10.0;
    /**
     * Where the ground stands taller than FaceTallestM over the water, a natural bank's turf slopes down to the face's top
     * at 1 in GradeRunM instead of stepping up past it: this is how far outside the edge that slope reaches anywhere
     * round the water (AOpenGolfWaterBody::MakeBed measures it, MeasureGradeReach). 0 grades nothing: the face alone.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double GradeReachM = 0.0;
    /**
     * Narrowest the bare shore around the water gets: the ground from the water's edge out to the shore's width is
     * drawn as mud and dirt, and grass keeps off it. Both widths 0 leave no shore.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double ShoreMinWidthM = 0.0;
    /** Widest the bare shore gets; its width wanders between the two along the edge. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", Units = "m"))
    double ShoreMaxWidthM = 0.0;
    /** The outline's plan bounds, for a quick miss; UpdateBounds fills it. */
    UPROPERTY()
    FBox2D BoundsM = FBox2D(ForceInit);

    void UpdateBounds();
    /** Ground at PointM, whose height without the bed is Ground, with the bed carved into it. */
    double Carve(FVector2D PointM, double Ground) const;
    /** Signed distance from the water's edge: negative inside. */
    double SignedDistance(FVector2D PointM) const;
    /** The turf surrounds this water as it does play: a natural bank. */
    bool SurroundedByTurf() const { return bNaturalBank && OutlineM.Num() >= 3; }
    /**
     * A natural bank's face is the parabola Level - FaceFootM + k (x - foot)^2 across the edge; this is k (per metre), or
     * 0 without a face.
     */
    double BankCurvature() const;
    /** How far outside the water's edge a natural bank's face reaches, else 0. */
    double CrestReachM() const;
    /** How far outside the water's edge the bed changes the ground: a natural bank's face or its graded slope, else 0. */
    double ReachM() const
    {
        const double Crest = CrestReachM();
        return Crest > 0 ? FMath::Max(Crest, GradeReachM) : 0.0;
    }
    /**
     * How far out the turf must be graded (GradeReachM) round this bed's natural bank, on ground of height Ground before
     * any bed (terrain metres): from each outline point out along its normal, to where the ground no longer stands over
     * a slope of 1 in GradeRunM from the face's top. 0 without a face, or where no bank stands taller than the face.
     */
    double MeasureGradeReach(TFunctionRef<double(FVector2D)> Ground) const;
    /** The furthest inside the water's edge a natural bank's face has its foot; 0 without a face. */
    double FaceFootInsetM() const;
    /**
     * The bank's character near PointM, 0 to 1, wandering smoothly along the edge like a bank worn by the water: where
     * it is high the shore is widest and the face tallest. The same wherever it is asked.
     */
    static double BankNoise(FVector2D PointM);
    /**
     * A natural bank's ground XM outside the water's edge (negative inside), nearest the edge at OnEdgeM, whose own
     * height is Ground: the face rolling out of the turf, then the bank past its foot down to the bed. Needs a face.
     */
    double NaturalBank(FVector2D OnEdgeM, double XM, double Ground) const;
    /**
     * How far outside the water's edge a natural bank's face, nearest the edge at OnEdgeM, starts to roll into turf of
     * height Ground (negative inside); 0 without a face or where the ground stands no higher than the edge.
     */
    double FaceTopM(FVector2D OnEdgeM, double Ground) const;
    /** The bed has a bare shore. */
    bool HasShore() const { return FMath::Max(ShoreMinWidthM, ShoreMaxWidthM) > 0; }
    /** Width of the bare shore near PointM: between the two widths, wandering smoothly along the edge; 0 without one. */
    double ShoreWidthAt(FVector2D PointM) const;
    /**
     * Signed distance from the bare shore's outer edge: negative on the shore or in the water. A natural bank's shore
     * runs up its face to the lip, which depends on the ground's own height there (Ground); other beds ignore it.
     */
    double ShoreDistance(FVector2D PointM, double Ground) const;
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

    /**
     * Width of the course grid's squares: the editor builds a course's ground in them (OpenGolfTerrainTiles::TileM), a
     * tiled preset can be placed again in them one at a time, and the turf streams in by them. The course scripts copy
     * it as course_constants.TILE_M, which test_course_constants.py checks.
     */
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
    /** Designed ground before ponds carve their beds, for fitting a water level to its bank. */
    double HeightBeforeWaterBeds(FVector2D PointM) const;
    double HeightAt(FVector2D PointM) const;
    FVector NormalAt(FVector2D PointM) const;
    UOpenGolfSurfacePreset* SurfaceAt(FVector2D PointM) const;
    /**
     * Distance to the nearest region that is not rough, or to water the turf surrounds (FOpenGolfWaterBed::
     * SurroundedByTurf); 0 inside either, infinite when there is neither.
     */
    double DistanceFromPlay(FVector2D PointM) const;
    /**
     * Distance to the ground one region draws: 0 on it, and inside a rough drawn over it, as round the Training range's
     * tee, the distance to that rough's edge.
     */
    double DistanceFromRegion(int32 Index, FVector2D PointM) const;
    /**
     * Signed distance into the regions whose preset sets bFillPlayBand: inside one, the distance to its edge; outside,
     * minus the distance to the nearest; the lowest double without any.
     */
    double PlayBandFill(FVector2D PointM) const;
    /** Signed distance from the tee box: negative inside, infinite without one. */
    double TeeBoxDistance(FVector2D PointM) const;
    /**
     * Signed distance from the ground vegetation keeps off: the tee box, the regions whose preset sets
     * bKeepVegetationOff, and the water beds with their bare shores. Negative inside, infinite without any.
     */
    double KeepOutDistance(FVector2D PointM) const { return KeepOutDistance(PointM, true); }
    /** KeepOutDistance, leaving out the water the turf surrounds (natural banks) unless bWithNaturalBanks. */
    double KeepOutDistance(FVector2D PointM, bool bWithNaturalBanks) const;
    /** Signed distance from the nearest water bed's edge: negative inside, infinite without any. */
    double WaterDistance(FVector2D PointM) const;
    /**
     * Signed distance from the outer edge of the nearest water bed's bare shore (FOpenGolfWaterBed::ShoreDistance):
     * negative on the shore or in the water, infinite without any water. Equal to WaterDistance where no bed has a shore.
     */
    double ShoreDistance(FVector2D PointM) const;
    /**
     * The shore and the water baked on a grid for the ground's shader: Width x Height texel centres spread evenly over
     * MinM..MaxM (terrain metres), row zero at the minimum Y. Three floats per texel: ShoreDistance, WaterDistance, then
     * the nearest bed's water level (terrain metres), so the shader can tell how high a point stands above the water.
     */
    UFUNCTION(BlueprintCallable, Category = "Terrain|Water")
    TArray<float> ShoreField(FVector2D MinM, FVector2D MaxM, int32 Width, int32 Height) const;
    /** The plan box (terrain metres) of every bed that has a shore, grown by its widest shore; invalid when none has. */
    UFUNCTION(BlueprintCallable, Category = "Terrain|Water")
    FBox2D ShoreBounds() const;
    /**
     * Ground heights (terrain metres) at plan points (terrain metres), as built (HeightAt) or before the water beds are
     * carved (HeightBeforeWaterBeds), for tools that check a bank against the ground.
     */
    UFUNCTION(BlueprintCallable, Category = "Terrain")
    TArray<float> HeightsAt(const TArray<FVector2D>& PointsM, bool bBeforeWaterBeds) const;
    UFUNCTION(BlueprintPure, Category = "Terrain")
    double DistanceFromSurface(FVector2D PointM, EOpenFairwaySurface Surface) const;
    /** Distance to the nearest edge of any region, whatever its surface. */
    double DistanceToRegions(FVector2D PointM) const;
    static bool Contains(const TArray<FVector2D>& Outline, FVector2D Point);
    static double DistanceToOutline(const TArray<FVector2D>& Outline, FVector2D Point);
    /** 0 when Point is inside Outline or on its edge, else its distance to the edge: Contains and DistanceToOutline in one pass. */
    static double DistanceFromOutline(const TArray<FVector2D>& Outline, FVector2D Point);
    /**
     * A transient copy for scattering inside AreaM (terrain metres): the regions whose bounds come within MarginM of it,
     * in their order, and the elevation grid cut to the area and margin. Surface, height and distance queries inside
     * the area match this definition's, up to MarginM for distances, but read only nearby edges: the window indexes its
     * regions' edges on a grid (FOpenGolfRegionIndex), so leave its regions as made. Game thread only; the window may
     * then be read from any thread.
     */
    UOpenGolfTerrainDefinition* MakeWindow(const FBox2D& AreaM, double MarginM, UObject* Outer = nullptr) const;

private:
    /** A window's index of its regions' edges (MakeWindow); none on a definition made any other way. */
    TSharedPtr<const FOpenGolfRegionIndex> RegionIndex;
    /** Region I's DistanceToOutline, Contains and DistanceFromOutline: from the index while it covers the region's outline. */
    double RegionDistanceTo(int32 I, FVector2D PointM) const;
    bool RegionContains(int32 I, FVector2D PointM) const;
    double RegionDistanceFrom(int32 I, FVector2D PointM) const;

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
    /** The land and seabed around a course's squares, out to the horizon (UOpenGolfTerrainBuilder::BuildBackdrop). */
    static const FName BackdropTag;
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
    /**
     * Turf blades placed while playing instead of baked (UOpenGolfTurfStreamerSubsystem): each preset is scattered square
     * by square round the camera, the ball and the current hole, as UOpenGolfTerrainBuilder::PlaceCourseTurf bakes it.
     * Empty: none. The map references them, so they cook with it.
     */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain|Turf")
    TArray<TObjectPtr<UOpenGolfVegetationPreset>> TurfPresets;
    /** The course's own blade materials in place of the shared ones the presets name, as PlaceCourseTurf's MaterialRemap. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Terrain|Turf")
    TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInterface>> TurfMaterials;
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

    /**
     * World height of the terrain itself at WorldPosition's XY, looking through anything built or growing on it (roofs,
     * bridges, trees); from the definition where no ground collides, and unset without either.
     */
    TOptional<double> TerrainZAt(const FVector& WorldPosition) const;
    /** WorldPosition, raised if needed to ClearanceCm above the terrain. */
    FVector KeepAbove(const FVector& WorldPosition, double ClearanceCm) const;

private:
    /** GroundHitAt; with bTerrainOnly, anything but the generated ground is looked through too. */
    bool TraceGround(const FVector& WorldPosition, FHitResult& Hit, ECollisionChannel Channel, bool bTerrainOnly) const;
    /**
     * The trunk colliders among GeneratedActors, which ground queries look through. Only editor tools change that list,
     * so in play it is gathered again only when its length changes; in the editor, on every query.
     */
    mutable TArray<TWeakObjectPtr<const AActor>> TreeColliders;
    mutable int32 TreeCollidersFrom = INDEX_NONE;
};
