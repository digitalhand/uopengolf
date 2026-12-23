// SPDX-License-Identifier: MIT
#include "OpenGolfTerrain.h"
#include "OpenGolfBoundaryIndex.h"
#include "OpenGolfRegionIndex.h"
#include "Async/ParallelFor.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "OpenFairwayBall.h"
#include "OpenFairway/Polygon.h"

namespace
{
    double Cross(FVector2D A, FVector2D B)
    {
        return A.X * B.Y - A.Y * B.X;
    }
    bool SegmentsCross(FVector2D A, FVector2D B, FVector2D C, FVector2D D)
    {
        const double AB = Cross(B - A, C - A) * Cross(B - A, D - A);
        const double CD = Cross(D - C, A - C) * Cross(D - C, B - C);
        return AB < 0 && CD < 0;
    }
    bool Finite(FVector2D V)
    {
        return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y);
    }

    /**
     * Edge tiles leave the edge to the blade material, so they need tiled placement, no boundary clearance, and a list
     * of other surfaces to cross onto.
     */
    bool ValidEdgeOverlap(const UOpenGolfVegetationPreset& Preset)
    {
        if (!FMath::IsFinite(Preset.EdgeOverlapM) || Preset.EdgeOverlapM < 0 || Preset.EdgeOverlapM > 0.25f)
            return false;
        // A boundary kind's edge tiles cross onto whatever lies across its line, so it names no surfaces.
        return Preset.EdgeOverlapM == 0 ||
            (Preset.PlacementPattern == EOpenGolfPlacementPattern::Tiled && Preset.BoundaryClearanceM == 0 &&
                (!Preset.BoundaryKind.IsNone() ||
                    (!Preset.EdgeOverlapSurfaces.IsEmpty() && !Preset.EdgeOverlapSurfaces.Contains(Preset.Surface))));
    }

    bool ValidPreset(const UOpenGolfVegetationPreset* Preset)
    {
        if (!Preset || !FMath::IsFinite(Preset->FairwayClearanceM) || Preset->FairwayClearanceM < 0 || !FMath::IsFinite(Preset->SpacingM) || Preset->SpacingM < 0.1f || Preset->ScaleRange.X <= 0 ||
            Preset->ScaleRange.Y < Preset->ScaleRange.X || Preset->MaximumSlopeDeg < 0 || Preset->MaximumSlopeDeg > 60)
            return false;
        if (!FMath::IsFinite(Preset->MinimumDistanceFromPlayM) || !FMath::IsFinite(Preset->MaximumDistanceFromPlayM) ||
            Preset->MinimumDistanceFromPlayM < 0 || Preset->MaximumDistanceFromPlayM < 0 ||
            (Preset->MaximumDistanceFromPlayM > 0 && Preset->MaximumDistanceFromPlayM <= Preset->MinimumDistanceFromPlayM))
            return false;
        if (Preset->PlacementPattern != EOpenGolfPlacementPattern::JitteredGrid &&
            Preset->PlacementPattern != EOpenGolfPlacementPattern::RandomSeparated &&
            Preset->PlacementPattern != EOpenGolfPlacementPattern::Tiled)
            return false;
        if (Preset->bFillVisualFairwayCollar && (Preset->PlacementPattern != EOpenGolfPlacementPattern::Tiled ||
            Preset->Surface != EOpenFairwaySurface::Rough || Preset->VisualFairwayCollarWidthM <= 0 || Preset->RoughEdgeTaperM > 0))
            return false;
        if (!ValidEdgeOverlap(*Preset))
            return false;
        if (Preset->PlacementPattern == EOpenGolfPlacementPattern::Tiled)
        {
            if (Preset->Kind != EOpenGolfVegetationKind::GroundCover || Preset->Tiles.IsEmpty() ||
                !FMath::IsFinite(Preset->MaximumTileTiltDeg) || Preset->MaximumTileTiltDeg < 0 || Preset->MaximumTileTiltDeg > 45 ||
                !FMath::IsFinite(Preset->TileSinkM) || Preset->TileSinkM < 0 || Preset->TileSinkM > 0.2f ||
                !FMath::IsFinite(Preset->RoughEdgeTaperM) || Preset->RoughEdgeTaperM < 0 ||
                !FMath::IsFinite(Preset->VisualFairwayCollarWidthM) || Preset->VisualFairwayCollarWidthM < 0 || Preset->VisualFairwayCollarWidthM > 2 ||
                !FMath::IsFinite(Preset->BoundaryClearanceM) || Preset->BoundaryClearanceM < 0)
                return false;
            for (int32 I = 0; I < Preset->Tiles.Num(); ++I)
            {
                const auto& Tile = Preset->Tiles[I];
                // Each size halves the one before, so four smaller tiles fill a larger cell exactly.
                if (!FMath::IsFinite(Tile.SizeM) || Tile.SizeM < 0.05f || Tile.Meshes.IsEmpty() || Tile.Meshes.Contains(nullptr) ||
                    (I > 0 && !FMath::IsNearlyEqual(Tile.SizeM * 2, Preset->Tiles[I - 1].SizeM, 0.001f)))
                    return false;
            }
        }
        if (Preset->PlacementPattern == EOpenGolfPlacementPattern::RandomSeparated &&
            (!FMath::IsFinite(Preset->MinimumSeparationM) || Preset->MinimumSeparationM < 0.1f))
            return false;
        if (Preset->Kind != EOpenGolfVegetationKind::Tree)
            return true;
        // A wood proxy or canopy volume follows one tree shape, so it cannot serve several meshes.
        if ((Preset->TreeCollisionMesh || Preset->TreeCanopyMesh) && Preset->Meshes.Num() > 1)
            return false;
        if (Preset->TreeCollisionMesh)
            return true;
        return (FMath::IsFinite(Preset->TrunkColliderRadiusM) && FMath::IsFinite(Preset->TrunkColliderHeightM) &&
                   Preset->TrunkColliderRadiusM >= 0.05f && Preset->TrunkColliderHeightM >= 0.5f);
    }

    /** The point on the closed Outline nearest Point, with its distance (as OpenFairway::Polygon::DistanceToOutline). */
    FVector2D NearestOnOutline(const TArray<FVector2D>& Outline, FVector2D Point, double& OutDistance)
    {
        FVector2D Nearest = Outline[0];
        double NearestSq = TNumericLimits<double>::Max();
        for (int32 I = 0; I < Outline.Num(); ++I)
        {
            const FVector2D A = Outline[I], Edge = Outline[(I + 1) % Outline.Num()] - A;
            const double T = Edge.SizeSquared() > UE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Point - A, Edge) / Edge.SizeSquared(), 0.0, 1.0) : 0;
            const FVector2D OnEdge = A + Edge * T;
            const double DistanceSq = FVector2D::DistSquared(Point, OnEdge);
            if (DistanceSq < NearestSq)
            {
                NearestSq = DistanceSq;
                Nearest = OnEdge;
            }
        }
        OutDistance = FMath::Sqrt(NearestSq);
        return Nearest;
    }
} // namespace

const FName AOpenGolfTerrainArea::GeneratedTag(TEXT("OpenGolf.Terrain.Generated"));
const FName AOpenGolfTerrainArea::VegetationTag(TEXT("OpenGolf.Terrain.Vegetation"));
const FName AOpenGolfTerrainArea::TreesTag(TEXT("OpenGolf.Terrain.Trees"));
const FName AOpenGolfTerrainArea::TreeCollidersTag(TEXT("OpenGolf.Terrain.TreeColliders"));
const FName AOpenGolfTerrainArea::TreeCanopyTag(TEXT("OpenGolf.Terrain.TreeCanopy"));
const FName AOpenGolfTerrainArea::BoundarySurfaceTag(TEXT("OpenGolf.Terrain.BoundarySurface"));
const FName AOpenGolfTerrainArea::BackdropTag(TEXT("OpenGolf.Terrain.Backdrop"));

namespace
{
    const TCHAR* BoundaryGrassPrefix = TEXT("OpenGolf.BoundaryGrass.");
}

const TCHAR* AOpenGolfTerrainArea::GrassJobPrefix = TEXT("OpenGolf.GrassJob.");

FName AOpenGolfTerrainArea::GrassJobTag(const UOpenGolfVegetationPreset& Preset, int32 Tile)
{
    return FName(FString::Printf(TEXT("%s%s#%d"), GrassJobPrefix, *Preset.GetPathName(), Tile));
}

bool AOpenGolfTerrainArea::GrassJob(const AActor& Actor, FString& PresetPath, int32& Tile)
{
    for (const FName Tag : Actor.Tags)
    {
        FString Text = Tag.ToString(), Index;
        if (Text.RemoveFromStart(GrassJobPrefix) && Text.Split(TEXT("#"), &PresetPath, &Index, ESearchCase::CaseSensitive, ESearchDir::FromEnd) &&
            !PresetPath.IsEmpty() && (Index.IsNumeric() || Index == TEXT("-1")))
        {
            Tile = FCString::Atoi(*Index);
            return true;
        }
    }
    return false;
}

void AOpenGolfTerrainArea::StampBoundaryState(const FString& State)
{
    Modify();
    BoundaryStateFingerprint = State;
    if (Definition)
    {
        Definition->Modify();
        Definition->BoundaryStateFingerprint = State;
    }
}

FIntPoint UOpenGolfTerrainDefinition::SquareAt(FVector2D PointM)
{
    return FIntPoint(FMath::FloorToInt(PointM.X / SquareM), FMath::FloorToInt(PointM.Y / SquareM));
}

FName AOpenGolfTerrainArea::BoundaryGrassTag(FName Kind)
{
    return FName(FString(BoundaryGrassPrefix) + Kind.ToString());
}

FName AOpenGolfTerrainArea::BoundaryGrassKind(const AActor& Actor)
{
    for (const FName Tag : Actor.Tags)
    {
        FString Text = Tag.ToString();
        if (Text.RemoveFromStart(BoundaryGrassPrefix) && !Text.IsEmpty())
            return FName(*Text);
    }
    return NAME_None;
}

double UOpenGolfTerrainDefinition::DistanceToOutline(const TArray<FVector2D>& Outline, FVector2D Point)
{
    return OpenFairway::Polygon::DistanceToOutline(Outline, Point);
}

double UOpenGolfTerrainDefinition::DistanceFromOutline(const TArray<FVector2D>& Outline, FVector2D Point)
{
    return OpenFairway::Polygon::DistanceFromOutline(Outline, Point);
}

bool UOpenGolfTerrainDefinition::Contains(const TArray<FVector2D>& Outline, FVector2D Point)
{
    return OpenFairway::Polygon::Contains(Outline, Point);
}

bool UOpenGolfTerrainDefinition::ValidateElevation(FString& Error) const
{
    auto Fail = [&Error](const TCHAR* Message)
    { Error = Message; return false; };
    Error.Reset();
    if (!Finite(MinimumM) || !Finite(MaximumM))
        return Fail(TEXT("Terrain needs finite bounds."));
    if (ElevationM.IsEmpty() && ElevationSize == FIntPoint::ZeroValue)
        return true;
    if (ElevationSize.X < 2 || ElevationSize.Y < 2 || int64(ElevationSize.X) * ElevationSize.Y != ElevationM.Num() ||
        !Finite(ElevationOriginM) || !FMath::IsFinite(ElevationSpacingM) || ElevationSpacingM <= 0)
        return Fail(TEXT("Invalid elevation grid dimensions or spacing."));
    const FVector2D Last = ElevationOriginM + FVector2D(ElevationSize.X - 1, ElevationSize.Y - 1) * ElevationSpacingM;
    if (ElevationOriginM.X > MinimumM.X || ElevationOriginM.Y > MinimumM.Y || Last.X < MaximumM.X || Last.Y < MaximumM.Y)
        return Fail(TEXT("The elevation grid must cover the terrain bounds."));
    for (const float H : ElevationM)
        if (!FMath::IsFinite(H))
            return Fail(TEXT("Elevation contains missing samples."));
    return true;
}

bool UOpenGolfTerrainDefinition::Validate(FString& Error) const
{
    auto Fail = [&Error](const TCHAR* Message)
    { Error = Message; return false; };
    Error.Reset();
    if (!DefaultSurface || !Finite(MinimumM) || !Finite(MaximumM) || !Finite(DetailMinimumM) || !Finite(DetailMaximumM))
        return Fail(TEXT("Terrain needs a default surface and finite bounds."));
    if (!FMath::IsFinite(LandscapeSpacingM) || !FMath::IsFinite(DetailSpacingM) || LandscapeSpacingM < 0.25f || DetailSpacingM < 0.25f)
        return Fail(TEXT("Terrain sample spacing must be at least 0.25 meters."));
    if (!ValidateElevation(Error))
        return false;
    const double Tile = LandscapeSpacingM * 63;
    for (int32 Axis = 0; Axis < 2; ++Axis)
    {
        if (!(MinimumM[Axis] < DetailMinimumM[Axis] && DetailMinimumM[Axis] < DetailMaximumM[Axis] && DetailMaximumM[Axis] < MaximumM[Axis]))
            return Fail(TEXT("The detailed area must sit strictly inside the Landscape bounds."));
        for (double Size : {DetailMinimumM[Axis] - MinimumM[Axis], DetailMaximumM[Axis] - DetailMinimumM[Axis], MaximumM[Axis] - DetailMaximumM[Axis]})
            if (!FMath::IsNearlyEqual(Size / Tile, FMath::RoundToDouble(Size / Tile), 0.00001))
                return Fail(TEXT("Terrain boundaries must align to 63-quad Landscape components."));
    }
    const FVector2D Size = MaximumM - MinimumM;
    if (Size.X / LandscapeSpacingM * Size.Y / LandscapeSpacingM > 2000000 ||
        (DetailMaximumM - DetailMinimumM).X * (DetailMaximumM - DetailMinimumM).Y / FMath::Square(DetailSpacingM) > 200000)
        return Fail(TEXT("Terrain exceeds the two-million Landscape or 200,000 detail sample budget."));
    if (!Finite(LevelTeeCenterM) || !Finite(LevelTeeHalfSizeM) || LevelTeeHalfSizeM.X < 0 || LevelTeeHalfSizeM.Y < 0)
        return Fail(TEXT("The tee box needs a finite center and non-negative half size."));
    for (const auto& Mound : Mounds)
        if (!Finite(Mound.CenterM) || !Finite(Mound.RadiusM) || Mound.RadiusM.X <= 0 || Mound.RadiusM.Y <= 0 || !FMath::IsFinite(Mound.HeightM))
            return Fail(TEXT("Contours need finite centers, heights, and positive radii."));
    for (int32 R = 0; R < Regions.Num(); ++R)
    {
        const auto& Region = Regions[R];
        if (!Region.Surface || Region.Name.IsNone() || Region.OutlineM.Num() < 3 || !FMath::IsFinite(Region.SpacingM) || Region.SpacingM < 0.25f)
            return Fail(TEXT("Every region needs a name, surface, closed outline, and spacing of at least 0.25 meters."));
        double Area = 0;
        for (int32 I = 0; I < Region.OutlineM.Num(); ++I)
        {
            const FVector2D A = Region.OutlineM[I], B = Region.OutlineM[(I + 1) % Region.OutlineM.Num()];
            if (!Finite(A) || A.X <= DetailMinimumM.X || A.Y <= DetailMinimumM.Y || A.X >= DetailMaximumM.X || A.Y >= DetailMaximumM.Y || (B - A).Size() < 0.001)
                return Fail(TEXT("Region outlines must have distinct vertices strictly inside the detailed area."));
            Area += Cross(A, B);
            for (int32 S = 0; S <= R; ++S)
            {
                const auto& Other = Regions[S].OutlineM;
                for (int32 J = 0; J < Other.Num(); ++J)
                    if (SegmentsCross(A, B, Other[J], Other[(J + 1) % Other.Num()]))
                        return Fail(TEXT("Region edges must not cross. Nested outlines are supported."));
            }
        }
        if (FMath::Abs(Area) < 0.001)
            return Fail(TEXT("Region outlines must enclose an area."));
    }
    const TCHAR* PresetError = TEXT("Vegetation presets need valid spacing, positive scales, slope limits, distance bands, and tree collider sizes.");
    for (const UOpenGolfVegetationPreset* Preset : Vegetation)
        if (!ValidPreset(Preset))
            return Fail(PresetError);
    for (const auto& Area : VegetationAreas)
    {
        if (Area.Name.IsNone() || Area.OutlineM.Num() < 3)
            return Fail(TEXT("Every vegetation area needs a name and a closed outline."));
        if (!ValidPreset(Area.Preset))
            return Fail(PresetError);
        for (int32 I = 0; I < Area.OutlineM.Num(); ++I)
        {
            const FVector2D A = Area.OutlineM[I], B = Area.OutlineM[(I + 1) % Area.OutlineM.Num()];
            if (!Finite(A) || A.X < MinimumM.X || A.Y < MinimumM.Y || A.X > MaximumM.X || A.Y > MaximumM.Y || (B - A).Size() < 0.001)
                return Fail(TEXT("Vegetation area outlines must have distinct vertices inside the Landscape bounds."));
        }
    }
    return true;
}

double UOpenGolfTerrainDefinition::DistanceFromPlay(FVector2D PointM) const
{
    double Distance = TNumericLimits<double>::Max();
    for (int32 I = 0; I < Regions.Num(); ++I)
        if (Regions[I].Surface && Regions[I].Surface->Surface != EOpenFairwaySurface::Rough)
            Distance = FMath::Min(Distance, DistanceFromRegion(I, PointM));
    // Turf runs round a natural bank's water as round play, so the rough and its blades reach it from every side.
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        if (Bed.SurroundedByTurf())
            Distance = FMath::Min(Distance, DistanceFromOutline(Bed.OutlineM, PointM));
    return Distance;
}

double UOpenGolfTerrainDefinition::PlayBandFill(FVector2D PointM) const
{
    double Fill = TNumericLimits<double>::Lowest();
    for (int32 I = 0; I < Regions.Num(); ++I)
    {
        const FOpenGolfTerrainRegion& Region = Regions[I];
        if (Region.Surface && Region.Surface->bFillPlayBand && Region.OutlineM.Num() >= 3)
        {
            const double Edge = RegionDistanceTo(I, PointM);
            Fill = FMath::Max(Fill, RegionContains(I, PointM) ? Edge : -Edge);
        }
    }
    return Fill;
}

bool UOpenGolfTerrainDefinition::Scatter(const UOpenGolfVegetationPreset& Preset, const TArray<FVector2D>* AreaOutlineM, FGroundQuery Ground,
    TArray<FOpenGolfScatterPoint>& OutPoints, FString& Error, double TerrainYawDeg, const TSet<FIntPoint>* Squares) const
{
    Error.Reset();
    OutPoints.Reset();
    if (!DefaultSurface || !ValidPreset(&Preset))
    {
        Error = TEXT("Vegetation needs a default surface and valid placement settings.");
        return false;
    }
    if (Preset.PlacementPattern == EOpenGolfPlacementPattern::Tiled)
        return ScatterTiles(Preset, AreaOutlineM, Ground, OutPoints, Error, TerrainYawDeg, Squares);
    if (Squares)
    {
        // Separated and grid placement is not square by square: each square is its own area.
        TArray<FOpenGolfScatterPoint> Square;
        for (const FIntPoint& Cell : *Squares)
        {
            const FVector2D Min = FVector2D(Cell) * SquareM, Max = Min + FVector2D(SquareM);
            const TArray<FVector2D> Outline = {Min, FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y)};
            if (!Scatter(Preset, &Outline, Ground, Square, Error, TerrainYawDeg))
                return false;
            OutPoints.Append(MoveTemp(Square));
            if (OutPoints.Num() > MaxScatterPoints)
            {
                OutPoints.Reset();
                Error = FString::Printf(TEXT("Vegetation exceeds %s instances per preset."), *FString::FormatAsNumber(MaxScatterPoints));
                return false;
            }
        }
        return true;
    }
    FVector2D Minimum = DetailMinimumM, Maximum = DetailMaximumM;
    if (AreaOutlineM)
    {
        const FBox2D Box(*AreaOutlineM);
        Minimum = FVector2D::Max(Box.Min, MinimumM);
        Maximum = FVector2D::Min(Box.Max, MaximumM);
    }
    const bool bTree = Preset.Kind == EOpenGolfVegetationKind::Tree;
    const bool bBanded = Preset.MinimumDistanceFromPlayM > 0 || Preset.MaximumDistanceFromPlayM > 0;
    FRandomStream Random(Preset.Seed);
    const double Step = Preset.SpacingM;
    const bool bRandom = Preset.PlacementPattern == EOpenGolfPlacementPattern::RandomSeparated;
    TMap<FIntPoint, TArray<FVector2D>> Occupied;
    auto CellAt = [&Preset](FVector2D P)
    {
        return FIntPoint(FMath::FloorToInt(P.X / Preset.MinimumSeparationM), FMath::FloorToInt(P.Y / Preset.MinimumSeparationM));
    };
    // Boundary placement: the preset's kind of face stands in for its surface, and the faces' edges for the outlines.
    const bool bByKind = !Preset.BoundaryKind.IsNone() && !BoundaryFaces.IsEmpty();
    TOptional<FOpenGolfBoundaryIndex> Faces;
    if (bByKind)
        Faces.Emplace(BoundaryFaces);
    auto Place = [&](FVector2D P)
    {
        if ((AreaOutlineM && !Contains(*AreaOutlineM, P)) || KeepOutDistance(P) < 0.5)
            return;
        if (bByKind)
        {
            if (Faces->KindAt(P) != Preset.BoundaryKind ||
                Faces->DistanceToKindEdge(P, Preset.BoundaryKind, Preset.BoundaryClearanceM) < Preset.BoundaryClearanceM)
                return;
        }
        else
        {
            if (SurfaceAt(P)->Surface != Preset.Surface)
                return;
            for (const auto& R : Regions)
                if (DistanceToOutline(R.OutlineM, P) < Preset.BoundaryClearanceM)
                    return;
        }
        if (bBanded)
        {
            const double FromPlay = Preset.bUseDistanceSurface ? DistanceFromSurface(P, Preset.DistanceSurface) : DistanceFromPlay(P);
            // A band measured from all play reaches all through a mapped rough (bFillPlayBand).
            const bool bBeyond = Preset.MaximumDistanceFromPlayM > 0 && FromPlay > Preset.MaximumDistanceFromPlayM &&
                (Preset.bUseDistanceSurface || PlayBandFill(P) < 0);
            if (FromPlay < Preset.MinimumDistanceFromPlayM || bBeyond)
                return;
        }
        if (Preset.FairwayClearanceM > 0 && DistanceFromSurface(P, EOpenFairwaySurface::Fairway) < Preset.FairwayClearanceM)
            return;
        FIntPoint Cell = FIntPoint::ZeroValue;
        if (bRandom)
        {
            Cell = CellAt(P);
            for (int32 DY = -1; DY <= 1; ++DY)
                for (int32 DX = -1; DX <= 1; ++DX)
                    if (const auto* Neighbors = Occupied.Find(Cell + FIntPoint(DX, DY)))
                        for (const FVector2D Other : *Neighbors)
                            if ((P - Other).SizeSquared() < FMath::Square(Preset.MinimumSeparationM))
                                return;
        }
        FVector GroundPosition, Normal;
        if (!Ground(P, GroundPosition, Normal) || Normal.Z < FMath::Cos(FMath::DegreesToRadians(Preset.MaximumSlopeDeg)))
            return;
        FOpenGolfScatterPoint& Point = OutPoints.Emplace_GetRef();
        const FQuat Rotation = bTree ? FQuat(FVector::UpVector, Random.FRandRange(0.f, 2.f * PI))
                                     : FQuat(Normal, Random.FRandRange(0.f, 2.f * PI)) * FQuat::FindBetweenNormals(FVector::UpVector, Normal);
        const double Scale = Random.FRandRange(Preset.ScaleRange.X, Preset.ScaleRange.Y);
        Point.Transform = FTransform(Rotation, GroundPosition, FVector(Scale));
        Point.Seed = Random.RandHelper(MAX_int32);
        if (bRandom)
            Occupied.FindOrAdd(Cell).Add(P);
    };
    if (bRandom)
    {
        const FVector2D Size = Maximum - Minimum;
        if (Size.X <= 0 || Size.Y <= 0)
            return true;
        double Area = Size.X * Size.Y;
        if (AreaOutlineM)
        {
            Area = 0;
            for (int32 I = 0; I < AreaOutlineM->Num(); ++I)
                Area += Cross((*AreaOutlineM)[I], (*AreaOutlineM)[(I + 1) % AreaOutlineM->Num()]);
            Area = FMath::Min(FMath::Abs(Area) * 0.5, Size.X * Size.Y);
        }
        const double Requested = FMath::CeilToDouble(Area / FMath::Square(Step));
        if (Requested > MaxScatterPoints)
        {
            Error = FString::Printf(TEXT("Vegetation exceeds %s candidates per preset. Increase spacing."), *FString::FormatAsNumber(MaxScatterPoints));
            return false;
        }
        const int32 Target = static_cast<int32>(Requested);
        for (int32 Attempt = 0; Attempt < Target * 24 && OutPoints.Num() < Target; ++Attempt)
            Place(FVector2D(Random.FRandRange(Minimum.X, Maximum.X), Random.FRandRange(Minimum.Y, Maximum.Y)));
    }
    else
    {
        // Keep the original grid and random draw order for existing grass presets.
        const double FirstOffset = AreaOutlineM ? Step * 0.5 : Step;
        const double EndMargin = AreaOutlineM ? 0.0 : Step;
        for (double Y = Minimum.Y + FirstOffset; Y < Maximum.Y - EndMargin; Y += Step)
            for (double X = Minimum.X + FirstOffset; X < Maximum.X - EndMargin; X += Step)
            {
                Place(FVector2D(X + Random.FRandRange(-0.4f, 0.4f) * Step, Y + Random.FRandRange(-0.4f, 0.4f) * Step));
                if (OutPoints.Num() > MaxScatterPoints)
                {
                    Error = FString::Printf(TEXT("Vegetation exceeds %s instances per preset. Increase spacing."), *FString::FormatAsNumber(MaxScatterPoints));
                    OutPoints.Reset();
                    return false;
                }
            }
    }
    return true;
}

double UOpenGolfTerrainDefinition::HeightBeforeWaterBeds(FVector2D PointM) const
{
    double Height = 0;
    for (const auto& Mound : Mounds)
    {
        if (Mound.RadiusM.X <= 0 || Mound.RadiusM.Y <= 0)
            continue;
        const FVector2D Delta = (PointM - Mound.CenterM) / Mound.RadiusM;
        Height += Mound.HeightM * FMath::Exp(-Delta.SizeSquared() * 2.0);
    }
    if (const double Tee = TeeBoxDistance(PointM); Tee < TNumericLimits<double>::Max())
    {
        // Level across the box, then ease back to the contours over one half-side.
        const double T = FMath::Clamp(Tee / LevelTeeHalfSizeM.GetMax(), 0.0, 1.0);
        Height *= T * T * (3 - 2 * T);
    }
    if (ElevationSize.X >= 2 && ElevationSize.Y >= 2 && ElevationSpacingM > 0 &&
        int64(ElevationSize.X) * ElevationSize.Y == ElevationM.Num())
    {
        const FVector2D Grid = (PointM - ElevationOriginM) / ElevationSpacingM;
        const double X = FMath::Clamp(Grid.X, 0.0, double(ElevationSize.X - 1));
        const double Y = FMath::Clamp(Grid.Y, 0.0, double(ElevationSize.Y - 1));
        const int32 Col = FMath::Min(FMath::FloorToInt(X), ElevationSize.X - 2);
        const int32 Row = FMath::Min(FMath::FloorToInt(Y), ElevationSize.Y - 2);
        const int32 South = Row * ElevationSize.X + Col;
        const int32 North = South + ElevationSize.X;
        Height += FMath::Lerp(FMath::Lerp(ElevationM[South], ElevationM[South + 1], X - Col),
            FMath::Lerp(ElevationM[North], ElevationM[North + 1], X - Col), Y - Row);
    }
    return Height;
}

double UOpenGolfTerrainDefinition::HeightAt(FVector2D PointM) const
{
    double Height = HeightBeforeWaterBeds(PointM);
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        Height = Bed.Carve(PointM, Height);
    return Height;
}

void FOpenGolfWaterBed::UpdateBounds()
{
    BoundsM = OutlineM.Num() >= 3 ? FBox2D(OutlineM) : FBox2D(ForceInit);
}

double FOpenGolfWaterBed::Carve(FVector2D PointM, double Ground) const
{
    if (OutlineM.Num() < 3)
        return Ground;
    const double Reach = ReachM();
    if (BoundsM.bIsValid && !BoundsM.ExpandBy(Reach).IsInsideOrOn(PointM))
        return Ground;
    const bool bInside = OpenFairway::Polygon::Contains(OutlineM, PointM);
    if (Reach > 0)
    {
        // A natural bank's face takes its height at the water's edge from the nearest point of the edge, so it is the same
        // all the way across.
        double Edge = 0.0;
        const FVector2D OnEdge = NearestOnOutline(OutlineM, PointM, Edge);
        return NaturalBank(OnEdge, bInside ? -Edge : Edge, Ground);
    }
    if (!bInside)
        return Ground;
    const double Edge = OpenFairway::Polygon::DistanceToOutline(OutlineM, PointM);
    const double Crest = Ground;
    // Round a natural bank into the turf at its crest. A cut bank starts steep and eases to its foot.
    double Top = Crest, Inside = Edge;
    if (LipWidthM > 0)
    {
        const double Foot = FMath::Min(Crest, LevelM - LipFootM);
        if (Edge < LipWidthM)
        {
            const double S = Edge / LipWidthM;
            const double Drop = bNaturalBank ? FMath::SmoothStep(0.0, 1.0, S) : S * (2 - S);
            return FMath::Lerp(Crest, Foot, Drop);
        }
        Top = Foot;
        Inside = Edge - LipWidthM;
    }
    const double T = BankWidthM > 0 ? FMath::Clamp(Inside / BankWidthM, 0.0, 1.0) : 1.0;
    // A pond's bank: it falls away from the edge (or the cut's foot), so the water deepens at once, and levels out
    // onto the bed.
    return FMath::Min(Crest, FMath::Lerp(Top, LevelM - DepthM, T * (2 - T)));
}

double FOpenGolfWaterBed::BankNoise(FVector2D PointM)
{
    // Two octaves of Perlin noise in plan (about 9 m and 3 m across).
    const double Noise = 0.7 * FMath::PerlinNoise2D(PointM / 9.0 + FVector2D(17.3, 41.9)) +
        0.3 * FMath::PerlinNoise2D(PointM / 3.0 + FVector2D(-63.1, 5.7));
    return FMath::SmoothStep(0.0, 1.0, FMath::Clamp(0.5 + 0.75 * Noise, 0.0, 1.0));
}

double FOpenGolfWaterBed::BankCurvature() const
{
    if (!bNaturalBank || BankSlopeWidthM <= 0 || BankHeightM <= 0)
        return 0.0;
    // The parabola runs BankSlopeWidthM from the waterline, FaceFootM above its foot, to the top of a bank BankHeightM
    // tall.
    const double FootDepth = FMath::Min(FaceFootM, DepthM);
    return FMath::Square((FMath::Sqrt(BankHeightM + FootDepth) - FMath::Sqrt(FootDepth)) / BankSlopeWidthM);
}

double FOpenGolfWaterBed::CrestReachM() const
{
    const double K = BankCurvature();
    if (K <= 0)
        return 0.0;
    // Where the face, from its lowest edge, stands the tallest bank and its roll over the water.
    const double FootDepth = FMath::Min(FaceFootM, DepthM);
    return (FMath::Sqrt(FaceTallestM + LipRollM + FootDepth) - FMath::Sqrt(EdgeHeightMinM + FootDepth)) / FMath::Sqrt(K);
}

namespace
{
    /** Where a natural bank's face, of curvature K, has its foot: inside the edge, which it crosses EdgeHeight over the water. */
    double FaceFoot(double K, double EdgeHeight, double FootDepth)
    {
        return -FMath::Sqrt((EdgeHeight + FootDepth) / K);
    }
} // namespace

double FOpenGolfWaterBed::FaceFootInsetM() const
{
    const double K = BankCurvature();
    return K > 0 ? -FaceFoot(K, FMath::Max(EdgeHeightMinM, EdgeHeightMaxM), FMath::Min(FaceFootM, DepthM)) : 0.0;
}

double FOpenGolfWaterBed::NaturalBank(FVector2D OnEdgeM, double XM, double Ground) const
{
    const double K = BankCurvature();
    if (K <= 0 || XM >= ReachM())
        return Ground;
    const double FootDepth = FMath::Min(FaceFootM, DepthM);
    const double EdgeHeight = FMath::Lerp(EdgeHeightMinM, FMath::Max(EdgeHeightMinM, EdgeHeightMaxM), BankNoise(OnEdgeM));
    const double Foot = FaceFoot(K, EdgeHeight, FootDepth);
    double Bank;
    if (XM >= Foot)
    {
        // The face curves inward: level at its foot under the water, steeper the higher it stands.
        Bank = LevelM - FootDepth + K * FMath::Square(XM - Foot);
        if (GradeReachM > 0)
        {
            // Ground taller than the face slopes down to the face's top at 1 in GradeRunM, rolling into it (a smooth
            // minimum of width GradeRollM), instead of stepping up past it.
            const double Top = Foot + FMath::Sqrt((FaceTallestM + FootDepth) / K);
            const double Slope = LevelM + FaceTallestM + (XM - Top) / GradeRunM;
            const double Roll = FMath::Max(GradeRollM - FMath::Abs(Slope - Bank), 0.0) / GradeRollM;
            Bank = FMath::Min(Bank, Slope) - Roll * Roll * GradeRollM * 0.25;
        }
    }
    else
    {
        // Past the foot the bank falls away again, as a pond's does, over a short rounded knee (a smooth maximum with
        // 0 of width Knee), and levels out onto the bed BankWidthM further in.
        constexpr double Knee = 0.05;
        const double S = BankWidthM > 0 ? (Foot - XM) / BankWidthM * (1 + Knee) - Knee : 1.0;
        const double T = FMath::Clamp(S >= Knee ? S : S <= -Knee ? 0.0 : FMath::Square(S + Knee) / (4 * Knee), 0.0, 1.0);
        Bank = FMath::Lerp(LevelM - FootDepth, LevelM - DepthM, T * (2 - T));
    }
    // A smooth minimum rolls the face's top over into the turf.
    const double Blend = FMath::Max(LipRollM - FMath::Abs(Ground - Bank), 0.0) / LipRollM;
    const double Height = FMath::Min(Ground, Bank) - Blend * Blend * LipRollM * 0.25;
    // Outside the edge the roll never takes the ground under the water.
    return XM > 0 ? FMath::Max(Height, FMath::Min(Ground, LevelM)) : Height;
}

double FOpenGolfWaterBed::MeasureGradeReach(TFunctionRef<double(FVector2D)> Ground) const
{
    const double Crest = CrestReachM();
    const int32 Count = OutlineM.Num();
    if (Crest <= 0 || Count < 3)
        return 0.0;
    double Area = 0.0;
    for (int32 I = 0; I < Count; ++I)
        Area += FVector2D::CrossProduct(OutlineM[I], OutlineM[(I + 1) % Count]);
    // Outward is right of the walk round an anticlockwise outline.
    const double Side = Area > 0 ? 1.0 : -1.0;
    auto Out = [Side](FVector2D Along) { return FVector2D(Along.Y, -Along.X).GetSafeNormal() * Side; };
    // The slope from the face's top, measured from the face's furthest reach so it stands no higher than any face's own:
    // where the ground is within the turf's roll of it, the bed changes it.
    constexpr double Step = 0.25;
    double Reach = 0.0;
    auto Walk = [&](FVector2D From, FVector2D Normal)
    {
        if (Normal.IsNearlyZero())
            return;
        for (double X = Crest; X <= MaxGradeReachM; X += Step)
            if (Ground(From + Normal * X) - LevelM + LipRollM > FaceTallestM + (X - Crest) / GradeRunM)
                Reach = FMath::Max(Reach, X);
    };
    for (int32 I = 0; I < Count; ++I)
    {
        const FVector2D Before = OutlineM[(I + Count - 1) % Count], Here = OutlineM[I], After = OutlineM[(I + 1) % Count];
        // Each point along the bisector of its corner, and each side's middle straight out from it.
        Walk(Here, Out((Here - Before).GetSafeNormal() + (After - Here).GetSafeNormal()));
        Walk((Here + After) * 0.5, Out(After - Here));
    }
    return Reach > 0 ? FMath::Min(Reach + Step, MaxGradeReachM) : 0.0;
}

double FOpenGolfWaterBed::FaceTopM(FVector2D OnEdgeM, double Ground) const
{
    const double K = BankCurvature();
    if (K <= 0)
        return 0.0;
    const double FootDepth = FMath::Min(FaceFootM, DepthM);
    const double EdgeHeight = FMath::Lerp(EdgeHeightMinM, FMath::Max(EdgeHeightMinM, EdgeHeightMaxM), BankNoise(OnEdgeM));
    const double Rise = Ground - LipRollM - LevelM + FootDepth;
    if (Ground - LevelM <= EdgeHeight || Rise <= 0)
        return 0.0;
    return FMath::Min(FaceFoot(K, EdgeHeight, FootDepth) + FMath::Sqrt(Rise / K), CrestReachM());
}

double FOpenGolfWaterBed::SignedDistance(FVector2D PointM) const
{
    if (OutlineM.Num() < 3)
        return TNumericLimits<double>::Max();
    const double Edge = OpenFairway::Polygon::DistanceToOutline(OutlineM, PointM);
    return OpenFairway::Polygon::Contains(OutlineM, PointM) ? -Edge : Edge;
}

double FOpenGolfWaterBed::ShoreWidthAt(FVector2D PointM) const
{
    if (!HasShore())
        return 0.0;
    const double Low = FMath::Min(ShoreMinWidthM, ShoreMaxWidthM);
    const double High = FMath::Max(ShoreMinWidthM, ShoreMaxWidthM);
    // The shore widens where a natural bank's edge stands tallest (NaturalBank), as the soil shows most there.
    return FMath::Lerp(Low, High, BankNoise(PointM));
}

double FOpenGolfWaterBed::ShoreDistance(FVector2D PointM, double Ground) const
{
    if (OutlineM.Num() < 3)
        return TNumericLimits<double>::Max();
    if (CrestReachM() <= 0)
        return SignedDistance(PointM) - ShoreWidthAt(PointM);
    // A natural bank's soil runs up its face to the turf's roll.
    double Edge = 0.0;
    const FVector2D OnEdge = NearestOnOutline(OutlineM, PointM, Edge);
    const double Signed = OpenFairway::Polygon::Contains(OutlineM, PointM) ? -Edge : Edge;
    return Signed - FMath::Max(FaceTopM(OnEdge, Ground), 0.0) - ShoreWidthAt(PointM);
}

UOpenGolfTerrainDefinition* UOpenGolfTerrainDefinition::MakeWindow(const FBox2D& AreaM, double MarginM, UObject* Outer) const
{
    auto* Window = NewObject<UOpenGolfTerrainDefinition>(Outer ? Outer : GetTransientPackage(), NAME_None, RF_Transient);
    Window->MinimumM = MinimumM;
    Window->MaximumM = MaximumM;
    Window->DetailMinimumM = DetailMinimumM;
    Window->DetailMaximumM = DetailMaximumM;
    Window->LandscapeSpacingM = LandscapeSpacingM;
    Window->DetailSpacingM = DetailSpacingM;
    Window->DefaultSurface = DefaultSurface;
    Window->Mounds = Mounds;
    Window->LevelTeeCenterM = LevelTeeCenterM;
    Window->LevelTeeHalfSizeM = LevelTeeHalfSizeM;
    const FBox2D Reach(AreaM.Min - FVector2D(MarginM), AreaM.Max + FVector2D(MarginM));
    for (const FOpenGolfTerrainRegion& Region : Regions)
        if (!Region.OutlineM.IsEmpty() && FBox2D(Region.OutlineM).Intersect(Reach))
            Window->Regions.Add(Region);
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        if (Bed.OutlineM.Num() >= 3 && FBox2D(Bed.OutlineM).ExpandBy(Bed.ReachM()).Intersect(Reach))
            Window->WaterBeds.Add(Bed);
    TArray<const TArray<FVector2D>*> Outlines;
    for (const FOpenGolfTerrainRegion& Region : Window->Regions)
        Outlines.Add(&Region.OutlineM);
    Window->RegionIndex = MakeShared<const FOpenGolfRegionIndex>(Outlines, Reach);
    Window->ElevationSpacingM = ElevationSpacingM;
    if (ElevationSize.X >= 2 && ElevationSize.Y >= 2 && ElevationSpacingM > 0 && int64(ElevationSize.X) * ElevationSize.Y == ElevationM.Num())
    {
        // One extra sample on every side, so interpolation inside the reach uses the same four samples as the full grid.
        const FVector2D Low = (Reach.Min - ElevationOriginM) / ElevationSpacingM;
        const FVector2D High = (Reach.Max - ElevationOriginM) / ElevationSpacingM;
        const int32 Col0 = FMath::Clamp(FMath::FloorToInt(Low.X) - 1, 0, ElevationSize.X - 2);
        const int32 Row0 = FMath::Clamp(FMath::FloorToInt(Low.Y) - 1, 0, ElevationSize.Y - 2);
        const int32 Col1 = FMath::Clamp(FMath::CeilToInt(High.X) + 1, Col0 + 1, ElevationSize.X - 1);
        const int32 Row1 = FMath::Clamp(FMath::CeilToInt(High.Y) + 1, Row0 + 1, ElevationSize.Y - 1);
        Window->ElevationOriginM = ElevationOriginM + FVector2D(Col0, Row0) * ElevationSpacingM;
        Window->ElevationSize = FIntPoint(Col1 - Col0 + 1, Row1 - Row0 + 1);
        Window->ElevationM.Reserve(Window->ElevationSize.X * Window->ElevationSize.Y);
        for (int32 Row = Row0; Row <= Row1; ++Row)
            Window->ElevationM.Append(&ElevationM[Row * ElevationSize.X + Col0], Window->ElevationSize.X);
    }
    else
    {
        Window->ElevationOriginM = ElevationOriginM;
        Window->ElevationSize = ElevationSize;
        Window->ElevationM = ElevationM;
    }
    return Window;
}

FVector UOpenGolfTerrainDefinition::NormalAt(FVector2D PointM) const
{
    constexpr double Step = 0.02;
    const double DX = HeightAt(PointM + FVector2D(Step, 0)) - HeightAt(PointM - FVector2D(Step, 0));
    const double DY = HeightAt(PointM + FVector2D(0, Step)) - HeightAt(PointM - FVector2D(0, Step));
    return FVector(-DX / (2 * Step), -DY / (2 * Step), 1).GetSafeNormal();
}

double UOpenGolfTerrainDefinition::TeeBoxDistance(FVector2D PointM) const
{
    if (LevelTeeHalfSizeM.X <= 0 || LevelTeeHalfSizeM.Y <= 0)
        return TNumericLimits<double>::Max();
    const FVector2D Q = (PointM - LevelTeeCenterM).GetAbs() - LevelTeeHalfSizeM;
    return FVector2D::Max(Q, FVector2D::ZeroVector).Size() + FMath::Min(Q.GetMax(), 0.0);
}

double UOpenGolfTerrainDefinition::KeepOutDistance(FVector2D PointM, bool bWithNaturalBanks) const
{
    double Distance = TeeBoxDistance(PointM);
    for (int32 I = 0; I < Regions.Num(); ++I)
    {
        const FOpenGolfTerrainRegion& Region = Regions[I];
        if (Region.Surface && Region.Surface->bKeepVegetationOff && Region.OutlineM.Num() >= 3)
        {
            const double Edge = RegionDistanceTo(I, PointM);
            Distance = FMath::Min(Distance, RegionContains(I, PointM) ? -Edge : Edge);
        }
    }
    if (bWithNaturalBanks)
        return FMath::Min(Distance, ShoreDistance(PointM));
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        if (!Bed.SurroundedByTurf())
            Distance = FMath::Min(Distance, Bed.ShoreDistance(PointM, 0.0));
    return Distance;
}

double UOpenGolfTerrainDefinition::WaterDistance(FVector2D PointM) const
{
    double Distance = TNumericLimits<double>::Max();
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        Distance = FMath::Min(Distance, Bed.SignedDistance(PointM));
    return Distance;
}

double UOpenGolfTerrainDefinition::ShoreDistance(FVector2D PointM) const
{
    // A natural bank's face reaches as far as the ground stands high.
    const bool bFaces = WaterBeds.ContainsByPredicate([](const FOpenGolfWaterBed& Bed) { return Bed.CrestReachM() > 0; });
    const double Ground = bFaces ? HeightBeforeWaterBeds(PointM) : 0.0;
    double Distance = TNumericLimits<double>::Max();
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        Distance = FMath::Min(Distance, Bed.ShoreDistance(PointM, Ground));
    return Distance;
}

TArray<float> UOpenGolfTerrainDefinition::ShoreField(FVector2D MinM, FVector2D MaxM, int32 Width, int32 Height) const
{
    TArray<float> Values;
    if (Width <= 0 || Height <= 0 || int64(Width) * Height > 4096 * 4096)
        return Values;
    // Only the beds near the grid are measured; a far one cannot be the nearest within the shader's range.
    const FBox2D Grid(MinM, MaxM);
    TArray<const FOpenGolfWaterBed*> Near;
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        if (Bed.OutlineM.Num() >= 3 && Bed.BoundsM.bIsValid && Bed.BoundsM.ExpandBy(50.0).Intersect(Grid))
            Near.Add(&Bed);
    Values.SetNumUninitialized(int64(Width) * Height * 3);
    const FVector2D Step((MaxM.X - MinM.X) / Width, (MaxM.Y - MinM.Y) / Height);
    // Without a bed near the grid the level is the first bed's, or 0: nothing there is shore.
    const double AnyLevel = Near.IsEmpty() ? (WaterBeds.IsEmpty() ? 0.0 : WaterBeds[0].LevelM) : Near[0]->LevelM;
    const bool bFaces = Near.ContainsByPredicate([](const FOpenGolfWaterBed* Bed) { return Bed->CrestReachM() > 0; });
    ParallelFor(Height, [&](int32 Row)
    {
        for (int32 Col = 0; Col < Width; ++Col)
        {
            const FVector2D Point = MinM + FVector2D((Col + 0.5) * Step.X, (Row + 0.5) * Step.Y);
            double Shore = TNumericLimits<float>::Max(), Water = TNumericLimits<float>::Max(), Level = AnyLevel;
            const double Ground = bFaces ? HeightBeforeWaterBeds(Point) : 0.0;
            for (const FOpenGolfWaterBed* Bed : Near)
            {
                const double Edge = Bed->SignedDistance(Point);
                if (Edge < Water)
                    Level = Bed->LevelM;
                Water = FMath::Min(Water, Edge);
                Shore = FMath::Min(Shore, Bed->ShoreDistance(Point, Ground));
            }
            const int64 Index = (int64(Row) * Width + Col) * 3;
            Values[Index] = float(Shore);
            Values[Index + 1] = float(Water);
            Values[Index + 2] = float(Level);
        }
    });
    return Values;
}

FBox2D UOpenGolfTerrainDefinition::ShoreBounds() const
{
    FBox2D Bounds(ForceInit);
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        if ((Bed.HasShore() || Bed.CrestReachM() > 0) && Bed.OutlineM.Num() >= 3)
            Bounds += FBox2D(Bed.OutlineM).ExpandBy(FMath::Max(Bed.ShoreMinWidthM, Bed.ShoreMaxWidthM) + Bed.CrestReachM());
    return Bounds;
}

TArray<float> UOpenGolfTerrainDefinition::HeightsAt(const TArray<FVector2D>& PointsM, bool bBeforeWaterBeds) const
{
    TArray<float> Heights;
    Heights.Reserve(PointsM.Num());
    for (const FVector2D& Point : PointsM)
        Heights.Add(static_cast<float>(bBeforeWaterBeds ? HeightBeforeWaterBeds(Point) : HeightAt(Point)));
    return Heights;
}

double UOpenGolfTerrainDefinition::DistanceFromSurface(FVector2D PointM, EOpenFairwaySurface Surface) const
{
    double Distance = TNumericLimits<double>::Max();
    for (int32 I = 0; I < Regions.Num(); ++I)
        if (Regions[I].Surface && Regions[I].Surface->Surface == Surface)
            Distance = FMath::Min(Distance, DistanceFromRegion(I, PointM));
    return Distance;
}

double UOpenGolfTerrainDefinition::RegionDistanceTo(int32 I, FVector2D PointM) const
{
    const TArray<FVector2D>& Outline = Regions[I].OutlineM;
    return RegionIndex && RegionIndex->Covers(I, Outline) ? RegionIndex->DistanceTo(I, Outline, PointM) : DistanceToOutline(Outline, PointM);
}

bool UOpenGolfTerrainDefinition::RegionContains(int32 I, FVector2D PointM) const
{
    const TArray<FVector2D>& Outline = Regions[I].OutlineM;
    return RegionIndex && RegionIndex->Covers(I, Outline) ? RegionIndex->Contains(I, Outline, PointM) : Contains(Outline, PointM);
}

double UOpenGolfTerrainDefinition::RegionDistanceFrom(int32 I, FVector2D PointM) const
{
    const TArray<FVector2D>& Outline = Regions[I].OutlineM;
    return RegionIndex && RegionIndex->Covers(I, Outline) ? RegionIndex->DistanceFrom(I, Outline, PointM) : DistanceFromOutline(Outline, PointM);
}

double UOpenGolfTerrainDefinition::DistanceToRegions(FVector2D PointM) const
{
    double Distance = TNumericLimits<double>::Max();
    for (int32 I = 0; I < Regions.Num(); ++I)
        Distance = FMath::Min(Distance, RegionDistanceTo(I, PointM));
    return Distance;
}

double UOpenGolfTerrainDefinition::DistanceFromRegion(int32 Index, FVector2D PointM) const
{
    const double Distance = RegionDistanceFrom(Index, PointM);
    if (Distance > 0)
        return Distance;
    for (int32 I = Index + 1; I < Regions.Num(); ++I)
        if (Regions[I].Surface && Regions[I].Surface->Surface == EOpenFairwaySurface::Rough && RegionContains(I, PointM))
            return RegionDistanceTo(I, PointM);
    return 0;
}

UOpenGolfSurfacePreset* UOpenGolfTerrainDefinition::SurfaceAt(FVector2D PointM) const
{
    for (int32 I = Regions.Num() - 1; I >= 0; --I)
        if (RegionContains(I, PointM))
            return Regions[I].Surface;
    return DefaultSurface;
}

AOpenGolfTerrainArea::AOpenGolfTerrainArea()
{
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("TerrainRoot"));
    RootComponent->SetMobility(EComponentMobility::Static);
}

bool AOpenGolfTerrainArea::GroundAt(FVector WorldPosition, FVector& GroundPosition, FVector& GroundNormal, TEnumAsByte<ECollisionChannel> Channel) const
{
    FHitResult Hit;
    if (!GroundHitAt(WorldPosition, Hit, Channel))
        return false;
    GroundPosition = Hit.ImpactPoint;
    GroundNormal = Hit.ImpactNormal;
    return true;
}

bool AOpenGolfTerrainArea::GroundHitAt(FVector WorldPosition, FHitResult& Hit, TEnumAsByte<ECollisionChannel> Channel) const
{
    return TraceGround(WorldPosition, Hit, Channel, false);
}

TOptional<double> AOpenGolfTerrainArea::TerrainZAt(const FVector& WorldPosition) const
{
    FHitResult Hit;
    if (TraceGround(WorldPosition, Hit, ECC_Visibility, true))
        return Hit.ImpactPoint.Z;
    if (!Definition)
        return {};
    const FTransform& ToWorld = GetActorTransform();
    const FVector Local = ToWorld.InverseTransformPosition(WorldPosition);
    return ToWorld.TransformPosition(FVector(Local.X, Local.Y, Definition->HeightAt(FVector2D(Local) / 100.0) * 100.0)).Z;
}

FVector AOpenGolfTerrainArea::KeepAbove(const FVector& WorldPosition, double ClearanceCm) const
{
    const TOptional<double> Ground = TerrainZAt(WorldPosition);
    return Ground ? FVector(WorldPosition.X, WorldPosition.Y, FMath::Max(WorldPosition.Z, *Ground + ClearanceCm)) : WorldPosition;
}

bool AOpenGolfTerrainArea::TraceGround(const FVector& WorldPosition, FHitResult& Hit, ECollisionChannel Channel, bool bTerrainOnly) const
{
    if (!GetWorld())
        return false;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(OpenGolfTerrainGround), false);
    Params.bReturnPhysicalMaterial = true;
    if (!GetWorld()->IsGameWorld() || TreeCollidersFrom != GeneratedActors.Num())
    {
        TreeColliders.Reset();
        for (const AActor* Actor : GeneratedActors)
            if (IsValid(Actor) && Actor->ActorHasTag(TreeCollidersTag))
                TreeColliders.Add(Actor);
        TreeCollidersFrom = GeneratedActors.Num();
    }
    for (const TWeakObjectPtr<const AActor>& Actor : TreeColliders)
        if (const AActor* Collider = Actor.Get())
            Params.AddIgnoredActor(Collider);
    constexpr int32 MaxObstacles = 8;
    for (int32 Attempt = 0;; ++Attempt)
    {
        if (!GetWorld()->LineTraceSingleByChannel(Hit, WorldPosition + FVector(0, 0, 50000), WorldPosition - FVector(0, 0, 50000), Channel, Params))
            return false;
        const AActor* Actor = Hit.GetActor();
        const bool bTerrain = !bTerrainOnly || (Actor && Actor->ActorHasTag(GeneratedTag));
        if (bTerrain && !AOpenFairwayBall::IsObstacle(Hit.GetComponent()))
            return true;
        if (Attempt == MaxObstacles)
            return false;
        Params.AddIgnoredComponent(Hit.GetComponent());
    }
}
