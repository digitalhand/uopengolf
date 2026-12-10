// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenGolfWaterWaves.generated.h"

class AOpenGolfWaterBody;
class AWaterBodyLake;

/** How wind of one speed and direction moves a pond's water. */
struct OPENGOLFCOURSE_API FOpenGolfPondWaves
{
    /** No waves at all: the plugin lake has none, and its surface ripples are nearly gone. */
    bool bCalm = true;
    /** Share of the water material's full surface ripple to show, 0 to 1. */
    double RippleScale = 0.0;
    /** Significant wave height (cm) and the peak wavelength (cm) of the wind sea over the fetch. */
    double HeightCm = 0.0;
    double WavelengthCm = 0.0;
    /** Direction the waves travel, the wind's (degrees, world, 0 along +X). */
    double DirectionDeg = 0.0;

    /** Below this wind the water is calm (m/s at the reference height). */
    static constexpr double CalmMps = 0.5;
    /** At and above this wind the surface shows its full ripple (m/s). */
    static constexpr double FullRippleMps = 9.0;

    /**
     * The wind sea on a pond: fetch-limited JONSWAP growth for wind SpeedMps (at 10 m) blowing across FetchCm of water.
     * Significant height Hs = 0.0016 U^2/g sqrt(gF/U^2); peak frequency fp = 3.5 g/U (gF/U^2)^-0.33; deep-water
     * wavelength g / (2 pi fp^2).
     */
    static FOpenGolfPondWaves ForWind(const FVector2D& WindMps, double FetchCm);
};

/**
 * The plugin lakes' waves follow the course wind (UOpenGolfWindSubsystem): flat water with no wind, ripples that grow
 * with it, and small Gerstner waves running downwind once it blows. Each lake gets its own waves for its own fetch. It
 * sets the lake material's surface ripple through the lake's material instance.
 */
UCLASS()
class OPENGOLFCOURSE_API UOpenGolfWaterWaves : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
    virtual void OnWorldBeginPlay(UWorld& World) override;

    /** Sets every lake in the world to the current wind. */
    void Apply();
    /** Sets one lake to WindMps. */
    static void ApplyTo(AWaterBodyLake& Lake, const FVector2D& WindMps);

    /** Sets a water body's lakes to WindMps (m/s, in plan) until the wind next changes: to preview the water in a wind. */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Water")
    static void PreviewWind(AOpenGolfWaterBody* Body, FVector2D WindMps);

    /** The water material's surface ripple parameters that the wind scales. */
    static const TArray<FName>& RippleParameters();

private:
    FDelegateHandle WindChanged;
};
