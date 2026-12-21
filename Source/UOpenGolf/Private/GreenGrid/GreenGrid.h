// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GreenGrid/GreenGridBuild.h"
#include "ProceduralMeshComponent.h"
#include "Tasks/Task.h"
#include "GreenGrid.generated.h"

class AOpenGolfTerrainArea;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UOpenGolfTerrainDefinition;

/**
 * A mesh drawn with M_TargetRingLine, which moves thin lines' vertices off the flat mesh in the vertex shader to keep
 * them a few pixels wide; its bounds reach past them, as UTargetRingMesh's do, so it is never culled as hidden.
 */
UCLASS()
class UGreenGridMesh : public UProceduralMeshComponent
{
    GENERATED_BODY()
public:
    static constexpr float LineGrowthMarginCm = 100.f;
    virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override
    {
        return Super::CalcBounds(LocalToWorld).ExpandBy(LineGrowthMarginCm);
    }
};

/** One mesh section's vertices, made on the worker. */
struct FGreenGridSection
{
    TArray<FVector> Vertices, Normals;
    TArray<FVector2D> UV0, UV1, UV2;
    /** Linear, as the vertex colour stream reaches the material unconverted; empty means white. */
    TArray<FColor> Colors;
    TArray<int32> Triangles;
};

/** A finished layout as mesh sections, relative to Origin, ready for the game thread to publish. */
struct FGreenGridBuilt
{
    uint32 Generation = 0;
    FVector Origin = FVector::ZeroVector;
    /** Every line, in its height colours paled toward white (GreenGridLook::LinePaleness). */
    FGreenGridSection Lines;
    /**
     * A GlowRows-row ribbon per glow, faded to nothing at both ends through the vertex alpha (a sin² bell); every vertex
     * at its edge's high end until the first tick places them.
     */
    FGreenGridSection Glows;
    TArray<GreenGrid::FFlow> Flows;
    int32 Nodes = 0;
    bool bCapped = false;
    double WorkerMs = 0;
};

/**
 * The green grid: square lines over the current hole's green, coloured as a height map of it (GreenGrid::HeightColor):
 * red on its lowest ground, yellow halfway up and blue on its highest, white where it is flat, the same from any view.
 * White glows, short bright stretches of line, run down every sloping edge, faster where it is steeper. A line passes
 * through the cup and the grid turns with the ball's line to the cup. It is drawn only while the camera or the ball at
 * address is within GreenGridLook::ShowWithinCm (100 ft) of the cup, and neither part is in the hole map's scene capture.
 *
 * The game mode calls Update about ten times a second. A change of green, terrain or line (beyond RealignDeg) starts a
 * new layout: the game thread cuts the terrain definition down to the cup's surroundings
 * (UOpenGolfTerrainDefinition::MakeWindow) and a worker samples it, so no frame waits for the ground. A terrain without a
 * definition gets no grid. Glows move on real time, so fast-forward does not hurry them.
 */
UCLASS(Transient, NotPlaceable)
class AGreenGrid : public AActor
{
    GENERATED_BODY()
public:
    /** Grid lines realign once the line to the cup turns more than this, so small changes of lie leave them still. */
    static constexpr double RealignDeg = 3.0;
    /** A ball this close to the cup (cm) keeps the grid's line: the direction to the cup means little there. */
    static constexpr double MinAlignDistanceCm = 100.0;

    AGreenGrid();

    /**
     * Keeps the grid on the green under Cup. Address is the ball at rest waiting for its shot, which the grid turns to
     * face; without one it keeps its line, or on a new green faces from Tee. bShown false hides it and pauses its work.
     */
    void Update(AOpenGolfTerrainArea* Terrain, const FVector& Cup, const FVector& Tee, const TOptional<FVector>& Address, bool bShown);
    /** Shows or hides the grid at once. */
    void SetShown(bool bInShown);

    bool IsShown() const { return bShown; }
    /** A layout is being sampled on the worker. */
    bool IsBuilding() const { return Building.IsValid(); }
    /** There are lines on a green. */
    bool HasGrid() const { return LineVertexCount > 0; }
    int32 GetLineVertexCount() const { return LineVertexCount; }
    int32 GetGlowCount() const { return Flows.Num(); }
    /** How many layouts have been published, so a caller can tell whether a new one replaced what it saw. */
    uint32 GetPublishCount() const { return PublishCount; }
    /** The cup and line direction the lines on the ground were laid out for. */
    FVector GetPublishedCup() const { return Published.Cup; }
    FVector2D GetPublishedAxis() const { return Published.Axis; }
    const UProceduralMeshComponent* GetLineMesh() const { return Lines; }
    /** The lines as drawn, vertex colours included; null without a grid. */
    const FProcMeshSection* GetLineSection() const { return Lines->GetNumSections() > 0 ? Lines->GetProcMeshSection(0) : nullptr; }
    const UProceduralMeshComponent* GetGlowMesh() const { return Glows; }

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    /** What a layout is for: the green under Cup on Terrain as it stands, with lines along Axis. */
    struct FKey
    {
        TWeakObjectPtr<AOpenGolfTerrainArea> Terrain;
        FTransform TerrainTransform = FTransform::Identity;
        FVector Cup = FVector::ZeroVector;
        FVector2D Axis = FVector2D::ZeroVector;
        bool bSet = false;

        bool SameGreen(const FKey& Other) const;
        /** The two lay the same lines: square grids repeat every 90 degrees. */
        bool SameAxis(const FKey& Other) const;
        bool Matches(const FKey& Other) const { return bSet && Other.bSet && SameGreen(Other) && SameAxis(Other); }
    };

    void StartBuild();
    void Publish(FGreenGridBuilt& Built);
    void Clear();
    void ApplyVisibility();
    /**
     * Slides the glows along their edges (GreenGrid::GlowSpan), lengthening those seen end-on from Eye
     * (GreenGrid::GlowStretch); the material keeps them wide enough on screen.
     */
    void UpdateGlows(const FVector& Eye);
    /**
     * Fades the grid with the distance to the cup from the camera or the ball waiting at address, whichever is nearer,
     * and hides it beyond ShowWithinCm + ShowFadeCm.
     */
    void UpdateNearness(const FVector& Eye);
    /** Sets the lines' and glows' opacity for NearScale. */
    void ApplyOpacity();
    UMaterialInstanceDynamic* Tint(UProceduralMeshComponent& Mesh, int32 Section, const FLinearColor& Color, float Opacity);

    UPROPERTY()
    TObjectPtr<UGreenGridMesh> Lines;
    UPROPERTY()
    TObjectPtr<UGreenGridMesh> Glows;
    UPROPERTY()
    TObjectPtr<UMaterialInterface> LineMaterial;
    /** The terrain around the cup that the worker reads; kept alive until it finishes. */
    UPROPERTY()
    TObjectPtr<UOpenGolfTerrainDefinition> Window;

    UE::Tasks::TTask<FGreenGridBuilt> Building;
    uint32 Generation = 0;
    double BuildStartedAt = 0, BuildGameThreadMs = 0;
    /** The latest Update's wish, the layout last started, and the one on the ground. */
    FKey Desired, Requested, Published;
    bool bShown = true;
    int32 LineVertexCount = 0;
    uint32 PublishCount = 0;
    /** How strongly the grid draws for the distance to the cup: 1 within ShowWithinCm, 0 beyond its fade. */
    float NearScale = 0.0f;
    /** The camera is close enough to draw the grid at all. */
    bool bNear = false;
    /** The ball waiting at address, from the latest Update. */
    TOptional<FVector> AddressAt;
    TArray<GreenGrid::FFlow> Flows;
    TArray<FVector> GlowVertices;
    /** The glows have been placed since the last layout, so their bounds cover the green. */
    bool bGlowsPlaced = false;
};
