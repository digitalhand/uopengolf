// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "OpenGolfTurfStreamer.generated.h"

class AActor;
class AOpenGolfTerrainArea;
class UMaterialInterface;
class UOpenGolfVegetationPreset;

/** How the turf streamer chooses squares and spends the game thread. */
struct FOpenGolfTurfStreamSettings
{
    /** Squares whose box comes within this (plan metres) of a focus are placed. 0: the presets' farthest cull distance plus LeadM. */
    double RadiusM = 0;
    /**
     * How far past the farthest draw distance squares are placed, so a moving camera finds them ready: a square takes
     * about a second to scatter and make, and a camera following a drive covers some 40 m in it.
     */
    double LeadM = 50;
    /** A placed square is kept until it is this much farther than RadiusM from every focus and off the hole's corridor. */
    double ReleaseMarginM = 48;
    /** The current hole's corridor: squares whose centre is within this of its line, plus half a square's diagonal. */
    double HoleRadiusM = 70;
    /** Game-thread time per tick for starting squares and making their blades; each tick does at least one step. */
    double BudgetMs = 2.0;
    /** Squares scattering on workers at once. 0: half the worker threads. */
    int32 MaxScattering = 0;
};

/**
 * Places turf blades while playing (OpenGolfCourseTurf) for a course whose terrain area carries its blade presets and
 * materials (AOpenGolfTerrainArea::TurfPresets, TurfMaterials) instead of baked blades. Squares round the focus points
 * (the camera and the ball) and along the current hole are scattered on worker threads, as the bake scatters them, and
 * each gets one transient actor with its blades in components of at most a few thousand, made a few per tick within a
 * time budget.
 * Squares left far behind are released. While not shown (the 3D grass switch) it hides what it placed and starts nothing.
 * Game thread only; it waits for its workers when destroyed.
 */
class OPENGOLFCOURSE_API FOpenGolfTurfStreamer
{
public:
    explicit FOpenGolfTurfStreamer(AOpenGolfTerrainArea& Area, const FOpenGolfTurfStreamSettings& Settings = {});
    ~FOpenGolfTurfStreamer();
    FOpenGolfTurfStreamer(const FOpenGolfTurfStreamer&) = delete;
    FOpenGolfTurfStreamer& operator=(const FOpenGolfTurfStreamer&) = delete;

    /** Tag of the actors it places. */
    static const FName ActorTag;

    /** The current hole's line, tee through aim points to the cup (world cm); empty for none. */
    void SetHolePath(TConstArrayView<FVector> PathCm);
    /**
     * The tee play moves to next (world cm), or none: its squares are placed after everything else and kept until play
     * reaches it (a focus within ArriveM), so the frame between a new hole and its camera releases nothing.
     */
    void SetNextTee(TOptional<FVector> TeeCm);
    /** A focus this close to the next tee (plan metres) has reached it. */
    static constexpr double ArriveM = 30;

    /** How far ahead (seconds) a moving camera is followed. */
    static constexpr double LookAheadS = 2.0;
    /**
     * Where a camera that moved from PreviousCm to NowCm in DeltaS will be in LookAheadS, level, when it is moving: a
     * focus there has the squares ahead of it ready before it arrives. None for one standing, or one jumping faster than
     * any camera follows a ball (a new hole).
     */
    static TOptional<FVector> Ahead(const FVector& PreviousCm, const FVector& NowCm, double DeltaS);
    /**
     * One step: chooses the squares FocusCm (world cm) and the hole want, takes finished scatters, and within the budget
     * makes blades, starts squares and takes away the blades of squares play has left.
     */
    void Tick(TConstArrayView<FVector> FocusCm, bool bShown);

    /**
     * Every square wanted at the last tick has its blades, and nothing is scattering, waiting to be made or waiting to be
     * taken away. Never before the first tick, which finds where play is; always while not shown, when nothing is placed.
     */
    bool IsSettled() const;
    /** Squares done (with or without blades), and the blades placed. */
    int32 NumPlaced() const;
    int64 NumInstances() const;
    /** The squares done, with their actor (null for a square without blades). */
    TMap<FIntPoint, AActor*> PlacedSquares() const;
    /** The plan radius (metres) round a focus within which squares are placed. */
    double RadiusM() const { return Radius; }
    /** How long the last tick held the game thread (ms). */
    double LastTickMs() const { return TickMs; }

    /**
     * The squares of CourseM (terrain metres) that FocusM, the hole's PathM and the next tees NextM want, in the order to
     * place them: first the hole's squares near a focus, then the other squares near one, then the rest of the hole's,
     * each group nearest a focus first; last those near a next tee, nearest it first. Near a point: its box within
     * RadiusM. The hole's: its centre within HoleRadiusM plus half a square's diagonal of the path.
     */
    static TArray<FIntPoint> WantedSquares(const FBox2D& CourseM, TConstArrayView<FVector2D> FocusM, TConstArrayView<FVector2D> PathM,
        double RadiusM, double HoleRadiusM, TConstArrayView<FVector2D> NextM = {});
    /** True while a placed square is still wanted: its box within KeepM of a focus or a next tee, or it is one of the hole's squares. */
    static bool Keeps(FIntPoint Square, TConstArrayView<FVector2D> FocusM, TConstArrayView<FVector2D> PathM, double KeepM, double HoleRadiusM,
        TConstArrayView<FVector2D> NextM = {});

private:
    struct FWork;
    struct FSquare;
    FVector2D ToTerrainM(const FVector& WorldCm) const;
    void Release(FIntPoint Square);
    void Collect();
    bool MakeNext(TConstArrayView<FIntPoint> Order);
    bool StartNext(TConstArrayView<FIntPoint> Order);
    /** Takes away one component of a released square's blades, or its emptied actor. */
    bool DropNext();
    void DropNow(FIntPoint Square);
    void SetShown(bool bShown);

    TWeakObjectPtr<AOpenGolfTerrainArea> Area;
    FTransform Terrain;
    FBox2D CourseM;
    FOpenGolfTurfStreamSettings Settings;
    double Radius = 0;
    double MarginM = 0;
    bool bNearPlayOnly = true;
    int32 MaxScattering = 1;
    bool bShownNow = true;
    bool bTicked = false;
    /** How long recent steps took (ms), so a tick stops before one would overrun its budget. */
    double StepMs = 0;
    double TickMs = 0;
    /** Held so neither can go while a worker reads it. */
    TArray<TStrongObjectPtr<UOpenGolfVegetationPreset>> Presets;
    TMap<UMaterialInterface*, UMaterialInterface*> Materials;
    TMap<FIntPoint, TArray<const class UStaticMeshComponent*>> Ground;
    TArray<FVector2D> PathM;
    /** The next hole's tee, once this one is holed. */
    TArray<FVector2D> NextM;
    /** The squares wanted at the last tick, in their order. */
    TArray<FIntPoint> Wanted;
    TMap<FIntPoint, TUniquePtr<FSquare>> Squares;
    /** Released while scattering: kept until their worker finishes. */
    TArray<TUniquePtr<FSquare>> Retiring;
    /**
     * Released squares' actors, taken away a component at a time within the budget: destroying a hole's worth at once
     * holds the game thread for tens of milliseconds. Out of sight meanwhile, being past the farthest cull.
     */
    TArray<TPair<FIntPoint, TWeakObjectPtr<AActor>>> Dropping;
};

/**
 * Runs an FOpenGolfTurfStreamer in a game world whose terrain area has TurfPresets. It follows the local players'
 * cameras and every ball, and obeys the 3D grass switch (the console variable uopengolf.Grass3D, when the game has it).
 */
UCLASS()
class OPENGOLFCOURSE_API UOpenGolfTurfStreamerSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual bool IsTickable() const override;
    virtual TStatId GetStatId() const override;

    /** The current hole's line, tee through aim points to the cup (world cm): its squares are placed first. */
    void SetHolePath(TConstArrayView<FVector> PathCm);
    /** The hole's line it was last given (world cm). */
    TConstArrayView<FVector> GetHolePath() const { return HolePathCm; }
    /** Once the hole is holed, the next hole's tee (world cm): play moves there next, so its blades are placed now. */
    void SetNextTee(TOptional<FVector> TeeCm);
    /** The next tee it was last given, until the next hole's line comes. */
    TOptional<FVector> GetNextTee() const { return NextTeeCm; }
    const FOpenGolfTurfStreamer* GetStreamer() const { return Streamer.Get(); }

protected:
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
    void Start(UWorld& World);

    TUniquePtr<FOpenGolfTurfStreamer> Streamer;
    TArray<FVector> HolePathCm;
    TOptional<FVector> NextTeeCm;
    /** Each local camera's place at the last tick, to follow it ahead. */
    TMap<TWeakObjectPtr<const class APlayerController>, FVector> LastCameraCm;
};
