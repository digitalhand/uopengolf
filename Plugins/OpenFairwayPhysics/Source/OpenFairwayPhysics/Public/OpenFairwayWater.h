// SPDX-License-Identifier: MIT
// Water the ball can meet: still, or moving with a current. Anything that holds water (a course's lake actor, a test) registers a volume with the
// world's UOpenFairwayWaterSubsystem; the ball asks it each step whether its move entered water. The physics never
// needs to know what the water looks like or who placed it.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenFairway/Water.h"
#include "OpenFairwayWater.generated.h"

/** How the water treats the ball (OpenFairway::Water::FWaterParams), editable on whatever places the water. */
USTRUCT(BlueprintType)
struct OPENFAIRWAYPHYSICS_API FOpenFairwayWaterSettings
{
    GENERATED_BODY()

    /** Water density, kg/m^3: 1000 fresh, about 1025 sea. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "500", ClampMax = "1500"))
    float DensityKgM3 = 1000.0f;

    /** Drag coefficient of the ball moving through the water. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0.05", ClampMax = "2"))
    float DragCoefficient = 0.45f;

    /** Spin the water takes, as an exponential rate per second. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0", ClampMax = "100"))
    float SpinDecayPerS = 8.0f;

    /** Slowest entry that can skip off the surface, however flat. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Skip", meta = (ClampMin = "0", Units = "m/s"))
    float SkipMinSpeedMps = 15.0f;

    /** Share of the downward speed a skip returns upward. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Skip", meta = (ClampMin = "0", ClampMax = "1"))
    float SkipRestitution = 0.45f;

    /** Share of the along-surface speed and spin a skip keeps. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water|Skip", meta = (ClampMin = "0", ClampMax = "1"))
    float SkipSpeedRetention = 0.75f;

    /** Longest a ball sinks before it counts as at rest, when the bed does not stop it sooner. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Water", meta = (ClampMin = "0.1", ClampMax = "30", Units = "s"))
    float MaxSubmergedS = 4.0f;

    OpenFairway::Water::FWaterParams ToCore() const;
};

/** A body of water: a plan outline (world cm, either winding) holding water up to LevelCm. */
struct OPENFAIRWAYPHYSICS_API FOpenFairwayWaterVolume
{
    TArray<FVector2D> OutlineCm;
    /** Height of the surface (world Z, cm). */
    double LevelCm = 0.0;
    /** Deepest the ball sinks below the surface when no bed is found (cm). */
    double MaxDepthCm = 300.0;
    FOpenFairwayWaterSettings Settings;
    /** Who placed it, if anyone: the actor rules and effects ask about. */
    TWeakObjectPtr<AActor> Owner;
    /**
     * The water's own velocity (world, m/s) at a point (world cm), for a creek or a river: the ball's drag is against
     * its speed through the water, so the current carries it. Unset is still water.
     */
    TFunction<FVector(const FVector& PointCm)> FlowAtMps;

    /** The water's velocity (world, m/s) at PointCm: FlowAtMps, or still. */
    FVector FlowAt(const FVector& PointCm) const { return FlowAtMps ? FlowAtMps(PointCm) : FVector::ZeroVector; }

    /** The outline's plan bounds; Register fills it. */
    FBox2D Bounds = FBox2D(ForceInit);

    /** The point is over the water: inside the outline, at any height. */
    bool ContainsPlan(const FVector2D& PointCm) const;
};

/** A ball meeting water: where, how fast, and whether it skipped off. */
USTRUCT(BlueprintType)
struct OPENFAIRWAYPHYSICS_API FOpenFairwayWaterEntry
{
    GENERATED_BODY()

    /** Ball centre (world cm) as its lowest point met the surface. */
    UPROPERTY(BlueprintReadOnly, Category = "OpenFairway|Water")
    FVector Location = FVector::ZeroVector;

    /** World velocity (m/s) on reaching the surface. */
    UPROPERTY(BlueprintReadOnly, Category = "OpenFairway|Water")
    FVector VelocityMps = FVector::ZeroVector;

    /** Degrees below the surface it came in at. */
    UPROPERTY(BlueprintReadOnly, Category = "OpenFairway|Water")
    float AngleDeg = 0.0f;

    /** It skipped off and flies on; otherwise it plunged. */
    UPROPERTY(BlueprintReadOnly, Category = "OpenFairway|Water")
    bool bSkipped = false;

    /** Height of the water's surface (world Z, cm). */
    UPROPERTY(BlueprintReadOnly, Category = "OpenFairway|Water")
    float LevelCm = 0.0f;

    /** The actor that placed the water, if any. */
    UPROPERTY(BlueprintReadOnly, Category = "OpenFairway|Water")
    TWeakObjectPtr<AActor> Body;
};

/**
 * The world's water volumes, which the ball tests each step. Registering nothing costs the ball one empty check, so play
 * without water is unchanged. Game thread only.
 */
UCLASS()
class OPENFAIRWAYPHYSICS_API UOpenFairwayWaterSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    /** Adds a volume; the handle updates or removes it. Outlines of fewer than three points are refused (INDEX_NONE). */
    int32 Register(const FOpenFairwayWaterVolume& Volume);

    /** Replaces a registered volume, such as after its outline was edited. False for an unknown handle or bad outline. */
    bool Update(int32 Handle, const FOpenFairwayWaterVolume& Volume);

    void Unregister(int32 Handle);

    bool HasVolumes() const { return !Volumes.IsEmpty(); }

    const FOpenFairwayWaterVolume* Find(int32 Handle) const { return Volumes.Find(Handle); }

    /** Every volume, by handle. */
    const TMap<int32, FOpenFairwayWaterVolume>& GetVolumes() const { return Volumes; }

    /** The volume whose outline holds PointCm in plan, with the highest surface first when outlines overlap; null if none. */
    const FOpenFairwayWaterVolume* VolumeAt(const FVector& PointCm) const;

    /**
     * Where a ball of RadiusCm moving from Start to End (world cm) first gets wet: its lowest point below a surface,
     * inside that surface's outline. Fraction (0-1) of the move and the volume's handle; unset when it stays dry or
     * starts wet.
     */
    TOptional<TPair<float, int32>> FindEntry(const FVector& Start, const FVector& End, double RadiusCm) const;

    /**
     * How deep (cm) a ball of RadiusCm centred at PointCm has its lowest point under water, 0 to its diameter, with the
     * handle of that water; 0 and INDEX_NONE when it is dry.
     */
    double ImmersionAt(const FVector& PointCm, double RadiusCm, int32* OutHandle = nullptr) const;

    /** Every ball's water entries and skips, for effects and rules that watch the water rather than one ball. */
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnWaterEntered, const FOpenFairwayWaterEntry&);
    FOnWaterEntered OnWaterEntered;

protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
    /** A ball of RadiusCm centred at Point has its lowest point under water: the handle of that water, else INDEX_NONE. */
    int32 WetAt(const FVector& Point, double RadiusCm) const;

    TMap<int32, FOpenFairwayWaterVolume> Volumes;
    int32 NextHandle = 1;
};
