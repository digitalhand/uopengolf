// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OpenGolfOutOfBounds.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
class USplineComponent;
class UStaticMesh;

/** Which side of an out-of-bounds outline is in play. New sides go at the end, so saved actors keep theirs. */
UENUM(BlueprintType)
enum class EOpenGolfBoundsSide : uint8
{
    /** The outline encloses the ground in play: the course's boundary, or where a hole's play ends. */
    InsideInBounds,
    /** The outline encloses ground out of play inside the course: a house plot, a maintenance yard. */
    InsideOutOfBounds
};

/**
 * An out-of-bounds line: a closed spline over the course, marked on the ground by white stakes. Draw it with the spline
 * tools and move its points by eye; the stakes follow once the edit ends.
 *
 * A line with no Holes is the course's boundary (the property line) and is played on every hole; listing holes makes
 * it a local rule's internal out of bounds, played on those holes only. A ball at rest is in bounds only where every
 * line played on its hole agrees, so the property line is drawn once and a hole's own edge is added beside it. As the
 * Rules of Golf have it, a ball is out of bounds only when all of it lies out: its centre a ball's radius past the line.
 *
 * Like the water bodies, this actor is part of packaged play: the outline is sampled and saved with the level
 * (OutlineCm), so play never evaluates the spline, and it is always loaded. build_course.py and PlaceOutOfBounds.py
 * place a course's lines from its layout; SaveCourseCorrections.py keeps the ones moved by hand.
 */
UCLASS()
class OPENGOLFCOURSE_API AOpenGolfOutOfBounds : public AActor
{
    GENERATED_BODY()
public:
    AOpenGolfOutOfBounds();

    /** The line, in plan; its points sit on the ground so it shows while editing, but only their plan position counts. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Out of Bounds")
    TObjectPtr<USplineComponent> Outline;

    /** The white stakes along the line. The ball passes through them. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Out of Bounds|Stakes")
    TObjectPtr<UInstancedStaticMeshComponent> Stakes;

    /** The published numbers of the holes this line is played on (17 for hole 17); empty plays it on every hole. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds", meta = (ClampMin = "1"))
    TArray<int32> Holes;

    /** Which side of the outline is in play. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds")
    EOpenGolfBoundsSide Side = EOpenGolfBoundsSide::InsideInBounds;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds|Stakes")
    bool bShowStakes = true;

    /**
     * Furthest apart two stakes stand along the line. Every point of the spline gets one too, unless the last stake stands
     * less than half this back; none stands where the level has built ground but not there.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds|Stakes", meta = (ClampMin = "2", ClampMax = "200", Units = "m"))
    float StakeSpacingM = 25.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds|Stakes", meta = (ClampMin = "10", ClampMax = "300", Units = "cm"))
    float StakeHeightCm = 110.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds|Stakes", meta = (ClampMin = "1", ClampMax = "30", Units = "cm"))
    float StakeWidthCm = 5.0f;

    /** Beyond this the stakes are not drawn. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds|Stakes", meta = (ClampMin = "0", Units = "m"))
    float StakeCullDistanceM = 300.0f;

    /** A stake 100 cm across and 100 cm tall about its middle, scaled to the width and height; the engine cylinder when unset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds|Stakes")
    TSoftObjectPtr<UStaticMesh> StakeMesh;

    /** The stakes' paint; the course kit's white M_OutOfBoundsStake (course_props.build_stake) when unset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Out of Bounds|Stakes")
    TSoftObjectPtr<UMaterialInterface> StakeMaterial;

    /** The tag on every out-of-bounds line, for tools and queries that look for them. */
    static const FName BoundsTag;

    /** This line is played on the hole with published number HoleNumber; 0 or less (no hole) plays only course lines. */
    UFUNCTION(BlueprintPure, Category = "Out of Bounds")
    bool AppliesTo(int32 HoleNumber) const;

    /** The line in plan, world cm, as last rebuilt. */
    const TArray<FVector2D>& GetOutlineCm() const { return OutlineCm; }

    /** A ball of RadiusCm centred at PointCm (world cm, in plan) lies wholly on this line's out-of-bounds side. */
    bool HoldsOutOfBounds(FVector2D PointCm, double RadiusCm) const;

    /**
     * Whether a ball of RadiusCm at rest at PointCm is out of bounds on hole HoleNumber by World's lines; unset when no
     * line is played there, so the caller can fall back to the course's own boundary.
     */
    static TOptional<bool> IsOutOfBounds(const UWorld* World, int32 HoleNumber, FVector2D PointCm, double RadiusCm);

    /** The lines in World played on hole HoleNumber. */
    static TArray<const AOpenGolfOutOfBounds*> ForHole(const UWorld* World, int32 HoleNumber);

    /** Lays the line along PointsCm (world cm, in plan), straight between them and closed, then rebuilds it. */
    UFUNCTION(BlueprintCallable, Category = "Out of Bounds")
    void SetOutline(const TArray<FVector2D>& PointsCm);

    /** Samples the outline, sets its points on the ground and places the stakes. Construction and every edit do this. */
    UFUNCTION(CallInEditor, BlueprintCallable, Category = "Out of Bounds")
    void RebuildBoundary();

    virtual void OnConstruction(const FTransform& Transform) override;
#if WITH_EDITOR
    virtual void PostEditMove(bool bFinished) override;
    virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

    /** How far above the ground the spline's points sit, so the line shows over it while editing. */
    static constexpr double PointLiftCm = 20.0;

private:
    /** The line in plan, world cm, saved for play: its points when every one is Linear, else the curve sampled within a few centimetres. */
    UPROPERTY(VisibleAnywhere, AdvancedDisplay, Category = "Out of Bounds")
    TArray<FVector2D> OutlineCm;

    /** The ground (world Z, cm) under a plan point, from the terrain definition; unset off every terrain area. */
    TOptional<double> GroundAt(FVector2D PointCm) const;
    /** Moves the spline's points onto the ground, keeping them where they are in plan. */
    void LayPointsOnGround();
    void PlaceStakes();
};
