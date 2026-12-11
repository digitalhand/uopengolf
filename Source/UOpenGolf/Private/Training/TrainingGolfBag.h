// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
#include "Containers/StaticArray.h"
#include "GameFramework/Actor.h"
#include "Templates/Function.h"
#include "TrainingGolfBag.generated.h"

class AUOpenGolfRange;
class UStaticMeshComponent;

/**
 * The stand golf bag beside the Training tee (OpenGolfCourse::GolfBagMeshPath), placed in the range's map so it can be
 * seen and moved in the editor. In play it shows only in Training: ATrainingSession shows it, and it hides itself
 * otherwise, so a course round on the same map never shows it. Stand Beside Tee puts it back at its default spot.
 * Decoration only: it has no collision, so it never stops a ball or the ground and camera traces, and scene captures
 * (the hole map) leave it out.
 */
UCLASS()
class ATrainingGolfBag : public AActor
{
    GENERATED_BODY()
public:
    ATrainingGolfBag();
    virtual void OnConstruction(const FTransform& Transform) override;
    UStaticMeshComponent* GetBag() const { return Bag; }

    /** Moves the bag to its default spot beside the range's tee (TrainingGolfBag::Stand), standing on the ground. */
    UFUNCTION(CallInEditor, BlueprintCallable, Category = "Golf Bag")
    void StandBesideTee();
    /** StandBesideTee for Range's tee; false without the mesh. */
    bool StandBeside(const AUOpenGolfRange& Range);

protected:
    virtual void BeginPlay() override;

private:
    void LoadMesh();
    UPROPERTY(VisibleAnywhere, Category = "Golf Bag")
    TObjectPtr<UStaticMeshComponent> Bag;
};

/**
 * The bag's default spot. The numbers mirror golf_bag_spec.py beside the bag's Blender source
 * (~/Code/Blender/golfbag/scripts), whose tests check the spot against the tee camera's view and the tee markers: keep
 * the two in step.
 */
namespace TrainingGolfBag
{
    /** The base's centre from the tee in its aim frame: ahead along the target line (PLACEMENT_FORWARD_M)... */
    constexpr double ForwardCm = 60;
    /**
     * ...and right of it seen from behind the ball (PLACEMENT_RIGHT_M): a right-handed golfer stands on the left, so
     * the bag stands across the mat, outside the right tee marker.
     */
    constexpr double RightCm = 270;
    /** Turn from facing the tee camera square on, so it sees the bag three-quarter (PLACEMENT_EXTRA_YAW_DEG). */
    constexpr double ExtraYawDeg = 20;
    /** How far behind the ball the tee camera sits (UOpenGolfPlayerController's TeeCameraOffset). */
    constexpr double CameraBackCm = 600;
    /** Ground contact of each stand foot from the base's centre: out to either side, and back toward the legs (foot_points()). */
    constexpr double FootSideCm = 21.5;
    constexpr double FootBackCm = 58.77;

    struct FStand
    {
        /** World XY of the base's centre. */
        FVector2D Base = FVector2D::ZeroVector;
        /** World yaw (degrees) the bag's front, with its logo, faces. */
        double FacingYawDeg = 0;
    };

    /** Where the bag stands for a tee and the yaw of the target line; its front turns toward the tee camera. */
    FStand Stand(const FVector& Tee, double AimYawDeg);

    /** The mesh's local XY direction toward its stand legs: the axis its bounds reach furthest along. */
    FVector2D BackAxis(const FBox& LocalBounds);

    /** The mesh's world yaw that turns its front (away from LocalBack) to Stand's facing. */
    double MeshYawDeg(const FStand& Stand, const FVector2D& LocalBack);

    /** World XY of the two stand feet. */
    TStaticArray<FVector2D, 2> Feet(const FStand& Stand, const FVector2D& LocalBack);

    /**
     * The bag's world transform: its base on the ground and its up the normal of the ground under the base and both
     * feet, so all three rest on it. GroundZ gives the ground height at a world XY, unset where there is none; the
     * base then stands at FallbackZ, a foot at the base's height.
     */
    FTransform StandOnGround(const FStand& Stand, const FVector2D& LocalBack,
        TFunctionRef<TOptional<double>(const FVector2D&)> GroundZ, double FallbackZ);

    /** Shows or hides every golf bag in World: Training shows them, and nothing else does. */
    void ShowAll(const UWorld& World, bool bShown);
} // namespace TrainingGolfBag
