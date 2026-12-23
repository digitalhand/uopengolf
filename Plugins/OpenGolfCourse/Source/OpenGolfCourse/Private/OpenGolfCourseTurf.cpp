// SPDX-License-Identifier: MIT
#include "OpenGolfCourseTurf.h"
#include "Chaos/TriangleMeshImplicitObject.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "OpenGolfTerrain.h"

namespace OpenGolfCourseTurf
{
FBox2D SquareBox(FIntPoint Square)
{
    return FBox2D(FVector2D(Square.X, Square.Y) * SquareM, FVector2D(Square.X + 1, Square.Y + 1) * SquareM);
}

double GrassReachM(TConstArrayView<const UOpenGolfVegetationPreset*> Presets)
{
    // A tile reads the faces and regions up to its distance band, taper or clearance away; 4 m more covers its own size,
    // its edge lines and a smallest tile's grown corners.
    double Reach = 0;
    for (const UOpenGolfVegetationPreset* Preset : Presets)
        if (Preset)
            Reach = FMath::Max(Reach, FMath::Max(FMath::Max<double>(Preset->MaximumDistanceFromPlayM, Preset->MinimumDistanceFromPlayM),
                FMath::Max3<double>(Preset->RoughEdgeTaperM, Preset->FairwayClearanceM + Preset->VisualFairwayCollarWidthM, 1.0 + Preset->BoundaryClearanceM)));
    return Reach + 4.0;
}

bool PlacesNearPlayOnly(TConstArrayView<const UOpenGolfVegetationPreset*> Presets)
{
    for (const UOpenGolfVegetationPreset* Preset : Presets)
        if (Preset && Preset->Surface == EOpenFairwaySurface::Rough && Preset->MaximumDistanceFromPlayM <= 0)
            return false;
    return true;
}

bool SquareMayHaveBlades(const UOpenGolfTerrainDefinition& Window, FIntPoint Square, double ReachM, bool bNearPlayOnly)
{
    if (!bNearPlayOnly)
        return true;
    const FVector2D Center = SquareBox(Square).GetCenter();
    const double FarCornerM = SquareM * 0.5 * UE_SQRT_2 + ReachM;
    // A mapped rough (bFillPlayBand) grows its band's blades however far it reaches from play.
    return Window.DistanceFromPlay(Center) <= FarCornerM || Window.PlayBandFill(Center) >= -FarCornerM;
}

bool ScatterSquare(const UOpenGolfTerrainDefinition& Window, FIntPoint Square, TConstArrayView<const UOpenGolfVegetationPreset*> Presets,
    const FTransform& Terrain, FGroundAtWorld Ground, FBatches& Batches, FString& Error)
{
    const FBox2D Box = SquareBox(Square);
    const TArray<FVector2D> Outline = {Box.Min, FVector2D(Box.Max.X, Box.Min.Y), Box.Max, FVector2D(Box.Min.X, Box.Max.Y)};
    auto Query = [&Window, &Terrain, Ground](FVector2D P, FVector& Position, FVector& Normal)
    {
        return Ground(Terrain.TransformPosition(FVector(P.X * 100, P.Y * 100, Window.HeightAt(P) * 100)), Position, Normal);
    };
    for (const UOpenGolfVegetationPreset* Preset : Presets)
    {
        TArray<FOpenGolfScatterPoint> Points;
        if (!Window.Scatter(*Preset, &Outline, Query, Points, Error, Terrain.Rotator().Yaw))
        {
            Error = FString::Printf(TEXT("%s, square %d,%d: %s"), *Preset->GetName(), Square.X, Square.Y, *Error);
            return false;
        }
        for (const FOpenGolfScatterPoint& Point : Points)
        {
            const TArray<TObjectPtr<UStaticMesh>>& Meshes = Preset->Tiles.IsValidIndex(Point.Tile) ? Preset->Tiles[Point.Tile].Meshes : Preset->Meshes;
            if (!Meshes.IsEmpty() && Meshes[FMath::Abs(Point.Seed) % Meshes.Num()])
                Batches.FindOrAdd({Preset, Meshes[FMath::Abs(Point.Seed) % Meshes.Num()]}).Add(Point.Transform);
        }
    }
    return true;
}

void ConfigureGrassComponent(UInstancedStaticMeshComponent& Component, const UOpenGolfVegetationPreset& Preset, UStaticMesh* Mesh)
{
    Component.SetMobility(EComponentMobility::Static);
    Component.SetStaticMesh(Mesh);
    Component.SetCollisionProfileName(TEXT("NoCollision"));
    Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Component.SetCanEverAffectNavigation(false);
    Component.SetCastShadow(false);
    // A course bakes millions of blades. Each would otherwise be a distance-field object and a ray-tracing instance
    // (Campestre's 7.2 million cost 2.3 GB of GPU memory in distance fields alone), and blades too small for the
    // distance-field grid only add noise to Lumen.
    Component.bAffectDistanceFieldLighting = false;
    Component.bVisibleInRayTracing = false;
    Component.bEvaluateWorldPositionOffset = Preset.bWindMotion;
    Component.WorldPositionOffsetDisableDistance = Preset.bWindMotion ? FMath::RoundToInt(Preset.WindMotionDisableDistanceM * 100) : 0;
    Component.InstanceStartCullDistance = FMath::RoundToInt(Preset.CullDistanceM * 75);
    Component.InstanceEndCullDistance = FMath::RoundToInt(Preset.CullDistanceM * 100);
    if (Preset.BladeMaterial && Mesh)
        for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
            Component.SetMaterial(Slot, Preset.BladeMaterial);
}

UInstancedStaticMeshComponent* NewBlades(AActor& Actor, const UOpenGolfVegetationPreset& Preset, UStaticMesh* Mesh,
    const TMap<UMaterialInterface*, UMaterialInterface*>& MaterialRemap, FName Name, EObjectFlags Flags)
{
    auto* Blades = NewObject<UInstancedStaticMeshComponent>(&Actor, Name, Flags);
    ConfigureGrassComponent(*Blades, Preset, Mesh);
    for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
        if (UMaterialInterface* const* Course = MaterialRemap.Find(Blades->GetMaterial(Slot)))
            Blades->SetMaterial(Slot, *Course);
    return Blades;
}

void FGroundMesh::Add(const UStaticMeshComponent& Component, const FBox2D& WorldBox)
{
    const UStaticMesh* Mesh = Component.GetStaticMesh();
    const UBodySetup* Body = Mesh ? Mesh->GetBodySetup() : nullptr;
    if (!Body)
        return;
    const FTransform ToWorld = Component.GetComponentTransform();
    // The collision shapes are shared and never change once made; holding them keeps them alive for Finish.
    for (const Chaos::FTriangleMeshImplicitObjectPtr& Trimesh : Body->TriMeshGeometries)
        if (Trimesh)
            Pending.Add([Trimesh, ToWorld, WorldBox](FGroundMesh& Ground)
            {
                const auto& Particles = Trimesh->Particles();
                TArray<FVector> World;
                World.SetNumUninitialized(int32(Particles.Size()));
                for (int32 I = 0; I < World.Num(); ++I)
                    World[I] = ToWorld.TransformPosition(FVector(Particles.GetX(I)));
                auto AddTriangle = [&](int32 IA, int32 IB, int32 IC)
                {
                    FTriangle T{World[IA], World[IB], World[IC]};
                    T.Bounds = FBox2D(FVector2D(T.A), FVector2D(T.A));
                    T.Bounds += FVector2D(T.B);
                    T.Bounds += FVector2D(T.C);
                    if (!T.Bounds.Intersect(WorldBox))
                        return;
                    T.Normal = FVector::CrossProduct(T.B - T.A, T.C - T.A).GetSafeNormal();
                    if (T.Normal.Z < 0)
                        T.Normal = -T.Normal;
                    Ground.Triangles.Add(T);
                };
                const Chaos::FTrimeshIndexBuffer& Elements = Trimesh->Elements();
                if (Elements.RequiresLargeIndices())
                    for (const auto& Index : Elements.GetLargeIndexBuffer())
                        AddTriangle(Index[0], Index[1], Index[2]);
                else
                    for (const auto& Index : Elements.GetSmallIndexBuffer())
                        AddTriangle(Index[0], Index[1], Index[2]);
            });
}

void FGroundMesh::Finish()
{
    for (const TFunction<void(FGroundMesh&)>& Read : Pending)
        Read(*this);
    Pending.Empty();
    Bounds = FBox2D(ForceInit);
    for (const FTriangle& T : Triangles)
        Bounds += T.Bounds;
    CellStart.Reset();
    CellItems.Reset();
    if (Triangles.IsEmpty())
    {
        Cells = FIntPoint::ZeroValue;
        return;
    }
    Cells = FIntPoint(FMath::Max(1, FMath::CeilToInt((Bounds.Max.X - Bounds.Min.X) / CellCm)), FMath::Max(1, FMath::CeilToInt((Bounds.Max.Y - Bounds.Min.Y) / CellCm)));
    auto CellRange = [this](const FBox2D& Box, FIntPoint& Low, FIntPoint& High)
    {
        Low = FIntPoint(FMath::Clamp(FMath::FloorToInt((Box.Min.X - Bounds.Min.X) / CellCm), 0, Cells.X - 1),
            FMath::Clamp(FMath::FloorToInt((Box.Min.Y - Bounds.Min.Y) / CellCm), 0, Cells.Y - 1));
        High = FIntPoint(FMath::Clamp(FMath::FloorToInt((Box.Max.X - Bounds.Min.X) / CellCm), 0, Cells.X - 1),
            FMath::Clamp(FMath::FloorToInt((Box.Max.Y - Bounds.Min.Y) / CellCm), 0, Cells.Y - 1));
    };
    // Two passes, counting then filling, keep every cell's list in one array.
    TArray<int32> Counts;
    Counts.SetNumZeroed(Cells.X * Cells.Y);
    for (const FTriangle& T : Triangles)
    {
        FIntPoint Low, High;
        CellRange(T.Bounds, Low, High);
        for (int32 Y = Low.Y; Y <= High.Y; ++Y)
            for (int32 X = Low.X; X <= High.X; ++X)
                ++Counts[Y * Cells.X + X];
    }
    CellStart.SetNumUninitialized(Counts.Num() + 1);
    CellStart[0] = 0;
    for (int32 I = 0; I < Counts.Num(); ++I)
        CellStart[I + 1] = CellStart[I] + Counts[I];
    CellItems.SetNumUninitialized(CellStart.Last());
    TArray<int32> Fill(CellStart);
    for (int32 Index = 0; Index < Triangles.Num(); ++Index)
    {
        FIntPoint Low, High;
        CellRange(Triangles[Index].Bounds, Low, High);
        for (int32 Y = Low.Y; Y <= High.Y; ++Y)
            for (int32 X = Low.X; X <= High.X; ++X)
                CellItems[Fill[Y * Cells.X + X]++] = Index;
    }
}

bool FGroundMesh::GroundAt(const FVector& WorldPosition, FVector& Position, FVector& Normal) const
{
    if (Cells.X == 0 || !Bounds.IsInsideOrOn(FVector2D(WorldPosition)))
        return false;
    const int32 X = FMath::Clamp(FMath::FloorToInt((WorldPosition.X - Bounds.Min.X) / CellCm), 0, Cells.X - 1);
    const int32 Y = FMath::Clamp(FMath::FloorToInt((WorldPosition.Y - Bounds.Min.Y) / CellCm), 0, Cells.Y - 1);
    const int32 Cell = Y * Cells.X + X;
    bool bFound = false;
    double Highest = TNumericLimits<double>::Lowest();
    for (int32 Item = CellStart[Cell]; Item < CellStart[Cell + 1]; ++Item)
    {
        const FTriangle& T = Triangles[CellItems[Item]];
        if (!T.Bounds.IsInsideOrOn(FVector2D(WorldPosition)))
            continue;
        // Plan barycentric coordinates; a point on a shared edge belongs to both triangles, which agree there.
        const double E1X = T.B.X - T.A.X, E1Y = T.B.Y - T.A.Y, E2X = T.C.X - T.A.X, E2Y = T.C.Y - T.A.Y;
        const double Det = E1X * E2Y - E2X * E1Y;
        if (FMath::Abs(Det) < UE_SMALL_NUMBER)
            continue;
        const double PX = WorldPosition.X - T.A.X, PY = WorldPosition.Y - T.A.Y;
        const double U = (PX * E2Y - E2X * PY) / Det, V = (E1X * PY - PX * E1Y) / Det;
        constexpr double Tolerance = 1e-7;
        if (U < -Tolerance || V < -Tolerance || U + V > 1 + Tolerance)
            continue;
        const double Z = T.A.Z + U * (T.B.Z - T.A.Z) + V * (T.C.Z - T.A.Z);
        // Faces meeting at the point give the same height: the later one wins.
        constexpr double TieCm = 1e-6;
        if (!bFound || Z > Highest - TieCm)
        {
            Highest = Z;
            Normal = T.Normal;
            bFound = true;
        }
    }
    if (bFound)
        Position = FVector(WorldPosition.X, WorldPosition.Y, Highest);
    return bFound;
}

FGroundSquares GroundSquares(const AOpenGolfTerrainArea& Area)
{
    FGroundSquares Squares;
    for (const AActor* Actor : Area.GeneratedActors)
    {
        const AStaticMeshActor* Ground = Cast<AStaticMeshActor>(Actor);
        if (!IsValid(Ground) || !Ground->GetStaticMeshComponent())
            continue;
        for (const FName& Tag : Ground->Tags)
        {
            // Tile_<x>_<y>, either number possibly negative (OpenGolfAssetNames::TileTag).
            FString Text = Tag.ToString(), X, Y;
            if (Text.RemoveFromStart(TEXT("Tile_")) && Text.Split(TEXT("_"), &X, &Y) && X.IsNumeric() && Y.IsNumeric())
                Squares.FindOrAdd(FIntPoint(FCString::Atoi(*X), FCString::Atoi(*Y))).Add(Ground->GetStaticMeshComponent());
        }
    }
    return Squares;
}

FBox2D WorldBox(const FTransform& Terrain, FIntPoint Square, double MarginCm)
{
    const FBox2D Box = SquareBox(Square);
    FBox2D World(ForceInit);
    for (const FVector2D Corner : {Box.Min, FVector2D(Box.Max.X, Box.Min.Y), Box.Max, FVector2D(Box.Min.X, Box.Max.Y)})
        World += FVector2D(Terrain.TransformPosition(FVector(Corner * 100, 0)));
    return World.ExpandBy(MarginCm);
}

void AddSquareGround(FGroundMesh& Ground, const FGroundSquares& Squares, const FTransform& Terrain, FIntPoint Square)
{
    const FBox2D Box = WorldBox(Terrain, Square, 100);
    for (int32 DY = -1; DY <= 1; ++DY)
        for (int32 DX = -1; DX <= 1; ++DX)
            if (const TArray<const UStaticMeshComponent*>* Components = Squares.Find(Square + FIntPoint(DX, DY)))
                for (const UStaticMeshComponent* Component : *Components)
                    Ground.Add(*Component, Box);
}
} // namespace OpenGolfCourseTurf
