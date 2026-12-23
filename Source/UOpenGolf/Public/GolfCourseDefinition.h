// SPDX-License-Identifier: MIT
#pragma once

#include "Engine/DataAsset.h"
#include "GolfCourseDefinition.generated.h"

class UOpenGolfLieRules;
class UTexture2D;
class UWorld;
struct FOpenFairwayShotResult;

/** Why a ball at rest is replayed with a penalty stroke. */
UENUM()
enum class EGolfPenalty : uint8
{
    None,
    Water,
    OutOfBounds
};

USTRUCT(BlueprintType)
struct UOPENGOLF_API FGolfCourseTee
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, Category = "Golf")
    FName SetName;

    UPROPERTY(EditAnywhere, Category = "Golf")
    FVector PositionCm = FVector::ZeroVector;

    UPROPERTY(EditAnywhere, Category = "Golf", meta = (ClampMin = "1"))
    int32 PublishedYards = 1;
};

USTRUCT(BlueprintType)
struct UOPENGOLF_API FGolfCourseHole
{
    GENERATED_BODY()

    /** The published hole number for a partial course. Zero uses the hole's position in Layout. */
    UPROPERTY(EditAnywhere, Category = "Golf", meta = (ClampMin = "0"))
    int32 DisplayNumber = 0;

    UPROPERTY(EditAnywhere, Category = "Golf", meta = (ClampMin = "1"))
    int32 Par = 4;

    UPROPERTY(EditAnywhere, Category = "Golf")
    TArray<FGolfCourseTee> Tees;

    UPROPERTY(EditAnywhere, Category = "Golf")
    FVector CupCm = FVector::ZeroVector;

    /** World positions in play order, between the tee and the green. */
    UPROPERTY(EditAnywhere, Category = "Golf")
    TArray<FVector> RoutingCm;

    /** The tee of set SetName, or the hole's first tee when it lacks that set; null without tees. */
    const FGolfCourseTee* FindTee(FName SetName) const;
};

/**
 * One installed course: what the Courses browser shows and what a course round plays. The Asset Manager lists them
 * (primary asset type GolfCourse, see Config/DefaultGame.ini): the editor finds the course plugins' definitions, and a
 * downloaded course registers its own (UGolfCourseSubsystem), so a course is added with an asset, not code. The preview loads with the "Menu" bundle; the map loads only when the round starts.
 */
UCLASS(BlueprintType)
class UOPENGOLF_API UGolfCourseDefinition : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    /** The Asset Manager type every course is registered under. */
    static const FPrimaryAssetType AssetType;
    /** The asset bundle that holds the preview, loaded with the course list. */
    static const FName MenuBundle;

    virtual FPrimaryAssetId GetPrimaryAssetId() const override { return FPrimaryAssetId(AssetType, GetFName()); }

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course")
    FText DisplayName;

    /** The level a round travels to. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course")
    TSoftObjectPtr<UWorld> Map;

    /** Card image; a UI texture (TEXTUREGROUP_UI, no mips) at the card's 5:3 aspect. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course", meta = (AssetBundles = "Menu"))
    TSoftObjectPtr<UTexture2D> Preview;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course|Scorecard", meta = (ClampMin = "1"))
    int32 Holes = 1;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course|Scorecard", meta = (ClampMin = "1"))
    int32 Par = 4;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course|Scorecard", meta = (ClampMin = "0", Units = "m"))
    float LengthM = 0.0f;

    /** The holes in playing order. Empty for a single-hole course, which plays the range's own tee and cup. */
    UPROPERTY(EditDefaultsOnly, Category = "Course|Scorecard")
    TArray<FGolfCourseHole> Layout;

    int32 ScorecardNumber(int32 LayoutIndex) const
    {
        return Layout.IsValidIndex(LayoutIndex) && Layout[LayoutIndex].DisplayNumber > 0
            ? Layout[LayoutIndex].DisplayNumber : LayoutIndex + 1;
    }

    /**
     * The course boundary in world centimetres; a ball at rest outside it is out of bounds. Empty means no boundary.
     * The level's out-of-bounds lines (AOpenGolfOutOfBounds) take its place wherever one is played on the hole; this
     * stays for courses that have none.
     */
    UPROPERTY(EditDefaultsOnly, Category = "Course|Play")
    TArray<FVector2D> InBoundsCm;

    /**
     * The penalty for a ball at rest at BallLocation by the course boundary alone, judged from above: out of bounds or
     * none. Water lies in the level, as water bodies (AOpenGolfWaterBody); play asks OpenGolfPlay::PenaltyAt for both.
     */
    EGolfPenalty PenaltyAt(FVector BallLocation) const;

    /** Published yards for the round from set SetName, each hole's tee found as the round plays it (FindTee). */
    int32 TeeSetYards(FName SetName) const;

    /** Where the course is, such as "Paso Robles, California"; the round setup's Course information. Empty hides it. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course|Information")
    FText Location;

    /** Who designed the course; the round setup's Course information. Empty hides it. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course|Information")
    FText Designer;

    /**
     * The course's ground height above sea level, shown in the round setup's Course information. Information only:
     * ball flight plays at sea level on every course.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course|Information", meta = (Units = "m"))
    float ElevationM = 0.0f;

    /**
     * How the round penalises shots from the rough, sand and other lies. Empty plays the standard (the class default of
     * UOpenGolfLieRules); courses can share one tuned asset or each have their own. Training plays the standard.
     */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Course|Lies")
    TObjectPtr<const UOpenGolfLieRules> LieRules;

    /** The rules the round plays: LieRules, or the standard. */
    const UOpenGolfLieRules& GetLieRules() const;
};

namespace OpenGolfPlay
{
    /**
     * Why the shot that came to rest at BallLocation is penalised, if it is: out of bounds, then water. Out of bounds is
     * judged by the level's lines played on hole HoleNumber (its published number; 0 for none), the whole ball past
     * one, else by Course's own boundary (Course may be null, as in Training). Only a ball at rest in the water is
     * penalised (Result.bInWater): one that lies dry inside a pond's penalty line is played as it lies, as the Rules of
     * Golf allow. A holed ball never is.
     */
    UOPENGOLF_API EGolfPenalty PenaltyAt(const UWorld* World, const UGolfCourseDefinition* Course, int32 HoleNumber,
        const FOpenFairwayShotResult& Result, FVector BallLocation);

    /** What the HUD calls a hazard: "Water Hazard", "Out of Bounds"; empty for None. */
    UOPENGOLF_API FText HazardName(EGolfPenalty Hazard);
}
