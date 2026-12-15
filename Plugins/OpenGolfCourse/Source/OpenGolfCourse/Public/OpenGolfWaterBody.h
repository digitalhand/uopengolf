// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OpenFairwayWater.h"
#include "OpenGolfWaterBody.generated.h"

class AOpenGolfTerrainArea;
class AWaterBodyLake;
class AWaterZone;
class USplineComponent;
class UMaterialInterface;
struct FOpenGolfWaterBed;

/** One body of water's edge in plan, world cm, anticlockwise. */
USTRUCT()
struct OPENGOLFCOURSE_API FOpenGolfWaterEdge
{
    GENERATED_BODY()
    UPROPERTY(VisibleAnywhere, Category = "Water")
    TArray<FVector2D> PointsCm;
};

/**
 * A pond or lake, the golf side of it: still water up to the actor's height, filling the hole its closed spline outline
 * is drawn in. The outline is the penalty area's line and where the water starts: from there it fills every connected
 * bit of ground below the level, so its edge is wherever the level meets the ground (at most SpillLimitCm past the
 * outline). The terrain carves its bed from the outline, and the ball's water physics uses the filled edges
 * (registered with UOpenFairwayWaterSubsystem while playing).
 *
 * The engine's Water plugin draws it: one Lake (AWaterBodyLake) per filled edge, generated here in the editor and saved
 * with the level, inside a Water Zone that sees the terrain as its ground. The plugin gives the surface, the shore, the
 * waves (UOpenGolfWaterWaves follows the wind) and the view of a camera that goes under.
 *
 * Draw the outline with the spline tools, then Fit Level To Banks to sit the water just below the lowest bank. Unlike
 * the surface boundaries this actor is part of packaged play, so it is never editor-only and always loaded.
 */
UCLASS()
class OPENGOLFCOURSE_API AOpenGolfWaterBody : public AActor
{
    GENERATED_BODY()
public:
    AOpenGolfWaterBody();

    /** The water's edge, in plan; its points' heights do not matter. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Water")
    TObjectPtr<USplineComponent> Outline;

    /** The surface's look, for the plugin's lakes; the course kit's MI_GolfPond when unset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Look")
    TSoftObjectPtr<UMaterialInterface> WaterMaterial;

    /** What a camera under the water sees; the Water plugin's underwater post process when unset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Look")
    TSoftObjectPtr<UMaterialInterface> UnderwaterMaterial;

    /**
     * Furthest the water may run past the outline while it fills low ground. Reaching it means a bank is lower than the
     * level somewhere: the fill stops there and warns.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Fill", meta = (ClampMin = "0", ClampMax = "5000", Units = "cm"))
    float SpillLimitCm = 1000.0f;

    /** How the water treats a ball: skipping, drag and sinking. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Physics")
    FOpenFairwayWaterSettings Physics;

    /** Deepest a ball sinks below the surface where it finds no bed. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Physics", meta = (ClampMin = "1", Units = "cm"))
    float MaxDepthCm = 300.0f;

    /** How far Fit Level To Banks keeps the surface below the lowest point of the bank. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Level", meta = (ClampMin = "0", ClampMax = "100", Units = "cm"))
    float FreeboardCm = 8.0f;

    /** Depth of the carved bed below the surface, reached BankWidthCm in from the edge. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bed", meta = (ClampMin = "0", ClampMax = "2000", Units = "cm"))
    float BedDepthCm = 150.0f;

    /** Width of the bank, from the water's edge to the full bed depth. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bed", meta = (ClampMin = "10", ClampMax = "5000", Units = "cm"))
    float BankWidthCm = 400.0f;

    /**
     * Width of a steep cut at the water's edge, in from the outline: with a freeboard of 15-25 cm it stands as a short
     * bank of soil above the water, as round a maintained course pond. 0 leaves none.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Bed", meta = (ClampMin = "0", ClampMax = "200", Units = "cm"))
    float LipWidthCm = 0.0f;

    /**
     * Let the adjoining turf run to the water over a natural bank (BankSlopeWidthCm), or round the crest of the lip
     * without one. The turf surrounds the water as it does play: the rough and its blades reach round it on every side.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore")
    bool bNaturalBank = false;

    /**
     * A natural bank's face, as round a maintained course pond: the turf rolls over a short lip and a bare bank falls
     * from it, curving inward (steepest under the lip, easing out to the water). This is the face's run from the
     * waterline to the turf where the bank is lowest (the freeboard); taller banks run further and stand steeper. It
     * replaces the cut (LipWidthCm). 0 keeps the turf level to the edge.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore", meta = (ClampMin = "0", ClampMax = "500", Units = "cm", EditCondition = "bNaturalBank"))
    float BankSlopeWidthCm = 0.0f;

    /**
     * Lowest a natural bank's face stands over the water at the outline. It wanders along the edge between this and
     * BankFaceMaxCm, which moves the waterline in from the outline: the higher, the further.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore", meta = (ClampMin = "0", ClampMax = "100", Units = "cm", EditCondition = "bNaturalBank"))
    float BankFaceMinCm = 4.0f;

    /** Highest a natural bank's face stands over the water at the outline. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore", meta = (ClampMin = "0", ClampMax = "100", Units = "cm", EditCondition = "bNaturalBank"))
    float BankFaceMaxCm = 12.0f;

    /**
     * Narrowest the bare shore gets: mud and dirt from the water's edge out into the turf, where grass keeps off. It
     * still plays as the turf under it. 0 with ShoreMaxWidthCm 0 leaves no shore.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore", meta = (ClampMin = "0", ClampMax = "2000", Units = "cm"))
    float ShoreMinWidthCm = 0.0f;

    /** Widest the bare shore gets; its width wanders between the two along the edge. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Shore", meta = (ClampMin = "0", ClampMax = "2000", Units = "cm"))
    float ShoreMaxWidthCm = 0.0f;

    /** The tag on every water body and its surface, for tools and queries that look for water. */
    static const FName WaterTag;

    /** How far the filled edges run on under the bank past the waterline, so the ground draws the shore. */
    static constexpr double ShoreSkirtCm = 100.0;

    /** Height of the surface (world Z, cm): the actor's. */
    UFUNCTION(BlueprintPure, Category = "Water")
    double GetLevelCm() const;

    /** The water's edge in plan, world cm: the spline sampled within a few centimetres. */
    UFUNCTION(BlueprintPure, Category = "Water")
    TArray<FVector2D> GetOutlineCm() const;

    /**
     * The filled water's edges in plan, world cm, as the water was last built: ShoreSkirtCm under the bank past the
     * waterline, so a point inside is over the water only where the ground there is below the level.
     */
    const TArray<FOpenGolfWaterEdge>& GetFilledEdges() const { return FilledEdges; }

    /** The water was filled and its edges are current. */
    bool IsFilled() const { return bFilled; }

    /** Plan point (world cm) inside the filled water's edges. */
    bool HoldsWaterAt(const FVector2D& PointCm) const;

    /** The terrain's own height (world Z, cm) at a plan point, where a terrain area covers it; no traces. */
    TOptional<double> TerrainHeightAt(const FVector2D& PointCm) const;

    /** What the ball's physics needs of this water: one volume for each filled edge. */
    TArray<FOpenFairwayWaterVolume> MakeVolumes() const;

    /** The plugin lakes that draw this water, one per filled edge. */
    const TArray<TObjectPtr<AWaterBodyLake>>& GetLakes() const { return Lakes; }

    /** The deepest ground under the filled water (world Z, cm), or the level less MaxDepthCm where none is known. */
    double GetFloorCm() const { return FloorCm; }

    /** The bed this water carves into Area's ground, in Area's terrain metres. */
    FOpenGolfWaterBed MakeBed(const AOpenGolfTerrainArea& Area) const;

    /** The beds of every water body in Area's level whose outline lies over Area's terrain, in a stable order. */
    static TArray<FOpenGolfWaterBed> CollectBeds(const AOpenGolfTerrainArea& Area);

    /** Everything about this body its bed is drawn from; it changes when the bed must be carved again. */
    FString BedFingerprint() const;

    /**
     * Sets the level FreeboardCm below the lowest ground along the outline, and lays the outline on the surface. The
     * ground is the terrain definition's height where a terrain area covers the outline, else whatever is built there.
     * A natural bank fits the ground as designed, whatever bed the terrain last carved: its slope is laid from the level.
     */
    UFUNCTION(CallInEditor, BlueprintCallable, Category = "Water|Level")
    void FitLevelToBanks();

    /**
     * Fills the hole the outline is drawn in, then fits the plugin lakes to the filled edges (spawning, reshaping and
     * removing them) inside a Water Zone over all the level's water. Construction does this, and so does carving the
     * beds (UOpenGolfTerrainBuilder::SyncWaterBeds); call it after changing the spline or the ground in code. The
     * lakes are built in the editor only (the plugin builds lakes there), and the level saves them for play.
     */
    UFUNCTION(BlueprintCallable, Category = "Water")
    void RebuildWater();

    /**
     * The Water Zone over every water body in World: found, or spawned when there is none, and sized to the water with
     * ZoneMarginCm around it, and to each ocean's own zone (AOpenGolfOcean). With an ocean, the zone also draws the far
     * sea past its edge. Editor only; null elsewhere.
     */
    static AWaterZone* EnsureWaterZone(UWorld* World);

    /** Room around the water inside its zone, so the zone's ground texture reaches past every shore. */
    static constexpr double ZoneMarginCm = 5000.0;

    /** Rebuilds the water; the level saves it, so a packaged game loads it as built. */
    virtual void OnConstruction(const FTransform& Transform) override;
    /** Takes its lakes with it. */
    virtual void Destroyed() override;
    /** A copy draws its own water: it does not take over the original's lakes. */
    virtual void PostDuplicate(bool bDuplicateForPIE) override;

#if WITH_EDITOR
    /** A finished edit of a water body: moved, reshaped or a changed setting. The terrain rebuilds its bed from it. */
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnWaterEdited, AOpenGolfWaterBody*);
    static FOnWaterEdited OnWaterEdited;

    virtual void PostEditMove(bool bFinished) override;
    virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    /** Floods the ground below the level from the outline into FilledEdges. */
    void Refill();
    /** Fits one plugin lake per filled edge, reusing the ones it has. */
    void FitLakes();

    /** The filled water's edges, saved with the level so a packaged game loads them as built. */
    UPROPERTY(VisibleAnywhere, AdvancedDisplay, Category = "Water|Fill")
    TArray<FOpenGolfWaterEdge> FilledEdges;

    /** FilledEdges is the fill's, not yet built when false. */
    UPROPERTY()
    bool bFilled = false;

    /** The plugin lakes drawing the filled edges, saved with the level. */
    UPROPERTY(VisibleAnywhere, Category = "Water|Look")
    TArray<TObjectPtr<AWaterBodyLake>> Lakes;

    /** The deepest ground under the filled water (world Z, cm). */
    UPROPERTY()
    double FloorCm = 0.0;

    /** This body's handles in the world's water registry while playing, one per edge. */
    TArray<int32> WaterHandles;

    /** The last fill warning logged, so dragging a point does not repeat it every frame. */
    FString LastFillWarning;
};
