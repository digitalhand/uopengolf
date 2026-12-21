// SPDX-License-Identifier: MIT
#include "OpenGolfTerrain.h"
#include "OpenGolfBoundaryIndex.h"
#include "Algo/BinarySearch.h"

namespace
{
    enum class ECellFit : uint8
    {
        Inside,
        Outside,
        Straddles
    };

    /** Whether a cell lies wholly past Limit (Inside), wholly short of it (Outside), or across it. Distance is from its centre. */
    ECellFit FitBeyond(double Distance, double Limit, double HalfDiagonal)
    {
        if (Distance >= Limit + HalfDiagonal)
            return ECellFit::Inside;
        return Distance + HalfDiagonal < Limit ? ECellFit::Outside : ECellFit::Straddles;
    }

    FQuat GroundRotation(const FVector& Normal, double YawRad)
    {
        return FQuat(Normal, YawRad) * FQuat::FindBetweenNormals(FVector::UpVector, Normal);
    }

    double BoxDistance(const FBox2D& Box, FVector2D Point)
    {
        return FVector2D(FMath::Max3(Box.Min.X - Point.X, 0.0, Point.X - Box.Max.X), FMath::Max3(Box.Min.Y - Point.Y, 0.0, Point.Y - Box.Max.Y)).Size();
    }

    /**
     * Whether a corner of the square of HalfSize around Center lies on Surface. A straight edge across a square leaves
     * a corner on each side, so at tile scale this finds every cell that reaches the surface.
     */
    bool CornerOnSurface(const UOpenGolfTerrainDefinition& Definition, FVector2D Center, double HalfSize, EOpenFairwaySurface Surface)
    {
        for (const FVector2D Corner : {FVector2D(-1, -1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(1, 1)})
            if (Definition.SurfaceAt(Center + Corner * HalfSize)->Surface == Surface)
                return true;
        return false;
    }
} // namespace

bool UOpenGolfTerrainDefinition::ScatterTiles(const UOpenGolfVegetationPreset& P, const TArray<FVector2D>* AreaOutlineM, FGroundQuery Ground,
    TArray<FOpenGolfScatterPoint>& OutPoints, FString& Error, double TerrainYawDeg, const TSet<FIntPoint>* Squares) const
{
    FBox2D Bounds(DetailMinimumM, DetailMaximumM);
    if (AreaOutlineM)
    {
        const FBox2D Area(*AreaOutlineM);
        Bounds = FBox2D(FVector2D::Max(Area.Min, MinimumM), FVector2D::Min(Area.Max, MaximumM));
    }
    const double Top = P.Tiles[0].SizeM;
    const int32 Smallest = P.Tiles.Num() - 1;
    const double Clearance = P.BoundaryClearanceM;
    const double Overlap = P.EdgeOverlapM;
    const double MinimumFromPlay = P.MinimumDistanceFromPlayM, MaximumFromPlay = P.MaximumDistanceFromPlayM;
    const double CosTilt = FMath::Cos(FMath::DegreesToRadians(P.MaximumTileTiltDeg));
    const double CosSlope = FMath::Cos(FMath::DegreesToRadians(P.MaximumSlopeDeg));
    const double Yaw = FMath::DegreesToRadians(TerrainYawDeg);
    const bool bTaperRough = P.Surface == EOpenFairwaySurface::Rough && P.RoughEdgeTaperM > 0;
    const bool bVisualCollar = P.Surface == EOpenFairwaySurface::Rough && P.VisualFairwayCollarWidthM > 0;
    // The mower cannot reach a natural bank's crest, so its last blades stand a little longer and hang over the lip;
    // the same soil edge as placement measures it.
    constexpr double BankFringeM = 0.3, BankFringeScale = 1.15;
    TArray<TPair<const FOpenGolfWaterBed*, FBox2D>> NaturalBanks;
    for (const FOpenGolfWaterBed& Bed : WaterBeds)
        if (Bed.SurroundedByTurf())
            NaturalBanks.Emplace(&Bed, FBox2D(Bed.OutlineM).ExpandBy(BankFringeM + FMath::Max(Bed.ShoreMinWidthM, Bed.ShoreMaxWidthM) + Bed.CrestReachM()));
    // A banded preset only looks near play; boxes reject far cells before any outline is measured.
    TArray<FBox2D> Play;
    for (const auto& Region : Regions)
        if (Region.Surface && (P.bUseDistanceSurface ? Region.Surface->Surface == P.DistanceSurface : Region.Surface->Surface != EOpenFairwaySurface::Rough) && Region.OutlineM.Num() >= 3)
            Play.Emplace(Region.OutlineM);
    // Water the turf surrounds is play too (DistanceFromPlay).
    if (!P.bUseDistanceSurface)
        for (const auto& [Bed, BoundsM] : NaturalBanks)
            Play.Emplace(Bed->OutlineM);
    // A band measured from all play reaches all through a mapped rough (bFillPlayBand), however far it is from play.
    const bool bFills = !P.bUseDistanceSurface && MaximumFromPlay > 0;
    TArray<FBox2D> Fills;
    if (bFills)
        for (const auto& Region : Regions)
            if (Region.Surface && Region.Surface->bFillPlayBand && Region.OutlineM.Num() >= 3)
                Fills.Emplace(Region.OutlineM);
    // Each top cell draws from its own stream, so placing some squares again gives exactly the tiles a full placement would.
    FRandomStream Random(P.Seed);
    bool bOverBudget = false;
    // Boundary placement: the preset's kind of face stands in for its surface, and the faces' edges for the outlines.
    const bool bByKind = !P.BoundaryKind.IsNone() && !BoundaryFaces.IsEmpty();
    TOptional<FOpenGolfBoundaryIndex> Faces;
    if (bByKind)
        Faces.Emplace(BoundaryFaces);

    // Keeps, drops or halves one cell. Every test either decides the whole cell or asks for a closer look.
    auto Visit = [&](auto& Self, FVector2D Center, int32 Level) -> void
    {
        if (bOverBudget)
            return;
        const double Half = P.Tiles[Level].SizeM * 0.5;
        const bool bSmallest = Level == Smallest;
        // The smallest tile is judged at its centre (off its surface, by its grown footprint with an edge overlap); larger
        // ones by their whole footprint.
        const double Reach = bSmallest ? 0.0 : Half * UE_SQRT_2;
        bool bSplit = false;
        auto Judge = [&](ECellFit Fit)
        {
            if (Fit == ECellFit::Outside)
                return false;
            bSplit |= Fit == ECellFit::Straddles;
            return true;
        };

        const FBox2D Cell(Center - FVector2D(Half), Center + FVector2D(Half));
        if (bSmallest ? !Bounds.IsInsideOrOn(Center) : !Bounds.Intersect(Cell))
            return;
        bSplit |= !bSmallest && !Bounds.IsInside(Cell);
        if (MaximumFromPlay > 0)
        {
            bool bNear = false;
            for (const FBox2D& Box : Play)
                bNear |= BoxDistance(Box, Center) <= MaximumFromPlay + Half * UE_SQRT_2;
            for (const FBox2D& Box : Fills)
                bNear |= BoxDistance(Box, Center) <= Half * UE_SQRT_2;
            if (!bNear)
                return;
        }
        if (MinimumFromPlay > 0 || MaximumFromPlay > 0)
        {
            const double FromPlay = P.bUseDistanceSurface ? DistanceFromSurface(Center, P.DistanceSurface) : DistanceFromPlay(Center);
            // Inside the band or inside a fill region: the larger of the two signed margins.
            const double Within = Fills.IsEmpty() ? MaximumFromPlay - FromPlay : FMath::Max(MaximumFromPlay - FromPlay, PlayBandFill(Center));
            if (!Judge(FitBeyond(FromPlay, MinimumFromPlay, Reach)) ||
                (MaximumFromPlay > 0 && !Judge(FitBeyond(Within, 0, Reach))))
                return;
        }
        if (P.FairwayClearanceM > 0 && !Judge(FitBeyond(DistanceFromSurface(Center, EOpenFairwaySurface::Fairway), P.FairwayClearanceM, Reach)))
            return;
        if (AreaOutlineM && !Judge(FitBeyond(Contains(*AreaOutlineM, Center) ? DistanceToOutline(*AreaOutlineM, Center) : -DistanceToOutline(*AreaOutlineM, Center), 0, Reach)))
            return;
        if (bByKind)
        {
            const double Grown = (Half + Overlap) * UE_SQRT_2;
            const double Edge = Faces->DistanceToKindEdge(Center, P.BoundaryKind, Clearance + Reach + Grown + 0.01);
            if (Faces->KindAt(Center) != P.BoundaryKind)
            {
                // Off its kind: a larger cell that reaches the line is halved, so the smaller tiles fill the kind right up
                // to it. A smallest tile stays only when its kind's edge crosses its footprint grown by the overlap (a
                // corner of the kind can poke into the side of a tile and miss all four of its corners); its blades then
                // fold where they grow past the line.
                if (Edge >= Grown)
                    return;
                if (!bSmallest)
                    bSplit = true;
                else if (Overlap <= 0 || !Faces->KindEdgeHitsBox(Cell.ExpandBy(Overlap), P.BoundaryKind))
                    return;
            }
            else if (bSmallest && Overlap <= 0)
            {
                // Blades with no fold stop at the line: the whole tile stays on its kind.
                if (Clearance > 0 ? Edge < Clearance + Half * UE_SQRT_2 : Faces->KindEdgeHitsBox(Cell.ExpandBy(-1e-6), P.BoundaryKind))
                    return;
            }
            else if (!Judge(FitBeyond(Edge, Clearance, Reach)))
                return;
        }
        else if (const EOpenFairwaySurface Here = SurfaceAt(Center)->Surface; Here != P.Surface)
        {
            // Off the surface: drop, unless the cell, grown by the edge overlap, reaches back onto it. A smallest cell
            // kept this way crosses onto a surface its blades' material folds them on, which trims them along the
            // course field.
            if (bSmallest)
            {
                if (Overlap <= 0 || !P.EdgeOverlapSurfaces.Contains(Here) || !CornerOnSurface(*this, Center, Half + Overlap, P.Surface))
                    return;
            }
            else
            {
                double Edge = TNumericLimits<double>::Max();
                for (const auto& Region : Regions)
                    Edge = FMath::Min(Edge, DistanceToOutline(Region.OutlineM, Center));
                // The grown footprint's half diagonal; equal to Reach without an overlap.
                if (Edge >= (Half + Overlap) * UE_SQRT_2)
                    return;
                bSplit = true;
            }
        }
        else
        {
            double Edge = TNumericLimits<double>::Max();
            for (const auto& Region : Regions)
                Edge = FMath::Min(Edge, DistanceToOutline(Region.OutlineM, Center));
            if (!Judge(FitBeyond(Edge, Clearance, Reach)))
                return;
        }
        // Boundary faces already hold the tee and every keep-off area as kinds of their own; water and its bare shore lie
        // over the faces.
        if (!Judge(FitBeyond(bByKind ? ShoreDistance(Center) : KeepOutDistance(Center), Clearance, Reach)))
            return;
        double CollarDistance = 0;
        if (bVisualCollar)
        {
            const double FairwayEdge = DistanceFromSurface(Center, EOpenFairwaySurface::Fairway) - P.VisualFairwayCollarWidthM;
            const double ApproachEdge = 1.0 - DistanceFromSurface(Center, EOpenFairwaySurface::Fringe);
            CollarDistance = FMath::Max(FairwayEdge, ApproachEdge);
            const double FillDistance = P.bFillVisualFairwayCollar ? -CollarDistance : CollarDistance;
            if (!Judge(FitBeyond(FillDistance, 0, Reach)) || (bSmallest && P.bFillVisualFairwayCollar && FillDistance == 0))
                return;
        }
        if (!bSplit && !bSmallest)
        {
            // Curved ground: a rigid tile would float at its corners, so smaller tiles follow it.
            const FVector Middle = NormalAt(Center);
            for (const FVector2D Corner : {FVector2D(-1, -1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(1, 1)})
                bSplit |= FVector::DotProduct(NormalAt(Center + Corner * Half), Middle) < CosTilt;
        }
        if (bSplit && !bSmallest)
        {
            const double Quarter = Half * 0.5;
            for (const FVector2D Offset : {FVector2D(-1, -1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(1, 1)})
                Self(Self, Center + Offset * Quarter, Level + 1);
            return;
        }
        FVector Position, Normal;
        if (!Ground(Center, Position, Normal) || Normal.Z < CosSlope)
            return;
        auto& Point = OutPoints.Emplace_GetRef();
        double HeightScale = 1;
        if (bTaperRough)
        {
            const double FairwayEdge = bVisualCollar ? CollarDistance : DistanceFromSurface(Center, EOpenFairwaySurface::Fairway);
            // A natural bank's crest keeps its full blades; only the tee and the other keep-off ground taper them.
            const double TeeScale = FMath::Lerp(0.45, 1.0, FMath::SmoothStep(0.0, double(P.RoughEdgeTaperM), KeepOutDistance(Center, false)));
            const double FairwayScale = FMath::Lerp(bVisualCollar ? 0.50 : 0.45, 1.0,
                FMath::SmoothStep(0.0, double(P.RoughEdgeTaperM), FairwayEdge));
            HeightScale = FMath::Min(FairwayScale, TeeScale);
        }
        for (const auto& [Bed, BoundsM] : NaturalBanks)
            if (BoundsM.IsInsideOrOn(Center))
                HeightScale *= FMath::Lerp(BankFringeScale, 1.0,
                    FMath::SmoothStep(0.0, BankFringeM, FMath::Max(Bed->ShoreDistance(Center, HeightBeforeWaterBeds(Center)), 0.0)));
        // Quarter turns keep the square on the grid; the terrain's yaw keeps the grid on the terrain.
        Point.Transform = FTransform(GroundRotation(Normal, Yaw + HALF_PI * Random.RandHelper(4)),
            Position - Normal * P.TileSinkM * 100, FVector(1, 1, HeightScale));
        Point.Seed = Random.RandHelper(MAX_int32);
        Point.Tile = Level;
        bOverBudget = OutPoints.Num() > MaxScatterPoints;
    };

    const FIntPoint FirstCell(FMath::FloorToInt(Bounds.Min.X / Top), FMath::FloorToInt(Bounds.Min.Y / Top));
    for (int32 CellY = FirstCell.Y; CellY * Top < Bounds.Max.Y && !bOverBudget; ++CellY)
        for (int32 CellX = FirstCell.X; CellX * Top < Bounds.Max.X && !bOverBudget; ++CellX)
        {
            const FVector2D Center((CellX + 0.5) * Top, (CellY + 0.5) * Top);
            if (Squares && !Squares->Contains(SquareAt(Center)))
                continue;
            Random.Initialize(static_cast<int32>(HashCombine(GetTypeHash(P.Seed), HashCombine(GetTypeHash(CellX), GetTypeHash(CellY)))));
            Visit(Visit, Center, 0);
        }
    if (bOverBudget)
    {
        OutPoints.Reset();
        Error = TEXT("Tiled vegetation exceeds 100,000 tiles per preset. Narrow its distance band or use larger tiles.");
        return false;
    }
    return true;
}

bool UOpenGolfTerrainDefinition::ScatterBoundary(const UOpenGolfVegetationPreset& P, FGroundQuery Ground, TArray<FOpenGolfScatterPoint>& OutPoints,
    FString& Error, double TerrainYawDeg) const
{
    OutPoints.Reset();
    Error.Reset();
    const FVector2D Strip = P.EdgeStripSizeM;
    if (!DefaultSurface || P.Kind != EOpenGolfVegetationKind::GroundCover || !FMath::IsFinite(Strip.X) || !FMath::IsFinite(Strip.Y) ||
        Strip.X < 0.1 || Strip.Y < 0.05 || !FMath::IsFinite(P.BoundaryClearanceM) || P.BoundaryClearanceM < 0 ||
        !FMath::IsFinite(P.ScaleRange.X) || !FMath::IsFinite(P.ScaleRange.Y) || P.ScaleRange.X <= 0 || P.ScaleRange.Y < P.ScaleRange.X ||
        !FMath::IsFinite(P.TileSinkM) || P.TileSinkM < 0 ||
        !FMath::IsFinite(P.MaximumSlopeDeg) || P.MaximumSlopeDeg < 0 || P.MaximumSlopeDeg > 60)
    {
        Error = TEXT("Boundary grass needs ground cover with a strip of at least 0.1 x 0.05 m, a clearance and a valid slope limit.");
        return false;
    }
    // Strips overlap by 15%, so a bend opens no gap between neighbours.
    const double Step = Strip.X * 0.85;
    const double Offset = P.BoundaryClearanceM + Strip.Y * 0.5;
    const double CosSlope = FMath::Cos(FMath::DegreesToRadians(P.MaximumSlopeDeg));
    const double Yaw = FMath::DegreesToRadians(TerrainYawDeg);
    double Candidates = 0;
    for (const auto& Region : Regions)
        for (int32 I = 0; I < Region.OutlineM.Num(); ++I)
            Candidates += (Region.OutlineM[(I + 1) % Region.OutlineM.Num()] - Region.OutlineM[I]).Size() / Step;
    if (Candidates > MaxScatterPoints)
    {
        Error = TEXT("Boundary grass exceeds 100,000 strips. Use longer strips.");
        return false;
    }
    // Distance to the nearest region on another surface; a strip must stay clear of every one, not just its own.
    auto FromOtherSurfaces = [this, &P](FVector2D Point)
    {
        double Distance = TNumericLimits<double>::Max();
        for (const auto& Region : Regions)
            if (Region.Surface && Region.Surface->Surface != P.Surface)
                Distance = FMath::Min(Distance, Contains(Region.OutlineM, Point) ? 0.0 : DistanceToOutline(Region.OutlineM, Point));
        return Distance;
    };
    FRandomStream Random(P.Seed);
    for (const auto& Region : Regions)
    {
        const TArray<FVector2D>& Outline = Region.OutlineM;
        if (!Region.Surface || Region.Surface->Surface == P.Surface || Outline.Num() < 3)
            continue;
        TArray<double> Along = {0};
        double SignedArea = 0;
        for (int32 I = 0; I < Outline.Num(); ++I)
        {
            const FVector2D A = Outline[I], B = Outline[(I + 1) % Outline.Num()];
            Along.Add(Along.Last() + (B - A).Size());
            SignedArea += A.X * B.Y - B.X * A.Y;
        }
        const double RegionOffset = Offset + (Region.Surface->Surface == EOpenFairwaySurface::Fairway ? P.FairwayClearanceM : 0);
        const double Perimeter = Along.Last();
        if (Perimeter < UE_SMALL_NUMBER)
            continue;
        // Outward is to the right of a counter-clockwise outline.
        const double Outward = SignedArea > 0 ? 1 : -1;
        auto PointAt = [&](double S)
        {
            S = FMath::Fmod(FMath::Fmod(S, Perimeter) + Perimeter, Perimeter);
            const int32 I = FMath::Clamp(Algo::UpperBound(Along, S) - 1, 0, Outline.Num() - 1);
            const double Length = Along[I + 1] - Along[I];
            return FMath::Lerp(Outline[I], Outline[(I + 1) % Outline.Num()], Length > UE_SMALL_NUMBER ? (S - Along[I]) / Length : 0.0);
        };
        auto TangentAt = [&](double S)
        {
            return (PointAt(S + Strip.X * 0.5) - PointAt(S - Strip.X * 0.5)).GetSafeNormal();
        };
        auto CenterAt = [&](double S)
        {
            const FVector2D Tangent = TangentAt(S);
            return PointAt(S) + FVector2D(Tangent.Y, -Tangent.X) * Outward * RegionOffset;
        };
        // Measure the outer row: spacing on the original outline leaves gaps around bends.
        const int32 MeasureCount = FMath::Max(1, FMath::CeilToInt(Perimeter / (Step * 0.25)));
        TArray<double> RowAlong = {0};
        FVector2D Previous = CenterAt(0);
        for (int32 I = 1; I <= MeasureCount; ++I)
        {
            const FVector2D Center = CenterAt(Perimeter * I / MeasureCount);
            RowAlong.Add(RowAlong.Last() + (Center - Previous).Size());
            Previous = Center;
        }
        const double RowLength = RowAlong.Last();
        if (RowLength / Step + OutPoints.Num() > MaxScatterPoints)
        {
            OutPoints.Reset();
            Error = TEXT("Boundary grass exceeds 100,000 strips. Use longer strips.");
            return false;
        }
        const int32 Count = FMath::Max(1, FMath::CeilToInt(RowLength / Step));
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const double Distance = (Index + 0.5) * RowLength / Count;
            const int32 Segment = FMath::Clamp(Algo::UpperBound(RowAlong, Distance) - 1, 0, MeasureCount - 1);
            const double SegmentLength = RowAlong[Segment + 1] - RowAlong[Segment];
            const double Fraction = SegmentLength > UE_SMALL_NUMBER ? (Distance - RowAlong[Segment]) / SegmentLength : 0;
            const double S = Perimeter * (Segment + Fraction) / MeasureCount;
            // The tangent spans the whole strip, so a strip lies along the edge rather than one short segment.
            const FVector2D Tangent = TangentAt(S);
            if (Tangent.IsNearlyZero())
                continue;
            const FVector2D Out = FVector2D(Tangent.Y, -Tangent.X) * Outward;
            const FVector2D Center = PointAt(S) + Out * RegionOffset;
            if (Center.X < DetailMinimumM.X || Center.Y < DetailMinimumM.Y || Center.X > DetailMaximumM.X || Center.Y > DetailMaximumM.Y ||
                SurfaceAt(Center)->Surface != P.Surface || FromOtherSurfaces(Center) < P.BoundaryClearanceM + Strip.Y * 0.4 ||
                KeepOutDistance(Center) < RegionOffset)
                continue;
            // The centre sits exactly FairwayClearanceM + Strip.Y / 2 out, so keep the same slack as above or rounding drops it.
            if (P.FairwayClearanceM > 0 && DistanceFromSurface(Center, EOpenFairwaySurface::Fairway) < P.FairwayClearanceM + Strip.Y * 0.4)
                continue;
            FVector Position, Normal;
            if (!Ground(Center, Position, Normal) || Normal.Z < CosSlope)
                continue;
            // Local +Y faces play and -Y the rough, so a strip graded across its depth rises away from play.
            const double Heading = Yaw + FMath::Atan2(Out.X, -Out.Y);
            auto& Point = OutPoints.Emplace_GetRef();
            Point.Transform = FTransform(GroundRotation(Normal, Heading), Position - Normal * P.TileSinkM * 100,
                FVector(Random.FRandRange(P.ScaleRange.X, P.ScaleRange.Y)));
            Point.Seed = Random.RandHelper(MAX_int32);
        }
    }
    return true;
}
