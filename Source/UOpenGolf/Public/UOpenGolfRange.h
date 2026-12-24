// SPDX-License-Identifier: MIT
#pragma once

#include "GameFramework/Actor.h"
#include "HoleMapField.h"
#include "OpenFairwayTypes.h"
#include "HoleMapFrame.h"

#include "UOpenGolfRange.generated.h"

class UPostProcessComponent;
class UMaterialParameterCollection;
class USceneCaptureComponent2D;
struct FHoleMapBuild;
class UTexture2D;
class UTextureRenderTarget2D;
class UOpenGolfCupComponent;
class UOpenGolfFlagstickComponent;
class AOpenFairwayBall;
class AOpenGolfTerrainArea;

/**
 * Controls daylight, the flag, wind, green speed and grass visibility.
 * The terrain supplies ground and physical surfaces. The tee is at this actor's origin;
 * the target line follows world +X.
 */
UCLASS()
class UOPENGOLF_API AUOpenGolfRange : public AActor
{
    GENERATED_BODY()

public:
    AUOpenGolfRange();
    virtual void Tick(float DeltaSeconds) override;
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void PostRegisterAllComponents() override;
    virtual bool ShouldTickIfViewportsOnly() const override { return bPreviewWindInEditor; }

    /** Adds daylight, the view settings and the flagstick as separate actors once; existing layout actors are kept. */
    UFUNCTION(CallInEditor, BlueprintCallable, Category = "UOpenGolf|Layout")
    void BuildDefaultLayout();

    UFUNCTION(CallInEditor, BlueprintCallable, Category = "UOpenGolf|Presentation")
    void RefreshPresentation();

    const TArray<TObjectPtr<AActor>>& GetLayoutActors() const { return LayoutActors; }

    template <typename T>
    void GetLayoutComponents(TArray<T*>& Out) const
    {
        GetComponents(Out);
        for (const auto& Actor : LayoutActors)
        {
            if (!IsValid(Actor))
                continue;
            TArray<T*> Parts;
            Actor->GetComponents(Parts);
            Out.Append(Parts);
        }
    }

    /** Visible 3D grass and ground-cover instances on the terrain; zero while the grass switch is off. */
    int32 GetGrassInstanceCount() const;

    /** Where the ball is teed up. */
    UFUNCTION(BlueprintPure, Category = "UOpenGolf|Range")
    FVector GetTeeLocation() const;
    /** Moves the tee and cup to a course hole and turns the fairway's mowing passes to its tee-to-cup line; Routing
     *  lists the aim points between them for the hole map. */
    void SetCourseHole(FVector TeeLocation, FVector CupLocation, const TArray<FVector>& Routing);

    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "UOpenGolf|Terrain")
    TObjectPtr<AOpenGolfTerrainArea> Terrain;

    /** A collection with a MowingDirection vector. Its blue channel carries the visual fairway collar width. */
    UPROPERTY(EditInstanceOnly, Category = "UOpenGolf|Terrain")
    TObjectPtr<UMaterialParameterCollection> TurfMowing;

    UFUNCTION(CallInEditor, BlueprintCallable, Category = "UOpenGolf|Terrain")
    void AlignLayoutToTerrain();

    /** Hole map framing: ground shown beyond the tee and behind the cup. The tee-to-cup direction is map up. */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Minimap", meta = (ClampMin = "0", Units = "cm"))
    float MapEndMargin = 3200;

    /** Hole map framing: the narrowest ground shown across the hole. */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Minimap", meta = (ClampMin = "100", Units = "cm"))
    float MapMinimumWidth = 18000;

    /** Hole map framing: shifts the picture right (positive) or left of the tee-to-cup line. */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Minimap", meta = (Units = "cm"))
    float MapSideOffset = 0;

    /** Hole map view: the shortest stretch of the hole the minimap zooms to around the ball and the cup. */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Minimap", meta = (ClampMin = "1000", Units = "cm"))
    float MapMinimumViewLength = 14000;

    /**
     * The finished top-down picture of the hole that the HUD minimap draws: the capture with relief, contours and a
     * dimmed surround, and mips for zooming. Null before the first capture and without a renderer (NullRHI). Captured
     * once the scene has finished loading (and, in editor builds, compiling its textures, meshes and shaders), so a
     * picture taken just after level travel never shows placeholder textures; again after InvalidateHoleMap. The new
     * picture is read back and finished off the game thread, then published with its frame and heights; until then the
     * previous picture, frame and heights stay as they were.
     */
    UTexture2D* GetHoleMapTexture() const { return HoleMapPicture; }

    /** The raw scene capture the picture is finished from, as rendered. */
    UTextureRenderTarget2D* GetHoleMapCaptureTarget() const { return HoleMapCaptureTarget; }

    /**
     * Ground height (cm) over the hole map's frame: the terrain definition's ground, or traces of the ground the ball
     * lands on for terrain without one. Invalid without terrain.
     */
    const FHoleMapField& GetHoleMapHeights() const { return HoleMapHeights; }

    /** Height (m) of the ground at To above the ground at From, both from GetHoleMapHeights, so a flat green reads level; unset without heights. */
    TOptional<double> GetHeightChangeM(const FVector2D& From, const FVector2D& To) const;

    /** The frame the hole map was captured in: maps world positions to the picture's UV and back. */
    const FHoleMapFrame& GetHoleMapFrame() const { return HoleMapFrame; }

    /** Recaptures the hole map once the scene is ready, after a change to what it shows (grass, layout). */
    void InvalidateHoleMap();

    /** Longest single game-thread step (ms) of the last hole map published: what a hole change can cost a frame. */
    double GetHoleMapGameThreadMs() const { return HoleMapGameThreadMs; }

    /** A hole map is being captured or finished. */
    bool IsHoleMapBuilding() const { return HoleMapBuild.IsValid(); }

    /** The hole map shows the scene as it is: none is due, none is being built, and the last was not an interim one. */
    bool IsHoleMapCurrent() const { return !bHoleMapDirty && !HoleMapBuild.IsValid(); }

    /** Nothing the capture draws is still loading or, in editor builds, compiling (placeholders would be captured). */
    static bool IsSceneReadyForHoleMap();

    /**
     * Longest wait (seconds) for the scene to be ready before the hole map is captured anyway, so the minimap is never
     * missing for long; it is captured again once the scene is ready.
     */
    static constexpr double HoleMapReadyTimeoutS = 10.0;

    /** How often the range ticks (seconds), except while a hole map is due or being built, when it ticks every frame. */
    static constexpr float IdleTickIntervalS = 0.25f;

    /** Distance from the tee to the pin (400 yards), where a new layout places the flag. */
    static constexpr float HoleDistanceM = 365.76f;

    /** The hole is a par 4. */
    static constexpr int32 Par = 4;

    /** The flag at the green, or a game's target flag while one stands; its cloth flies in the ball's wind. */
    UOpenGolfFlagstickComponent* GetFlagstick() const { return TargetFlagstick ? TargetFlagstick.Get() : Flagstick.Get(); }

    /** The cup at GetFlagstick's foot, placed there when Play starts; it lifts the flag for a nearby ball. */
    UOpenGolfCupComponent* GetCup() const { return TargetCup ? TargetCup.Get() : Cup.Get(); }

    /** Lifts each flag from its cup while a ball at BallLocation is near it (UOpenGolfCupComponent::UpdatePinLift). */
    void UpdatePinLift(const FVector& BallLocation, float DeltaSeconds);

    /** That cup on the ground's surface; the flag's foot before Play, the tee when there is no flag. */
    UFUNCTION(BlueprintPure, Category = "UOpenGolf|Range")
    FVector GetCupLocation() const;

    const FOpenFairwayCup& GetOriginalCup() const { return OriginalCup; }

    /**
     * Length of a practice range's target line, down world +X from the tee; 0 on a map whose flag ends its hole. A
     * practice range's own flag and cup stand on its putting green, and the range has no flag until a game places one.
     */
    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "UOpenGolf|Range", meta = (ClampMin = "0", Units = "m"))
    float TargetLineM = 0.0f;

    /** Where the line shots are aimed down from the tee ends: at the hole's own cup, or a practice range's far end. */
    FVector GetTargetLineEnd() const;

    /**
     * The cup a shot from Location plays to: a game's target, or the hole's cup. On a practice range without a game it
     * is the putting green's, for a ball within the short game of it and off the tee; null out on the open range.
     */
    const UOpenGolfCupComponent* GetCupInPlay(const FVector& Location) const;

    /** Stands a game's flag and cup at Surface: the hole's own, or on a practice range a pair that lasts until ClearTarget. */
    void PlaceTarget(const FOpenFairwayCup& Surface);

    /** Ends PlaceTarget: the hole's flag goes back to its cup, or a practice range's target flag goes away. */
    void ClearTarget();

    /** Saved wind at 10 m for the ball, flag and vegetation. Zero is calm. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UOpenGolf|Wind", meta = (DisplayName = "Wind Speed (mph)", ClampMin = "0", UIMax = "40"))
    float WindSpeedMph = 0.0f;

    /** Direction the wind comes from: 0 headwind, 90 from the right, 180 tailwind, 270 from the left. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "UOpenGolf|Wind", meta = (DisplayName = "Wind From (degrees)", ClampMin = "0", ClampMax = "360"))
    float WindFromDeg = 0.0f;

    /**
     * Applies wind immediately so the next shot uses it. A moving shot keeps its captured wind.
     */
    void SetWind(float SpeedMph, float FromDeg);

    /** Animate the flag and vegetation while editing. The viewport must have Realtime enabled. */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Wind", meta = (DisplayName = "Preview Wind in Editor"))
    bool bPreviewWindInEditor = true;

protected:
    virtual void BeginPlay() override;

    /** Fixed exposure compensation in EV for the whole range (auto exposure is off project-wide). */
    UPROPERTY(EditAnywhere, Category = "UOpenGolf|Presentation")
    float ExposureBiasEV = -0.5f;

private:
    template <typename T>
    T* AddLayoutComponent(FName Name, const TCHAR* Folder);
    void UpdateGrass();
    void ApplyTurfMowing();

    /**
     * Moves a hole map build on, or starts one for a stale map when the scene is ready (or an interim one when it has
     * waited too long). Called every tick; no step waits for the GPU or does the heavy finishing.
     */
    void UpdateHoleMap();

    /**
     * Frames the hole, samples its heights, renders it top-down into HoleMapCaptureTarget and queues the read-back; the
     * scene is static during Play. Without a renderer it only publishes the frame and heights.
     */
    void StartHoleMap(bool bReady, double WaitedS);

    /** Hands read-back pixels to the worker thread, and publishes the finished map. */
    void ContinueHoleMap();

    /** The terrain definition's ground height (cm) over Frame, or traces of the ground without a definition. */
    FHoleMapField SampleHoleMapHeights(const FHoleMapFrame& Frame) const;

    /** A practice range in play as one, not with a course hole set on it (TargetLineM). */
    bool IsPracticeRange() const { return TargetLineM > 0.0f && !CourseTee.IsSet(); }

    /** Location is on a tee pad: the ground that plays as fairway and keeps blades off. */
    bool IsOnTeePad(const FVector& Location) const;

    /** Creates the capture component and its target on first use. */
    void EnsureHoleMapCapture();

    /** Created on the first capture; it never captures on its own (no per-frame cost). */
    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> HoleMapCapture;

    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> HoleMapCaptureTarget;

    /** HoleMapCaptureTarget finished on the CPU; replaced on each capture. */
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> HoleMapPicture;

    FHoleMapFrame HoleMapFrame;
    /** Ground height and distance from play (cm) over the frame they were sampled for. */
    FHoleMapField HoleMapHeights;
    FHoleMapField HoleMapPlayDistance;
    /** The picture is missing or out of date; captured by UpdateHoleMap. */
    bool bHoleMapDirty = false;
    /** The current picture was taken at the time limit, before the scene was ready. */
    bool bHoleMapInterim = false;
    /** Platform time when the picture went stale. */
    double HoleMapStaleSince = 0.0;
    /** Counts InvalidateHoleMap calls, so a build started before the latest one is dropped. */
    uint32 HoleMapGeneration = 0;
    TSharedPtr<FHoleMapBuild> HoleMapBuild;
    double HoleMapGameThreadMs = 0.0;

    UPROPERTY(VisibleInstanceOnly, Category = "UOpenGolf|Layout")
    TArray<TObjectPtr<AActor>> LayoutActors;

    /** Applies saved or edited wind. Console changes during Play update the same controls. */
    void ApplyWindSettings();

    /** Writes uopengolf.GreenStimp to the ball when it changed. */
    void ApplyGreenConsoleVariable();

    /** Publishes the ball's wind to the world's wind subsystem, and to the flag when it or the air density changed. */
    void SyncWindToScene();

    /** Unbound range-wide view settings: fixed exposure and no motion blur. */
    UPROPERTY()
    TObjectPtr<UPostProcessComponent> PostProcess;

    bool bGrassEnabled = false;

    /** The grass switch has been applied to the terrain's vegetation since the last refresh. */
    bool bTerrainGrassApplied = false;

    /** The active course hole's route between tee and green, which the hole map frames; empty on the range. */
    TArray<FVector> CourseRouting;
    /** The active course hole's tee; unset on the range, which tees off at the range actor. */
    TOptional<FVector> CourseTee;
    /** Ground under the tee during Play, found once per range position because it traces the terrain. */
    mutable TOptional<FVector> CachedTee;
    mutable FVector CachedTeeOrigin = FVector::ZeroVector;
    mutable TWeakObjectPtr<AOpenGolfTerrainArea> CachedTeeTerrain;

    UPROPERTY()
    TObjectPtr<UOpenGolfFlagstickComponent> Flagstick;

    UPROPERTY(VisibleAnywhere, Category = "UOpenGolf|Range")
    TObjectPtr<UOpenGolfCupComponent> Cup;

    FOpenFairwayCup OriginalCup;

    /** A practice range's flag and cup for a running game, on an actor of their own; null without one. */
    UPROPERTY(Transient)
    TObjectPtr<UOpenGolfFlagstickComponent> TargetFlagstick;

    UPROPERTY(Transient)
    TObjectPtr<UOpenGolfCupComponent> TargetCup;

    bool bFlagWindApplied = false;
    float AppliedWindVarMph = 0.0f;
    float AppliedWindVarFromDeg = 0.0f;
    float AppliedRangeWindMph = 0.0f;
    float AppliedRangeWindFromDeg = 0.0f;
    TWeakObjectPtr<AOpenFairwayBall> AppliedWindBall;
    float AppliedGreenStimpVar = 10.0f;
    FVector AppliedWindMps = FVector::ZeroVector;
    float AppliedAirDensityKgM3 = 0.0f;
};
