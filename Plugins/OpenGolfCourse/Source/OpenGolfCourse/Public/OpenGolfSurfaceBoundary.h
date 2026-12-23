// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OpenGolfSurfaceBoundary.generated.h"

class USplineComponent;
class AOpenGolfTerrainArea;

/** What a boundary encloses. New kinds go at the end, so saved actors keep theirs. */
UENUM(BlueprintType)
enum class EOpenGolfBoundaryKind : uint8
{
    Fairway,
    Green,
    FairwayBunker,
    /** The greenside bunker. */
    Bunker,
    /** The green's fringe ring; it plays as fringe. */
    Collar,
    /** The band of taller grass around the fairway; it plays as rough. */
    FirstCut,
    /** A teeing ground; it plays as fairway and levels the ground under it. */
    TeeBox
};

/**
 * Editable outline of one of a level's surfaces. Move its points and tangents, add or delete points, or move, turn, scale,
 * duplicate or delete the whole actor: once the edit ends, the turf regenerates to match (UOpenGolfBoundaryEditorSubsystem
 * in the editor module). Rebuild Training Surfaces rebuilds everything from scratch. The actor is editor-only; the baked
 * terrain serves packaged play. It carries its kind's tag (KindTag), as the ground it makes does.
 */
UCLASS()
class OPENGOLFCOURSE_API AOpenGolfSurfaceBoundary : public AActor
{
    GENERATED_BODY()
public:
    AOpenGolfSurfaceBoundary();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Boundary")
    TObjectPtr<USplineComponent> Outline;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Boundary")
    EOpenGolfBoundaryKind SurfaceKind = EOpenGolfBoundaryKind::Fairway;

    /**
     * Collar and first cut: redraw this ring from the map building standard around its green or fairway whenever they
     * change. Editing the ring by hand (moving, scaling or reshaping it) keeps your shape instead, until Reset To
     * Standard; undoing the edit follows the standard again. Clear this to keep the ring as it is.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Boundary",
        meta=(EditCondition="SurfaceKind == EOpenGolfBoundaryKind::Collar || SurfaceKind == EOpenGolfBoundaryKind::FirstCut", EditConditionHides))
    bool bFollowStandard = true;

    /** The ring as the standard last drew it (OutlineFingerprint), so an edit made since is noticed. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Boundary", AdvancedDisplay)
    FString DerivedFingerprint;

    /** How far Grow Outline and Shrink Outline move every point, square to the outline. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Boundary|Resize", meta=(ClampMin="0.01", ClampMax="50", Units="m"))
    float GrowByM = 0.5f;

    /** The kind's tag, on this actor and on the ground it makes: fairway, green, bunker_fairway, bunker, collar,
     * first_cut or teebox. */
    UFUNCTION(BlueprintPure, Category="Boundary")
    static FName KindTag(EOpenGolfBoundaryKind Kind);

    /** Tag of the ground no boundary covers. */
    static const FName RoughTag;

    /** Collar and first cut, which can follow the standard. */
    UFUNCTION(BlueprintPure, Category="Boundary")
    static bool IsDerivedKind(EOpenGolfBoundaryKind Kind);

    UFUNCTION(BlueprintCallable, Category="Boundary")
    void SeedOutline(AOpenGolfTerrainArea* Area, const TArray<FVector2D>& PointsM);

    /** The outline as drawn: actor transform, closed loop, and every point's position, tangents and type. */
    UFUNCTION(BlueprintPure, Category="Boundary")
    FString OutlineFingerprint() const;

    /**
     * Every boundary in World, by actor: its kind, whether it follows the standard, and its outline; and every water
     * body's bed (AOpenGolfWaterBody::BedFingerprint), which the ground is carved with. Generated turf matches its
     * boundaries while the terrain area and definition hold this value (BoundaryStateFingerprint).
     */
    UFUNCTION(BlueprintCallable, Category="Boundary", meta=(WorldContext="WorldContext"))
    static FString StateFingerprint(const UObject* WorldContext);

    /** Collar and first cut: whether the next rebuild redraws this ring from the standard. */
    UFUNCTION(BlueprintPure, Category="Boundary")
    bool FollowsStandard() const;

    /** Collar and first cut: the rebuild has just drawn this ring from the standard. */
    UFUNCTION(BlueprintCallable, Category="Boundary")
    void MarkDrawnFromStandard();

    virtual void OnConstruction(const FTransform& Transform) override;

    /**
     * Rebuilds every surface of the level from scratch, with a full grass bake, and saves the level. The editor's
     * boundary subsystem (UOpenGolfBoundaryEditorSubsystem) runs it, through OnRebuildRequested.
     */
    UFUNCTION(CallInEditor, Category="Boundary")
    void RebuildTrainingSurfaces();

    /** Collar and first cut: follow the standard again; the turf then regenerates. */
    UFUNCTION(CallInEditor, Category="Boundary")
    void ResetToStandard();

    /** Moves every point GrowByM outwards, square to the outline: a wider boundary of the same shape. */
    UFUNCTION(CallInEditor, Category="Boundary|Resize")
    void GrowOutline();

    /** Moves every point GrowByM inwards, square to the outline. */
    UFUNCTION(CallInEditor, Category="Boundary|Resize")
    void ShrinkOutline();

    /** Moves every point OffsetM out (in, when negative) square to the outline, and scales its tangents to match. */
    UFUNCTION(BlueprintCallable, Category="Boundary|Resize")
    void OffsetOutline(float OffsetM);

#if WITH_EDITOR
    /** A finished edit of a boundary: a moved, turned or scaled actor, a changed point or tangent, or a changed setting. */
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnBoundaryEdited, AOpenGolfSurfaceBoundary*);
    static FOnBoundaryEdited OnBoundaryEdited;

    /** Rebuild Training Surfaces was selected on a boundary: the editor runs a full rebuild of its level. */
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnRebuildRequested, AOpenGolfSurfaceBoundary*);
    static FOnRebuildRequested OnRebuildRequested;

    virtual void PostEditMove(bool bFinished) override;
    virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

private:
    void SyncKindTag();
};
