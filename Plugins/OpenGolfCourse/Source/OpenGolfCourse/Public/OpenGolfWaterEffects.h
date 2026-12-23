// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "OpenGolfWaterEffects.generated.h"

class FProperty;
class FStructProperty;
class UFunction;
class UNiagaraComponent;
class UNiagaraSystem;
struct FOpenFairwayWaterEntry;

/**
 * What a ball does to water as it meets it, in world centimetres and seconds.
 *
 * A plunge raises a crown of drops and fine spray around the hole it opens, leaning the way the ball travels; then the
 * column of water that closes the hole (a Worthington jet) rises from the middle. A fast ball also throws a faint
 * mist. The drops fall back over the next second and each makes its own small rings, and the air the ball dragged
 * down comes up as a pale, frothy patch. A skip throws a smaller spray ahead, along the ball's path. FXS_WaterSplash
 * flies and draws the drops, spray, mist and froth.
 *
 * The rings are the water's own: the Water plugin's ripple simulation (BP_FluidSim_01) moves the surface, so they
 * reflect and refract as the rest of the pond does and ride on its waves. An impulse the size of the hole the ball
 * opens starts them; a weaker one downrange stretches them the way an oblique ball carries the hole; the falling
 * drops' splashes follow, timed to land when and where FXS_WaterSplash's drops do.
 */
namespace OpenGolfSplash
{
    /**
     * Gravity and air drag the drops fly under, as FXS_WaterSplash flies them: course_water.py builds it from the
     * course_constants.py copies (GRAVITY_CM_S2, DROP_DRAG_PER_S), which test_course_constants.py checks.
     */
    constexpr double GravityCmS2 = 981.0;
    constexpr double DropDragPerS = 0.6;
    constexpr double BallRadiusCm = 2.1335;
    /** Below this a ball slips in without a splash: the water only ripples. */
    constexpr float SplashMinMps = 1.5f;

    struct FShape
    {
        /** Crown drops and their fastest launch speed (cm/s; each drop leaves at 60 to 100% of it, 55-80 deg up). */
        int32 CrownCount = 0;
        float CrownSpeedCmS = 0.0f;
        /** How far the crown and spray lean the way the ball travels: more for a ball coming in flatter. */
        float Lean = 0.0f;
        /** Fine spray drawn as streaks on the crown's cone, faster than its drops; together they read as a pale sheet. */
        int32 FineSprayCount = 0;
        float FineSpraySpeedCmS = 0.0f;
        /** Jet drops and the first one's speed (cm/s), straight up, leaving 0.12 s after the entry. */
        int32 JetCount = 0;
        float JetSpeedCmS = 0.0f;
        /** Skip spray drops and their fastest speed (cm/s; 40 to 100% of it, 15-40 deg up, fanned about the path). */
        int32 SprayCount = 0;
        float SpraySpeedCmS = 0.0f;
        /** Faint mist puffs, thrown only by a fast plunge. */
        int32 MistCount = 0;
        /** Width of the frothy patch the ball leaves where it went in (cm). */
        float FoamCm = 0.0f;
    };

    /** The splash of a ball meeting water at SpeedMps, AngleDeg below the surface; a plunge, or a skip off it. */
    OPENGOLFCOURSE_API FShape ShapeFor(float SpeedMps, bool bSkipped, float AngleDeg = 45.0f);

    /** How high (cm) a drop launched at SpeedCmS, ElevationDeg above the surface, rises under gravity and air drag. */
    OPENGOLFCOURSE_API double RiseCm(double SpeedCmS, double ElevationDeg);

    /** Seconds until that drop is back at the surface. */
    OPENGOLFCOURSE_API double FlightS(double SpeedCmS, double ElevationDeg);

    /** How far (cm) from where it left that drop comes down. */
    OPENGOLFCOURSE_API double RangeCm(double SpeedCmS, double ElevationDeg);

    /** The rings a ball starts, as the plugin's ripple simulation takes them. */
    struct FRipple
    {
        /** The hole the ball opens: its radius (cm) and how hard it pushes the surface. */
        float RadiusCm = 0.0f;
        float Strength = 0.0f;
        /** A second, weaker push this far downrange (cm), where an oblique or skipping ball carries the hole; 0 for none. */
        float TrailCm = 0.0f;
        float TrailStrength = 0.0f;
        /**
         * The crown's and jet's drops falling back: the radius about the entry they land within (cm), when the first
         * lands and for how long they keep landing (s after the entry), how many land per square metre, and how hard
         * each splash is. 0 radius for none.
         */
        float DropRadiusCm = 0.0f;
        float DropStartS = 0.0f;
        float DropLifeS = 0.0f;
        float DropsPerM2 = 0.0f;
        float DropStrength = 0.0f;
    };

    /** The rings of a ball meeting water at SpeedMps, AngleDeg below the surface; a gentle one only ripples. */
    OPENGOLFCOURSE_API FRipple RippleFor(float SpeedMps, bool bSkipped, float AngleDeg);

    /** The same, given the plunge's splash (ShapeFor(SpeedMps, false, AngleDeg)) already worked out; a skip or a gentle entry does not use it. */
    OPENGOLFCOURSE_API FRipple RippleFor(float SpeedMps, bool bSkipped, float AngleDeg, const FShape& Plunge);
}

/**
 * The Water plugin's ripple simulation (BP_FluidSim_01), set up for a golf pond: still, not following the player, run
 * at a fixed rate, and moved to wherever a ball goes in. The ripples spread at about 0.36 m/s (cells per step times
 * steps per second) and fade over about five seconds.
 */
namespace OpenGolfRippleSim
{
    /** The simulated square (cm) and its cells a side: 1.6 cm a cell. */
    constexpr float WorldSizeCm = 1600.0f;
    constexpr int32 Resolution = 1024;
    /** Steps a second: the waves move a fixed share of a cell each step, so this sets their speed. */
    constexpr float StepsPerS = 45.0f;
    constexpr float TravelSpeed = 0.7f;
    constexpr float Damping = 0.02f;
    /** Seconds without a new push before it stops simulating: the rings are gone by then. */
    constexpr float IdleAfterS = 6.0f;
    /**
     * IdleAfterS as the simulation counts it ('Frames until Simulation Idle'): in rendered frames, whatever its own step
     * rate, so at FrameRate (held to 30-240 fps). Set when it is placed and again at each entry, at the rate play runs.
     */
    OPENGOLFCOURSE_API int32 IdleFrames(double FrameRate);
    /** How long each push lasts (s): long enough for two steps whatever the frame rate. */
    constexpr float ImpulseLifeS = 0.06f;
    /** An entry this far from the square's middle (cm) moves it there; one moved this far also clears the old rings. */
    constexpr float RecentreCm = 300.0f;
    constexpr float ClearCm = 600.0f;

    /** The class, the function that starts rings and the one that clears them (functions matched as fields are). */
    inline constexpr const TCHAR* ClassPath = TEXT("/Water/FluidSimulation/Blueprints/BP_FluidSim_01.BP_FluidSim_01_C");
    inline constexpr const TCHAR* ImpulseFunctionName = TEXT("ApplyFluidForceImpulse");
    inline constexpr const TCHAR* ClearFunctionName = TEXT("ClearRTs");

    /**
     * The fields this sets, by name without spaces or case: the plugin's Blueprint fields have spaces in the editor and
     * none in a packaged game. Each enum indexes its names and FBinding's properties.
     */
    enum class ESetting : int32 { FollowPlayer, FixedTimeStep, VirtualFPS, SimulationWorldSize, Resolution, TravelSpeed, Damping,
        FramesUntilSimulationIdle, GridCenter, Count };
    inline constexpr const TCHAR* SettingNames[] = {TEXT("FollowPlayer"), TEXT("FixedTimeStep"), TEXT("VirtualFPS"),
        TEXT("SimulationWorldSize"), TEXT("Resolution"), TEXT("TravelSpeed"), TEXT("Damping"), TEXT("FramesUntilSimulationIdle"),
        TEXT("GridCenter")};
    /** The impulse struct the function takes. */
    enum class EImpulse : int32 { WorldPosition, ForceRadius, ForceStrength, Lifetime, StrengthOverLifePower, TimedWaterDropSplashes, Count };
    inline constexpr const TCHAR* ImpulseNames[] = {TEXT("WorldPosition"), TEXT("ForceRadius"), TEXT("ForceStrength"), TEXT("Lifetime"),
        TEXT("StrengthOverLifePower"), TEXT("TimedWaterDropSplashes")};
    /** The impulse's timed drop splashes. */
    enum class EDrop : int32 { EnableWaterDropsEffect, EffectRadius, Strength, WaterDropsPerSquareMeter, StartTimeOffset, Lifetime,
        StrengthOverLifePower, Count };
    inline constexpr const TCHAR* DropNames[] = {TEXT("EnableWaterDropsEffect"), TEXT("EffectRadius"), TEXT("Strength"),
        TEXT("WaterDropsPerSquareMeter"), TEXT("StartTimeOffset"), TEXT("Lifetime"), TEXT("StrengthOverLifePower")};
    static_assert(UE_ARRAY_COUNT(SettingNames) == static_cast<int32>(ESetting::Count));
    static_assert(UE_ARRAY_COUNT(ImpulseNames) == static_cast<int32>(EImpulse::Count));
    static_assert(UE_ARRAY_COUNT(DropNames) == static_cast<int32>(EDrop::Count));

    /** The simulation's function and fields, looked up once (Bind) and kept while its class is loaded. */
    struct FBinding
    {
        UFunction* Impulse = nullptr;
        /** ClearRTs, if the class still has it without parameters; the old rings then wrap rather than clear. */
        UFunction* Clear = nullptr;
        const FStructProperty* Param = nullptr;
        FProperty* Settings[static_cast<int32>(ESetting::Count)] = {};
        FProperty* ImpulseFields[static_cast<int32>(EImpulse::Count)] = {};
        FProperty* DropFields[static_cast<int32>(EDrop::Count)] = {};

        FProperty* operator[](ESetting Field) const { return Settings[static_cast<int32>(Field)]; }
        FProperty* operator[](EImpulse Field) const { return ImpulseFields[static_cast<int32>(Field)]; }
        FProperty* operator[](EDrop Field) const { return DropFields[static_cast<int32>(Field)]; }
    };

    /** A struct's field, or a class's function, by its name without spaces or case. */
    OPENGOLFCOURSE_API FProperty* FindField(const UStruct* Struct, const TCHAR* Name);
    OPENGOLFCOURSE_API UFunction* FindFunction(const UClass* Class, const TCHAR* Name);

    /** Looks up every function and field this uses on SimClass; false, with what is missing or of another type, if any is. */
    OPENGOLFCOURSE_API bool Bind(const UClass* SimClass, FBinding& Out, TArray<FString>& Missing);
}

/**
 * Splashes and rings for every ball that meets water in a game world (UOpenFairwayWaterSubsystem::OnWaterEntered):
 * FXS_WaterSplash at the surface where it went in, given the shape (OpenGolfSplash::ShapeFor), the direction the ball
 * travelled and the wind, and the impulses (OpenGolfSplash::RippleFor) that start the rings in the plugin's ripple
 * simulation, which it places in a level with water when play begins.
 */
UCLASS()
class OPENGOLFCOURSE_API UOpenGolfWaterEffects : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void OnWorldBeginPlay(UWorld& World) override;

    /** The splash and rings for one entry. */
    void HandleEntry(const FOpenFairwayWaterEntry& Entry);

    /** FXS_WaterSplash, the splash every entry spawns. */
    static constexpr const TCHAR* SplashSystemPath = TEXT("/OpenGolfCourse/Water/FXS_WaterSplash.FXS_WaterSplash");

    /** The last splash spawned, while it plays. */
    UNiagaraComponent* GetLastSplash() const { return LastSplash.Get(); }

    /** Splashes spawned in this world. */
    int32 GetSplashCount() const { return Splashes; }

    /** The ripple simulation, once placed; and the impulses handed to it. */
    AActor* GetRippleSim() const { return RippleSim.Get(); }
    int32 GetRippleCount() const { return Ripples; }

    /**
     * Places the ripple simulation now; play does it when it begins in a level with water. An entry never places it:
     * the simulation hands its surface to the water bodies only as it begins play, so one placed then would draw nothing.
     * Loading and binding it is tried once: a game without it, or with a plugin that changed it, splashes without rings.
     */
    AActor* EnsureRippleSim();

protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
    /** Starts the rings of one entry; false if the simulation is not placed. */
    bool Ripple(const FOpenFairwayWaterEntry& Entry, const FVector& Direction, const OpenGolfSplash::FRipple& Shape);

    UPROPERTY(Transient)
    TObjectPtr<UNiagaraSystem> SplashSystem;

    /** Kept loaded, so the binding's properties stay valid. */
    UPROPERTY(Transient)
    TObjectPtr<UClass> RippleSimClass;

    OpenGolfRippleSim::FBinding RippleBinding;
    TWeakObjectPtr<AActor> RippleSim;
    TWeakObjectPtr<UNiagaraComponent> LastSplash;
    FDelegateHandle EntryHandle;
    int32 Splashes = 0;
    int32 Ripples = 0;
    /** The ripple simulation would not load or bind: not tried again in this world. */
    bool bRippleSimUnavailable = false;
};
