// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenGolfWaterEffects.generated.h"

class UNiagaraComponent;
class UNiagaraSystem;
struct FOpenFairwayWaterEntry;

/**
 * The drops a ball throws up as it meets water, in world centimetres and seconds. A plunge raises a crown of drops
 * around the hole it opens, then the column of water that closes it (a Worthington jet) rises from the middle; a skip
 * throws a smaller spray ahead, along the ball's path. Faster balls throw more drops, faster. FXS_WaterSplash flies them
 * (glassy drops under gravity and air drag, gone where they fall back through the surface) and spreads the rings.
 */
namespace OpenGolfSplash
{
    /** Gravity and air drag the drops fly under, as FXS_WaterSplash flies them. */
    constexpr double GravityCmS2 = 981.0;
    constexpr double DropDragPerS = 0.6;

    struct FShape
    {
        /** Crown drops and their fastest launch speed (cm/s; each drop leaves at 60 to 100% of it, 55-80 deg up). */
        int32 CrownCount = 0;
        float CrownSpeedCmS = 0.0f;
        /** Jet drops and the first one's speed (cm/s), straight up, leaving 0.12 s after the entry. */
        int32 JetCount = 0;
        float JetSpeedCmS = 0.0f;
        /** Skip spray drops and their fastest speed (cm/s; 40 to 100% of it, 15-40 deg up, fanned about the path). */
        int32 SprayCount = 0;
        float SpraySpeedCmS = 0.0f;
        /** The rings' size and strength, 0 to 1: larger for a faster ball, a skip's touch lighter. */
        float RingScale = 0.0f;
    };

    /** The splash of a ball meeting water at SpeedMps; a plunge, or a skip off the surface. */
    OPENGOLFCOURSE_API FShape ShapeFor(float SpeedMps, bool bSkipped);

    /** How high (cm) a drop launched at SpeedCmS, ElevationDeg above the surface, rises under gravity and air drag. */
    OPENGOLFCOURSE_API double RiseCm(double SpeedCmS, double ElevationDeg);

    /** Seconds until that drop is back at the surface. */
    OPENGOLFCOURSE_API double FlightS(double SpeedCmS, double ElevationDeg);
}

/**
 * Splashes for every ball that meets water in a game world (UOpenFairwayWaterSubsystem::OnWaterEntered): FXS_WaterSplash
 * at the surface where it went in, given the shape (OpenGolfSplash::ShapeFor) and the direction the ball travelled.
 */
UCLASS()
class OPENGOLFCOURSE_API UOpenGolfWaterEffects : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** The splash for one entry. */
    void HandleEntry(const FOpenFairwayWaterEntry& Entry);

    /** FXS_WaterSplash, the splash every entry spawns. */
    static constexpr const TCHAR* SplashSystemPath = TEXT("/OpenGolfCourse/Water/FXS_WaterSplash.FXS_WaterSplash");

    /** The last splash spawned, while it plays. */
    UNiagaraComponent* GetLastSplash() const { return LastSplash.Get(); }

    /** Splashes spawned in this world. */
    int32 GetSplashCount() const { return Splashes; }

protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
    UPROPERTY(Transient)
    TObjectPtr<UNiagaraSystem> SplashSystem;

    TWeakObjectPtr<UNiagaraComponent> LastSplash;
    FDelegateHandle EntryHandle;
    int32 Splashes = 0;
};
