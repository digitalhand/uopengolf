// SPDX-License-Identifier: MIT
#include "OpenGolfOutOfBounds.h"
#include "OpenGolfOutline.h"
#include "OpenGolfTerrain.h"
#include "OpenFairway/Polygon.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenGolfBounds, Log, All);

const FName AOpenGolfOutOfBounds::BoundsTag(TEXT("OpenGolf.OutOfBounds"));

/**
 * The level's terrain areas, found once for a rebuild rather than for every point and stake: the ground (world Z, cm)
 * under a plan point, from the terrain definition, and unset off every area.
 */
struct FOpenGolfBoundsGround
{
    explicit FOpenGolfBoundsGround(const UWorld* World)
    {
        if (World)
            for (TActorIterator<AOpenGolfTerrainArea> It(const_cast<UWorld*>(World)); It; ++It)
            {
                bAnyArea = true;
                if (It->Definition)
                    Areas.Add(*It);
            }
    }

    TOptional<double> At(FVector2D PointCm) const
    {
        for (const AOpenGolfTerrainArea* Area : Areas)
        {
            const UOpenGolfTerrainDefinition* Terrain = Area->Definition;
            const FTransform& ToWorld = Area->GetActorTransform();
            const FVector2D LocalM(ToWorld.InverseTransformPosition(FVector(PointCm, 0.0)) / 100.0);
            if (FBox2D(Terrain->MinimumM, Terrain->MaximumM).IsInside(LocalM))
                return ToWorld.TransformPosition(FVector(LocalM, Terrain->HeightAt(LocalM)) * 100.0).Z;
        }
        return {};
    }

    /** The level has built ground, even where none is under a point. */
    bool bAnyArea = false;

private:
    TArray<const AOpenGolfTerrainArea*, TInlineAllocator<4>> Areas;
};

namespace
{
    /** A spline point this close to its place on the ground is left where it is. */
    constexpr double PointToleranceCm = 1.0;
    const TCHAR* DefaultStakeMeshPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
    const TCHAR* DefaultStakeMaterialPath = TEXT("/OpenGolfCourse/Boundary/M_OutOfBoundsStake.M_OutOfBoundsStake");
    /** The engine's plain shape material, while the course kit's stake paint has not been built. */
    const TCHAR* FallbackStakeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
}

AOpenGolfOutOfBounds::AOpenGolfOutOfBounds()
{
    Outline = CreateDefaultSubobject<USplineComponent>(TEXT("Outline"));
    SetRootComponent(Outline);
    Outline->SetClosedLoop(true);
    Outline->SetMobility(EComponentMobility::Static);

    Stakes = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Stakes"));
    Stakes->SetupAttachment(Outline);
    Stakes->SetMobility(EComponentMobility::Static);
    Stakes->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
    Stakes->SetCanEverAffectNavigation(false);
    Stakes->bAffectDistanceFieldLighting = false;
    Stakes->SetReceivesDecals(false);

    Tags.Add(BoundsTag);
#if WITH_EDITORONLY_DATA
    // The rules need every line wherever the player is.
    bIsSpatiallyLoaded = false;
#endif
}

bool AOpenGolfOutOfBounds::AppliesTo(int32 HoleNumber) const
{
    return Holes.IsEmpty() || (HoleNumber > 0 && Holes.Contains(HoleNumber));
}

bool AOpenGolfOutOfBounds::HoldsOutOfBounds(FVector2D PointCm, double RadiusCm) const
{
    if (OutlineCm.Num() < 3)
        return false;
    // Out only when the whole ball is: its centre on the out side and more than its radius from the line.
    const bool bInside = OpenFairway::Polygon::Contains(OutlineCm, PointCm);
    const bool bCentreOut = Side == EOpenGolfBoundsSide::InsideInBounds ? !bInside : bInside;
    return bCentreOut && OpenFairway::Polygon::DistanceToOutline(OutlineCm, PointCm) > RadiusCm;
}

TArray<const AOpenGolfOutOfBounds*> AOpenGolfOutOfBounds::ForHole(const UWorld* World, int32 HoleNumber)
{
    TArray<const AOpenGolfOutOfBounds*> Lines;
    if (World)
        for (TActorIterator<AOpenGolfOutOfBounds> It(const_cast<UWorld*>(World)); It; ++It)
            if (IsValid(*It) && !It->IsActorBeingDestroyed() && It->GetOutlineCm().Num() >= 3 && It->AppliesTo(HoleNumber))
                Lines.Add(*It);
    return Lines;
}

TOptional<bool> AOpenGolfOutOfBounds::IsOutOfBounds(const UWorld* World, int32 HoleNumber, FVector2D PointCm, double RadiusCm)
{
    const TArray<const AOpenGolfOutOfBounds*> Lines = ForHole(World, HoleNumber);
    if (Lines.IsEmpty())
        return {};
    for (const AOpenGolfOutOfBounds* Line : Lines)
        if (Line->HoldsOutOfBounds(PointCm, RadiusCm))
            return true;
    return false;
}

void AOpenGolfOutOfBounds::SetOutline(const TArray<FVector2D>& PointsCm)
{
    Modify();
    Outline->Modify();
    const FOpenGolfBoundsGround Ground(GetWorld());
    TArray<FVector> Points;
    Points.Reserve(PointsCm.Num());
    for (const FVector2D& Point : PointsCm)
        Points.Add(FVector(Point, Ground.At(Point).Get(GetActorLocation().Z) + PointLiftCm));
    Outline->SetSplinePoints(Points, ESplineCoordinateSpace::World, false);
    for (int32 Index = 0; Index < Points.Num(); ++Index)
        Outline->SetSplinePointType(Index, ESplinePointType::Linear, false);
    Outline->SetClosedLoop(true, false);
    Outline->UpdateSpline();
    RebuildBoundary();
}

void AOpenGolfOutOfBounds::RebuildBoundary()
{
    if (IsTemplate() || HasAnyFlags(RF_ClassDefaultObject | RF_NeedLoad) || !Outline)
        return;
    const FOpenGolfBoundsGround Ground(GetWorld());
    LayPointsOnGround(Ground);
    // Straight between every point, the points are the outline exactly; the engine's polyline would add each midpoint.
    const int32 Count = Outline->GetNumberOfSplinePoints();
    bool bStraight = true;
    for (int32 Index = 0; Index < Count && bStraight; ++Index)
        bStraight = Outline->GetSplinePointType(Index) == ESplinePointType::Linear;
    OutlineCm.Reset();
    if (Count >= 3 && bStraight)
        for (int32 Index = 0; Index < Count; ++Index)
            OutlineCm.Add(FVector2D(Outline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World)));
    else if (Count >= 3)
        OutlineCm = OpenGolfOutline::SampleSpline(*Outline);  // Samples stay within the default 5 cm of the curve.
    if (OutlineCm.Num() >= 3 && !OpenGolfOutline::IsSimple(OutlineCm))
        UE_LOG(LogOpenGolfBounds, Warning, TEXT("%s: the out-of-bounds line crosses itself; untangle its points."), *GetActorNameOrLabel());
    PlaceStakes(Ground);
}

void AOpenGolfOutOfBounds::LayPointsOnGround(const FOpenGolfBoundsGround& Ground)
{
    // Only while editing: a play world keeps the line as the level saved it.
    const UWorld* World = GetWorld();
    if (!World || World->IsGameWorld())
        return;
    bool bMoved = false;
    for (int32 Index = 0; Index < Outline->GetNumberOfSplinePoints(); ++Index)
    {
        const FVector Point = Outline->GetLocationAtSplinePoint(Index, ESplineCoordinateSpace::World);
        const TOptional<double> GroundCm = Ground.At(FVector2D(Point));
        if (!GroundCm.IsSet() || FMath::IsNearlyEqual(Point.Z, *GroundCm + PointLiftCm, PointToleranceCm))
            continue;
        if (!bMoved)
            Outline->Modify();
        bMoved = true;
        Outline->SetLocationAtSplinePoint(Index, FVector(Point.X, Point.Y, *GroundCm + PointLiftCm), ESplineCoordinateSpace::World, false);
    }
    if (bMoved)
        Outline->UpdateSpline();
}

void AOpenGolfOutOfBounds::PlaceStakes(const FOpenGolfBoundsGround& Ground)
{
    if (!Stakes)
        return;
    Stakes->ClearInstances();
    const int32 Points = Outline->GetNumberOfSplinePoints();
    if (!bShowStakes || Points < 3)
        return;
    UStaticMesh* Mesh = StakeMesh.IsNull() ? LoadObject<UStaticMesh>(nullptr, DefaultStakeMeshPath) : StakeMesh.LoadSynchronous();
    UMaterialInterface* Paint = StakeMaterial.IsNull()
        ? LoadObject<UMaterialInterface>(nullptr, DefaultStakeMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : StakeMaterial.LoadSynchronous();
    if (!Paint)
        Paint = LoadObject<UMaterialInterface>(nullptr, FallbackStakeMaterialPath);
    if (!Mesh)
        return;
    if (Stakes->GetStaticMesh() != Mesh)
        Stakes->SetStaticMesh(Mesh);
    if (Paint && Stakes->GetMaterial(0) != Paint)
        Stakes->SetMaterial(0, Paint);
    const float CullCm = StakeCullDistanceM * 100.0f;
    Stakes->SetCullDistances(FMath::RoundToInt(CullCm * 0.8f), FMath::RoundToInt(CullCm));

    // Evenly along each span between the spline's points, no further apart than the spacing, and one on every point
    // unless the last stake is less than half the spacing back (a surveyed line has points a metre or two apart).
    // Where the level has built ground but not here (a property line running on past the course), no stake: it would
    // float over the backdrop.
    const double SpacingCm = FMath::Max(StakeSpacingM, 2.0f) * 100.0;
    const FVector Scale(StakeWidthCm / 100.0, StakeWidthCm / 100.0, StakeHeightCm / 100.0);
    TArray<FTransform> Transforms;
    double LastCm = -SpacingCm;
    for (int32 Index = 0; Index < Points; ++Index)
    {
        const double From = Outline->GetDistanceAlongSplineAtSplinePoint(Index);
        const double To = Index + 1 < Points ? Outline->GetDistanceAlongSplineAtSplinePoint(Index + 1) : Outline->GetSplineLength();
        const int32 Count = FMath::Max(1, FMath::CeilToInt((To - From) / SpacingCm));
        for (int32 Step = 0; Step < Count; ++Step)
        {
            const double AlongCm = From + (To - From) * Step / Count;
            if (Step == 0 && AlongCm - LastCm < SpacingCm * 0.5)
                continue;
            LastCm = AlongCm;
            const FVector At = Outline->GetLocationAtDistanceAlongSpline(AlongCm, ESplineCoordinateSpace::World);
            const TOptional<double> GroundCm = Ground.At(FVector2D(At));
            if (!GroundCm && Ground.bAnyArea)
                continue;
            // The mesh stands about its middle: lift it half its height.
            Transforms.Emplace(FQuat::Identity, FVector(At.X, At.Y, GroundCm.Get(At.Z - PointLiftCm) + StakeHeightCm * 0.5), Scale);
        }
    }
    Stakes->AddInstances(Transforms, false, true);
}

void AOpenGolfOutOfBounds::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    RebuildBoundary();
}

#if WITH_EDITOR
void AOpenGolfOutOfBounds::PostEditMove(bool bFinished)
{
    Super::PostEditMove(bFinished);
    // The spline editor ends every point, tangent, insert and delete edit here too.
    if (bFinished)
        RebuildBoundary();
}

void AOpenGolfOutOfBounds::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    Super::PostEditChangeProperty(Event);
    if (Event.ChangeType != EPropertyChangeType::Interactive)
        RebuildBoundary();
}
#endif
