// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "OpenGolfOcean.generated.h"

class AWaterBodyOcean;
class UMaterialInterface;

/**
 * The ocean's swell: the Water plugin's simple Gerstner generator, running ashore. Tune it by eye in Details. The
 * plugin's ocean draws its foam from the waves, so a gentle sea has none: a 5-60 cm swell of steepness 0.3 showed no
 * foam at Club Campestre's beach, while this one breaks white along the shore (review of 2026-12-11).
 */
USTRUCT(BlueprintType)
struct OPENGOLFCOURSE_API FOpenGolfSwell
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = 1, ClampMax = 64))
    int32 Waves = 16;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = 10, Units = cm))
    float MinWavelengthCm = 800.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = 10, Units = cm))
    float MaxWavelengthCm = 15000.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = 0.1, Units = cm))
    float MinAmplitudeCm = 20.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = 0.1, Units = cm))
    float MaxAmplitudeCm = 180.0f;

    /** Where the swell runs, in plan: degrees from +X toward +Y. The course's preparation points it at the shore. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = -180, ClampMax = 180, Units = deg))
    float TowardDeg = 0.0f;

    /** How far the wave trains' directions spread around TowardDeg. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = 0, ClampMax = 180, Units = deg))
    float SpreadDeg = 40.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swell", meta = (ClampMin = 0, ClampMax = 1))
    float Steepness = 0.7f;
};

/**
 * The open sea beside a course, out to the horizon. The engine's Water plugin draws it: one Ocean (AWaterBodyOcean)
 * filling the Water Zone around the land, whose outline is this actor's LandCm, and the zone's far mesh beyond, so the
 * sea runs on past the zone. The zone sees the course's ground and backdrop as its own (AOpenGolfWaterBody::
 * EnsureWaterZone), so the plugin's shore foam and depth colour follow the real beach.
 *
 * The sea is out of play: it has no collision and no part in the ball's water physics. Its level is the actor's height.
 * build_course.py places it from the course's prepared shore (prepare_course_backdrop.py); the ocean is built in the
 * editor and saved with the level.
 */
UCLASS()
class OPENGOLFCOURSE_API AOpenGolfOcean : public AActor
{
    GENERATED_BODY()
public:
    AOpenGolfOcean();

    /** The land inside the zone, world cm in plan, as one simple outline: the sea is everywhere else in the zone. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ocean")
    TArray<FVector2D> LandCm;

    /** The Water Zone the sea is drawn in, world cm in plan. The land stays strictly inside it. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ocean")
    FBox2D ZoneCm = FBox2D(ForceInit);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ocean|Swell")
    FOpenGolfSwell Swell;

    /** The sea's surface; the Water plugin's ocean when unset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ocean|Look")
    TSoftObjectPtr<UMaterialInterface> WaterMaterial;

    /** The surface where the plugin draws the ocean as a static mesh; the plugin's ocean LOD when unset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ocean|Look")
    TSoftObjectPtr<UMaterialInterface> StaticMeshMaterial;

    /** The sea beyond the zone; the plugin's far mesh when unset. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ocean|Look")
    TSoftObjectPtr<UMaterialInterface> FarMaterial;

    /** How far the far sea reaches past the zone. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Ocean|Look", meta = (ClampMin = 0, Units = cm))
    float FarExtentCm = 5000000.0f;

    /**
     * Places the sea: the land (world cm, in plan), the zone around it, the level (world Z, cm) and the way the swell
     * runs. Rebuilds the ocean. Editor only.
     */
    UFUNCTION(BlueprintCallable, Category = "Ocean")
    void SetShore(const TArray<FVector2D>& InLandCm, FVector2D ZoneMinCm, FVector2D ZoneMaxCm, double LevelCm, float SwellTowardDeg);

    /**
     * Fits the plugin's ocean to the land and zone (spawning it the first time), sets its swell and look, and sizes the
     * Water Zone. Construction does this; call it after changing the shore in code. Editor only: the level saves it.
     */
    UFUNCTION(CallInEditor, BlueprintCallable, Category = "Ocean")
    void RebuildOcean();

    /** The plugin's ocean this actor draws with. */
    AWaterBodyOcean* GetOcean() const { return Ocean; }

    /** The sea's level, world Z in cm. */
    double GetLevelCm() const { return GetActorLocation().Z; }

    /** The far sea's surface: FarMaterial, or the plugin's far mesh. */
    UMaterialInterface* GetFarMaterial() const;

    /** It has land and a zone to draw the sea in. */
    bool HasShore() const;

    /** The swell's wave trains, as the plugin's generator makes them for Swell. */
    void ApplySwell();

    static const FName OceanTag;

    virtual void OnConstruction(const FTransform& Transform) override;
    /** Takes its ocean with it. */
    virtual void Destroyed() override;
    /** A copy draws its own sea. */
    virtual void PostDuplicate(bool bDuplicateForPIE) override;

private:
    UPROPERTY(VisibleAnywhere, Category = "Ocean")
    TObjectPtr<AWaterBodyOcean> Ocean;
};
