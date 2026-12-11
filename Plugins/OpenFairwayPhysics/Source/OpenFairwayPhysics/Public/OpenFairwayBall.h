// SPDX-License-Identifier: MIT
#pragma once

#include "Engine/OverlapResult.h"
#include "GameFramework/Actor.h"
#include "OpenFairway/Obstacles.h"
#include "OpenFairway/ShotSimulator.h"
#include "OpenFairwayTypes.h"
#include "OpenFairwayWater.h"
#include "OpenFairwayBall.generated.h"

class UPhysicalMaterial;
class UStaticMeshComponent;
struct FHitResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOpenFairwayBallLanded, const FOpenFairwayShotResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOpenFairwayBallAtRest, const FOpenFairwayShotResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOpenFairwayBallHoled, const FOpenFairwayShotResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnOpenFairwayBallEnteredWater, const FOpenFairwayWaterEntry&, Entry);

/**
 * A golf ball driven by the OpenFairway core. Chaos only answers queries: sphere sweeps and line traces find
 * contacts, normals and surfaces, while flight, bounce, roll and rest come from the OpenFairway equations at 120 Hz.
 * The ball does not simulate as a Chaos rigid body, so the two never compete for the same motion. The implementation
 * is split by concern across OpenFairwayBall*.cpp.
 */
UCLASS(Blueprintable)
class OPENFAIRWAYPHYSICS_API AOpenFairwayBall : public AActor
{
    GENERATED_BODY()

public:
    AOpenFairwayBall();
    /** Optional SI diagnostic callback, disabled by default. */
    OpenFairway::FPhysicsTrace DiagnosticTrace;

    /** Launches from the current position, snapped to the ground beneath it. Returns false for invalid launch data. */
    UFUNCTION(BlueprintCallable, Category = "OpenFairway")
    bool Launch(const FOpenFairwayLaunch& LaunchData);

    /** Stops the ball and places it on the ground at Location. A shot still moving ends as a safety stop where it was. */
    UFUNCTION(BlueprintCallable, Category = "OpenFairway")
    void PlaceAt(const FVector& Location);

    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    EOpenFairwayBallState GetBallState() const { return BallState; }

    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    bool IsMoving() const { return BallState != EOpenFairwayBallState::Rest; }

    /** The current or last shot; false before the first launch. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    bool GetShotResult(FOpenFairwayShotResult& OutResult) const;

    /** The current or last shot without a copy, for per-frame readers; defaults before the first launch. */
    const FOpenFairwayShotResult& GetResult() const { return Result; }

    /** Number of the current or last shot; 0 before the first launch. */
    int32 GetShotNumber() const { return Result.ShotNumber; }

    /**
     * Where the 120 Hz simulation has the ball. The actor is shown between the last two steps while it moves, so
     * every frame advances it; at rest the two agree.
     */
    FVector GetSimulatedLocation() const { return SimLocation; }

    /**
     * Cups the ball can drop into: world positions of each cup's centre at the surface. A ball rolling over a cup
     * slowly enough, or landing inside it, is holed (OpenFairway::CupCapture); it sinks into the cup, comes to rest
     * there and reports bHoled. A rolling ball too fast for its line crosses the open cup instead: it dips, strikes the
     * lip and hops over it, or hits the back of the cup and drops.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenFairway|Cup")
    void SetCupLocations(const TArray<FVector>& Locations);

    /** Registers cups on arbitrary surfaces. Invalid positions are ignored; invalid normals use world up. */
    UFUNCTION(BlueprintCallable, Category = "OpenFairway|Cup")
    void SetCups(const TArray<FOpenFairwayCup>& InCups);

    UFUNCTION(BlueprintPure, Category = "OpenFairway|Cup")
    const TArray<FOpenFairwayCup>& GetCups() const { return Cups; }

    UFUNCTION(BlueprintPure, Category = "OpenFairway|Cup")
    const TArray<FVector>& GetCupLocations() const { return CupLocations; }

    /** True from a cup capture until the ball is placed or launched again. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Cup")
    bool IsHoled() const { return bHoled; }

    /** Seconds a holed ball takes to sink into the cup. */
    static constexpr float HoleDropSeconds = 0.35f;

    /**
     * True from the moment the ball plunges into water (UOpenFairwayWaterSubsystem) until it is placed or launched
     * again. It sinks under OpenFairway::Water until the bed stops it or it has sunk long enough, then rests there.
     */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Water")
    bool IsInWater() const { return bInWater; }

    /** Where the ball plunged in (world cm), at the surface; meaningful while IsInWater. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Water")
    FVector GetWaterEntryLocation() const { return Result.WaterEntryLocation; }

    /** Height (world Z, cm) of the water the ball is in; meaningful while IsInWater. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Water")
    float GetWaterLevelCm() const { return static_cast<float>(WaterLevelCm); }

    /** Ball speed in m/s. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    float GetSpeed() const { return Velocity.Size(); }

    /**
     * The surface for a contact, first match wins: a "OpenFairway.Surface.<Name>" tag on the component (an explicit
     * override), an UOpenFairwayPhysicalMaterial (the hit's, else the component's simple-collision material), a tag
     * on the component's actor, else DefaultSurface.
     */
    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    EOpenFairwaySurface ResolveSurface(const UPrimitiveComponent* Component, const UPhysicalMaterial* PhysicalMaterial = nullptr) const;

    /** The tag that assigns a surface, such as "OpenFairway.Surface.Green". */
    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    static FName GetSurfaceTag(EOpenFairwaySurface Surface);

    /**
     * The tag ("OpenFairway.Obstacle") that marks an upright obstacle such as a tree trunk, on the component or its
     * actor. The ball deflects off it sideways, never lands or rests on it, and ground probes look through it.
     */
    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    static FName GetObstacleTag();

    static bool IsObstacle(const UPrimitiveComponent* Component);

    /**
     * Velocity after hitting an obstacle, in the OpenFairway frame (Y up). The ball reflects off the horizontal
     * part of Normal and keeps ObstacleRestitution of its speed. On any upward-facing contact it leaves at
     * ObstacleEscapeMps or more, so it cannot settle there: along the contact's horizontal normal on a rim, or along
     * AwayFromObstacle (its horizontal offset from the obstacle's axis) on a near-flat top.
     */
    static FVector3f ResolveObstacleHit(const FVector3f& Velocity, const FVector3f& Normal, const FVector3f& AwayFromObstacle);

    static constexpr float ObstacleRestitution = OpenFairway::Obstacles::ObstacleRestitution;
    static constexpr float ObstacleEscapeMps = OpenFairway::Obstacles::ObstacleEscapeMps;

    /**
     * The tag ("OpenFairway.Canopy") that marks foliage, such as a tree's branches and leaves, on the component or
     * its actor. Give it an overlap (never blocking) response on TraceChannel: a ball in the air inside it is slowed
     * and turned slightly by ResolveCanopyDrag, and it is never a contact or the ground.
     */
    UFUNCTION(BlueprintPure, Category = "OpenFairway")
    static FName GetCanopyTag();

    static bool IsCanopy(const UPrimitiveComponent* Component);

    /** Fraction of speed and spin kept after PathM metres of canopy: exp(-PathM / CanopyDecayLengthM). */
    static float CanopySpeedFactor(float PathM);

    /**
     * Velocity after PathM metres through canopy, in the OpenFairway frame. Speed scales by CanopySpeedFactor, so
     * many short steps lose as much as one long one. The direction turns by a seeded angle of at most
     * CanopyDeflectionDegPerSqrtM * sqrt(PathM), so a shot repeated with the same seeds takes the same path.
     */
    static FVector3f ResolveCanopyDrag(const FVector3f& Velocity, float PathM, uint32 Seed);

    static constexpr float CanopyDecayLengthM = OpenFairway::Obstacles::CanopyDecayLengthM;
    static constexpr float CanopyDeflectionDegPerSqrtM = OpenFairway::Obstacles::CanopyDeflectionDegPerSqrtM;

    /** The wind in world space (X downrange, Y right, Z up), m/s, at its reference height (the authored speed). */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Air")
    FVector GetWindVelocityMps() const;

    /** The wind in world space at HeightM above the ground, m/s; a moving shot keeps its launch wind. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Air")
    FVector GetWindVelocityAtHeightMps(float HeightM) const;

    /** Air density from the ball's air settings, kg/m^3. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Air")
    float GetAirDensityKgM3() const;

    /** Height (m) at which WindSpeedMph is measured; 0 is uniform wind. A moving shot keeps its launch value. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Air")
    float GetWindReferenceHeightM() const;

    /** Roughness length (m) of the ground the wind blows over. A moving shot keeps its launch value. */
    UFUNCTION(BlueprintPure, Category = "OpenFairway|Air")
    float GetWindRoughnessM() const;

    /** Headless prediction of a launch on flat ground of one surface, using this ball's air and profile. */
    OpenFairway::FShotSimulationResult PredictShot(const FOpenFairwayLaunch& LaunchData, EOpenFairwaySurface Surface) const;

    static OpenFairway::FLaunchData ToLaunchData(const FOpenFairwayLaunch& LaunchData);

    /** Rotation that rolls a ball of RadiusCm without slipping through DeltaCm along ground facing Up, capped at MaxAngleRad. */
    static FQuat ComputeRollRotation(const FVector& DeltaCm, const FVector& Up, float RadiusCm, float MaxAngleRad);

    /** Ball profile (calibrated defaults); changes apply from the next launch. Its green stimp comes from GreenStimpFeet. */
    OpenFairway::FBallPhysicsProfile Profile;

    UPROPERTY(BlueprintAssignable, Category = "OpenFairway")
    FOnOpenFairwayBallLanded OnBallLanded;

    UPROPERTY(BlueprintAssignable, Category = "OpenFairway")
    FOnOpenFairwayBallAtRest OnBallAtRest;

    /** The moment a cup captures the ball; OnBallAtRest follows once it has sunk in. */
    UPROPERTY(BlueprintAssignable, Category = "OpenFairway|Cup")
    FOnOpenFairwayBallHoled OnBallHoled;

    /**
     * The ball reached water: it skipped off (Entry.bSkipped) and flies on, or it plunged in, sinks, and OnBallAtRest
     * follows. UOpenFairwayWaterSubsystem::OnWaterEntered reports the same for every ball.
     */
    UPROPERTY(BlueprintAssignable, Category = "OpenFairway|Water")
    FOnOpenFairwayBallEnteredWater OnBallEnteredWater;

    /** Flagstick radius; a holed ball settles beside the pole. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Cup", meta = (ClampMin = "0"))
    float PoleRadiusCm = 1.25f;

    /** Surface used where no surface tag is found. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway")
    EOpenFairwaySurface DefaultSurface = EOpenFairwaySurface::Fairway;

    /**
     * Speed of every green as a stimp reading in feet (8-15; values outside play as the nearest end).
     * It sets only the green's constant rolling friction; applies from the next launch.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway", meta = (ClampMin = "8", ClampMax = "15"))
    float GreenStimpFeet = OpenFairway::GreenSpeed::DefaultStimpFeet;

    /**
     * Speed of every fairway as a stimp reading in feet (2.5-6.0; 4.0 is standard, values outside play as the
     * nearest end). It sets only the fairway's rolling friction; applies from the next launch.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway", meta = (ClampMin = "2.5", ClampMax = "6"))
    float FairwayStimpFeet = OpenFairway::FairwaySpeed::StandardStimpFeet;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Air")
    float TemperatureF = 75.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Air")
    float AltitudeFt = 0.0f;

    /** 0-1. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Air", meta = (ClampMin = "0", ClampMax = "1"))
    float RelativeHumidity = 0.0f;

    /** Measured station pressure in pascals (about 101325 at sea level, not hPa or psi); 0 derives it from AltitudeFt. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Air", meta = (ClampMin = "0"))
    float PressurePa = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Air", meta = (ClampMin = "0"))
    float WindSpeedMph = 0.0f;

    /** Direction the wind blows from, clockwise from the world +X target line: 0 is a headwind, 90 from the right. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Air")
    float WindFromDeg = 0.0f;

    /** Degrees to turn launches clockwise (seen from above) from the world +X target line. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway")
    float AimYawDeg = 0.0f;

    /**
     * A shot still moving after this many seconds ends as a safety stop, as the headless simulation
     * does, so a ball trapped between contacts cannot leave the shot running forever.
     */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway", meta = (ClampMin = "0.1"))
    float MaxShotSeconds = OpenFairway::ShotSimulator::DefaultMaxTimeSeconds;

    /** Channel for contact sweeps and ground traces. */
    UPROPERTY(EditAnywhere, Category = "OpenFairway")
    TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

    /** Visual scale of the ball mesh only; physics always uses the real ball size. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Presentation")
    float VisualScale = 1.0f;

    /** Turns the ball mesh as it rolls along the ground. Presentation only; flight spin is not shown. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Presentation")
    bool bVisualRoll = true;

    /** Draws the ball's path until the next launch. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Presentation")
    bool bDrawTracer = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "OpenFairway|Presentation")
    FLinearColor TracerColor = FLinearColor(1.0f, 0.85f, 0.2f);

    virtual void Tick(float DeltaSeconds) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    /**
     * Presentation hook, called before each fixed step of a moving ball with the simulated centre (cm) the step starts
     * from. The ball is always shown at or past that point, so a path drawn through these locations never runs ahead
     * of it, and it samples the flight at the simulation's rate whatever the frame rate or time dilation.
     */
    virtual void OnSimulationStep(const FVector& SimulatedLocation) {}

    UPROPERTY(VisibleAnywhere, Category = "OpenFairway")
    TObjectPtr<UStaticMeshComponent> BallMesh;

private:
    struct FGroundHit
    {
        FVector Location = FVector::ZeroVector;
        FVector3f Normal = FVector3f(0.0f, 1.0f, 0.0f);
        TWeakObjectPtr<const UPrimitiveComponent> Component;
        TWeakObjectPtr<const UPhysicalMaterial> PhysMaterial;
    };

    bool StepPhysics(float Dt);
    void ApplyCanopy(float Dt);
    void HandleCollision(const FHitResult* Hit, bool bWasOnGround, const FVector3f& PreviousVelocity);
    bool ProbeGround(FGroundHit& OutHit, float UpMeters, float DownMeters) const;
    void SnapToGround();
    /** Lifts a ball that slipped through the ground back onto it; false when the ball is not below ground. */
    bool TryRecoverToGround();
    void RecordLanding(const FVector3f& Normal);
    /**
     * Starts the drop when Location (a ball centre, or a landing contact) is captured by a cup, or a crossing when a
     * rolling ball is over a cup too fast to drop. True when the ball was holed.
     */
    bool TryCaptureInCup(const FVector& Location, bool bLanding);
    bool TryEnterCup(const FVector& Start, const FVector& End, const FVector3f& PreviousVelocity, const FVector3f& PreviousSpin, float Dt);
    /** Captures the ball into the cup at Cup (world): it stops and sinks in over HoleDropSeconds. */
    void StartHoleDrop(const FOpenFairwayCup& Cup, const TCHAR* How);
    /** One step of a crossing over the open cup (CupCapture::AdvanceCrossing) in place of the ground step and sweep. */
    bool StepCupCrossing(float Dt);
    /** Advances the crossing by Dt from the ball's state; false once it ends, holed or back on the green. */
    bool AdvanceCupCrossing(float Dt);
    void UpdateCupHeight();
    void StepHoleDrop(float DeltaSeconds);
    /**
     * When the move from Start to End gets the ball wet: a ball in the air is put at the surface and either skips off or
     * plunges in (bInWater), and the rest of the step is spent (true); a rolling ball rolls on into it (bWading, false).
     */
    bool TryEnterWater(const FVector& Start, const FVector& End, const FVector3f& PreviousVelocity, const FVector3f& PreviousSpin);
    /** One step under water in place of flight or roll; false once it rests on the bed or has sunk long enough. */
    bool StepUnderwater(float Dt);
    /**
     * After a ground step: a ball rolling in shallow water feels the water's drag and buoyancy on the part of it that is
     * under, and sinks (bInWater) once all of it is. True when it went under this step.
     */
    bool UpdateWading(float Dt);
    /** The current (core frame, m/s) of the water the ball is in; still when there is none. */
    FVector3f FlowHere() const;
    void ApplyVisualRoll(const FVector& FrameDelta);
    void SetSurface(EOpenFairwaySurface Surface);
    /** Moves the actor, the ball as shown, without touching the simulated position. */
    void PresentAt(const FVector& Location);
    /** Takes a move made from outside (SetActorLocation from a Blueprint, the editor or a test) into the simulation. */
    void AdoptExternalMove();
    /** Shows the ball where it landed before listeners read its location. */
    void BroadcastLanded();
    void EnterRest();
    void UpdateResult();
    void AddTracerPoint(bool bForce);
    void ClearTracer();
    OpenFairway::FAirConditions GetAirConditions() const;
    /** The shot's air while it moves, else the air settings now. */
    OpenFairway::FFlightEnvironment GetAirEnvironment() const;
    /** SimLocation's offset from the shot's start, OpenFairway frame (m). */
    FVector3f CoreOffset() const;
    /** The ball centre in the OpenFairway frame (m), measured from the launch ground: ShotStart is the centre, one radius up. */
    FVector3f CorePosition() const;

    EOpenFairwayBallState BallState = EOpenFairwayBallState::Rest;
    /** World position (cm) the physics steps from; the actor only follows it. Taken from the actor at launch from rest. */
    FVector SimLocation = FVector::ZeroVector;
    /** SimLocation before the latest step, for showing the ball between steps. */
    FVector PreviousSimLocation = FVector::ZeroVector;
    /** Where this ball last put its actor; an actor found elsewhere was moved from outside. */
    FVector PresentedLocation = FVector::ZeroVector;
    /** OpenFairway frame (+X downrange, +Y up, +Z right), m/s and rad/s. */
    FVector3f Velocity = FVector3f::ZeroVector;
    FVector3f Omega = FVector3f::ZeroVector;
    FVector3f FloorNormal = FVector3f(0.0f, 1.0f, 0.0f);
    bool bOnGround = false;
    EOpenFairwaySurface CurrentSurface = EOpenFairwaySurface::Fairway;
    float RolloutImpactSpinRpm = 0.0f;
    /** Share of the struck-along-the-ground grass drag this shot rolls with (0 unless it was launched into the ground). */
    float StruckWeight = 0.0f;
    float SubstepAccumulator = 0.0f;
    /** Physics steps since launch; seeds canopy deflection so a repeated shot takes the same path. */
    uint32 ShotStep = 0;

    OpenFairway::FResolvedShotParams ShotParams;
    OpenFairway::FSurfaceSettings SurfaceSettings;
    FVector ShotStart = FVector::ZeroVector;
    /** Horizontal shot direction in the OpenFairway frame. */
    FVector3f ShotDirection = FVector3f(1.0f, 0.0f, 0.0f);
    FOpenFairwayShotResult Result;
    bool bHasShot = false;

    TArray<FVector> CupLocations;
    TArray<FOpenFairwayCup> Cups;
    /** The cup (world) a ball too fast to drop is crossing, off the green's collision until it is out or holed. */
    TOptional<FOpenFairwayCup> CrossingCup;
    TOptional<FOpenFairwayCup> MeasuredCup;
    /** Horizontal speed the current crossing started at, for its log. */
    float CrossingEntrySpeed = 0.0f;
    bool bHoled = false;
    /** The sink animation runs while this is non-negative. */
    float HoleDropElapsed = -1.0f;
    FVector HoleDropFrom = FVector::ZeroVector;
    FVector HoleDropTo = FVector::ZeroVector;

    /** Plunged into water this shot: it sinks under WaterParams and never flies or rolls again until placed or launched. */
    bool bInWater = false;
    /** Rolling with part of it under water: the ground step goes on, with the water's drag and buoyancy. */
    bool bWading = false;
    /** The registry handle of the water it is in, for the water's current. */
    int32 WaterHandle = INDEX_NONE;
    float SubmergedS = 0.0f;
    double WaterLevelCm = 0.0;
    /** Lowest the ball sinks (world Z of its centre, cm) where no bed stops it first. */
    double WaterFloorCm = 0.0;
    OpenFairway::Water::FWaterParams WaterParams;

    FVector LastTracerPoint = FVector::ZeroVector;
    uint32 TracerBatchId = 0;

    /** Reused by every in-flight substep's canopy query. */
    TArray<FOverlapResult> CanopyOverlaps;
};
