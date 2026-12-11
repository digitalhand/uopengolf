// SPDX-License-Identifier: MIT
#pragma once

#include "OpenFairwayBall.h"
#include "UOpenGolfBall.generated.h"

class UProceduralMeshComponent;
class UMaterialInstanceDynamic;

/** One camera-facing tracer ribbon; the ball rotates a fixed pool between current and history. */
USTRUCT()
struct FUOpenGolfTrailRibbon
{
    GENERATED_BODY()
    UPROPERTY()
    TObjectPtr<UProceduralMeshComponent> Mesh;
    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> Material;
    /** The ball's path: samples from the simulation steps, then, while bLiveHead, the ball as shown this frame. */
    TArray<FVector> Points;
    /** Points smoothed, then with sharp corners rounded: the path the ribbon is drawn along. */
    TArray<FVector> Smoothed;
    TArray<FVector> Display;
    TArray<FVector> Vertices;
    TArray<int32> Indices;
    TArray<FVector2D> UVs;
    FVector LastEye = FVector::ZeroVector;
    FLinearColor AppliedColor = FLinearColor::Transparent;
    int32 MeshPointCount = 0;
    /** First index of Points changed since Smoothed was made; INDEX_NONE when it is up to date. */
    int32 FirstDirty = INDEX_NONE;
    int32 RoundedPasses = INDEX_NONE;
    float RoundedMaxTurnDeg = -1;
    float LastWidth = 0;
    float LastMinWidthPerDistance = 0;
    float AppliedOpacity = -1;
    bool bVisible = true;
    bool bLiveHead = false;
    /** Display changed since the vertices were last built. */
    bool bDisplayChanged = false;
    int32 ShotNumber = INDEX_NONE;
};

/** Game-owned presentation; the physics plugin stays independent of project assets. */
UCLASS()
class UOPENGOLF_API AUOpenGolfBall : public AOpenFairwayBall
{
    GENERATED_BODY()
public:
    AUOpenGolfBall();
    virtual void Tick(float DeltaSeconds) override;
    void ResetShotTrail();
    void StartShotTrail();
    /** Removes the finished-shot tracers; the auto re-tee keeps them. */
    void ClearShotTrailHistory();
    /**
     * Whether a finished shot stays on as a history tracer. Training keeps them; a course round does not, so its tracer
     * fades out as the ball slows and is gone at rest. Turning it off clears the history now.
     */
    void SetKeepsShotHistory(bool bKeep);
    bool KeepsShotHistory() const { return bKeepShotHistory; }
    /**
     * The ball's contact channel, "GolfBall" in Config/DefaultEngine.ini. Ground and obstacles block it and canopy
     * overlaps it, as they do Visibility, but camera and UI traces no longer decide what the ball hits.
     */
    static constexpr ECollisionChannel ContactChannel = ECC_GameTraceChannel1;
    static constexpr FColor HistoryTracerOrange{255, 165, 0};
    static constexpr int32 MaxHistoryTrails = 2;
    /** Regulation ball; the visual mesh is scaled to it, and the simulated centre rides this radius above the ground. */
    static constexpr float BallDiameterCm = 4.267f;
    static constexpr float BallRadiusCm = BallDiameterCm * 0.5f;
    /** Closest spacing of the tracer's samples along the path. */
    static constexpr float TrailSampleSpacingCm = 25.0f;
    /** How far the ribbon's lower edge stays above the ball's lowest point. */
    static constexpr float TrailGroundClearanceCm = 0.5f;

    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer", meta = (ClampMin = "0.1"))
    float TrailWidthCm = 3.0f;
    /** Minimum width as a fraction of camera distance, so far parts stay visible (0.004 is about 2 px at 1080p and 90 degree FOV). */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer", meta = (ClampMin = "0"))
    float TrailMinWidthPerDistance = 0.004f;
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer", meta = (ClampMin = "0", ClampMax = "1"))
    float TrailOpacity = 0.35f;
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer", meta = (ClampMin = "0.1"))
    float TrailFadeSpeedMps = 5.0f;
    /**
     * Neighbour-averaging passes over the path's samples. More passes round bounces and deflections over a longer
     * stretch (8 spreads a bounce over about a metre) and flatten ground jitter; a flight arc barely changes.
     */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer", meta = (ClampMin = "0", ClampMax = "32"))
    int32 TrailRoundingPasses = 8;
    /** After smoothing, a corner that still turns more than this is split until it no longer does. */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer", meta = (ClampMin = "1", ClampMax = "45"))
    float TrailMaxTurnDeg = 10.0f;

    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer")
    FLinearColor HistoryTrailColor = FLinearColor::FromSRGBColor(HistoryTracerOrange);
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Tracer", meta = (ClampMin = "0", ClampMax = "1"))
    float HistoryTrailOpacity = 0.55f;

    float GetTrailOpacity() const { return CurrentOpacity; }
    int32 GetTrailPointCount() const { return Ribbons[CurrentRibbon].Points.Num(); }
    int32 GetHistoryTrailCount() const { return HistoryRibbons.Num(); }
    /** Shot number of a history tracer, newest first. */
    int32 GetHistoryTrailShotNumber(int32 Index) const;
    /** A history tracer's samples, newest tracer first; empty when there is none. */
    TConstArrayView<FVector> GetHistoryTrailSamples(int32 Index) const;
    /** The rounded path a history tracer is drawn along, newest tracer first; empty when there is none. */
    TConstArrayView<FVector> GetHistoryTrailPath(int32 Index) const;

protected:
    virtual void BeginPlay() override;
    virtual void OnSimulationStep(const FVector& SimulatedLocation) override;

private:
    void ClearRibbon(FUOpenGolfTrailRibbon& Ribbon);
    /** Adds a sample at least TrailSampleSpacingCm past the last, or with bFinal the ball's resting place. */
    void AddTrailSample(FUOpenGolfTrailRibbon& Ribbon, const FVector& Location, bool bFinal);
    /** Ends the ribbon at the ball as shown this frame, between the simulation's samples. */
    void SetTrailHead(FUOpenGolfTrailRibbon& Ribbon, const FVector& Location);
    /** Where the trail is at for a ball at BallLocation: the water entry once the ball is under the surface. */
    FVector TrailLocation(const FVector& BallLocation) const;
    void MarkTrailChanged(FUOpenGolfTrailRibbon& Ribbon, int32 FirstChanged);
    /** Brings Smoothed and Display up to date with Points and the rounding settings. */
    void RefreshTrailPath(FUOpenGolfTrailRibbon& Ribbon);
    void ApplyRibbonLook(FUOpenGolfTrailRibbon& Ribbon, const FLinearColor& Color, float Opacity);
    void PromoteCurrentToHistory();
    void UpdateTrailGeometry(FUOpenGolfTrailRibbon& Ribbon);
    // One current ribbon plus MaxHistoryTrails; UHT needs a literal size.
    UPROPERTY()
    FUOpenGolfTrailRibbon Ribbons[3];
    static_assert(MaxHistoryTrails + 1 == 3, "Ribbon pool must hold the current tracer and the history");
    int32 CurrentRibbon = 0;
    /** Indices into Ribbons, newest first. */
    TArray<int32, TInlineAllocator<MaxHistoryTrails>> HistoryRibbons;
    float CurrentOpacity = 0.0f;
    float FadeCeiling = 1.0f;
    bool bTrailActive = false;
    bool bKeepShotHistory = true;
    int32 TrailShotNumber = INDEX_NONE;
};
