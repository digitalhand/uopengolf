// SPDX-License-Identifier: MIT
#include "OpenGolfBoundaryIndex.h"
#include "OpenGolfTerrain.h"

FOpenGolfBoundaryIndex::FOpenGolfBoundaryIndex(const TArray<FOpenGolfBoundaryFace>& Faces, double InCellM)
    : CellM(FMath::Max(InCellM, 0.05))
{
    FBox2D Bounds(ForceInit);
    for (int32 FaceIndex = 0; FaceIndex < Faces.Num(); ++FaceIndex)
    {
        FaceKinds.Add(Faces[FaceIndex].Kind);
        FaceSurfaces.Add(Faces[FaceIndex].Surface ? Faces[FaceIndex].Surface->Surface : EOpenFairwaySurface::Rough);
        for (int32 LoopIndex = 0; LoopIndex < Faces[FaceIndex].Loops.Num(); ++LoopIndex)
        {
            const TArray<FVector2D>& Points = Faces[FaceIndex].Loops[LoopIndex].PointsM;
            if (Points.Num() < 3)
                continue;
            // Outer loops run anticlockwise and holes clockwise, so the face is always on an edge's left.
            double Area = 0;
            for (int32 I = 0; I < Points.Num(); ++I)
                Area += FVector2D::CrossProduct(Points[I], Points[(I + 1) % Points.Num()]);
            const bool bReverse = (LoopIndex == 0) != (Area > 0);
            for (int32 I = 0; I < Points.Num(); ++I)
            {
                FEdge Edge{Points[I], Points[(I + 1) % Points.Num()], FaceIndex};
                if (bReverse)
                    Swap(Edge.A, Edge.B);
                if (Edge.A.Equals(Edge.B, 1e-9))
                    continue;
                Edges.Add(Edge);
                Bounds += Edge.A;
                Bounds += Edge.B;
            }
        }
    }
    if (Edges.IsEmpty())
        return;
    Origin = Bounds.Min - FVector2D(CellM);
    Cells = FIntPoint(FMath::CeilToInt((Bounds.Max.X - Origin.X) / CellM) + 1, FMath::CeilToInt((Bounds.Max.Y - Origin.Y) / CellM) + 1);
    Grid.SetNum(Cells.X * Cells.Y);
    Rows.SetNum(Cells.Y);
    const double HalfDiagonal = CellM * UE_SQRT_2 * 0.5;
    for (int32 EdgeIndex = 0; EdgeIndex < Edges.Num(); ++EdgeIndex)
    {
        const FEdge& Edge = Edges[EdgeIndex];
        const FIntPoint Low = CellOf(FVector2D::Min(Edge.A, Edge.B)), High = CellOf(FVector2D::Max(Edge.A, Edge.B));
        for (int32 Y = Low.Y; Y <= High.Y; ++Y)
        {
            Rows[Y].Add(EdgeIndex);
            for (int32 X = Low.X; X <= High.X; ++X)
            {
                // A long slanted edge only enters the cells along it.
                const FVector2D Center = Origin + (FVector2D(X, Y) + 0.5) * CellM;
                if (Low != High && (ClosestPoint(Edge, Center) - Center).Size() > HalfDiagonal)
                    continue;
                Grid[Y * Cells.X + X].Add(EdgeIndex);
            }
        }
    }
}

FIntPoint FOpenGolfBoundaryIndex::CellOf(FVector2D Point) const
{
    return FIntPoint(FMath::Clamp(FMath::FloorToInt((Point.X - Origin.X) / CellM), 0, Cells.X - 1),
        FMath::Clamp(FMath::FloorToInt((Point.Y - Origin.Y) / CellM), 0, Cells.Y - 1));
}

FVector2D FOpenGolfBoundaryIndex::ClosestPoint(const FEdge& Edge, FVector2D Point)
{
    const FVector2D Direction = Edge.B - Edge.A;
    const double Length = Direction.SizeSquared();
    const double T = Length > UE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Point - Edge.A, Direction) / Length, 0.0, 1.0) : 0.0;
    return Edge.A + Direction * T;
}

bool FOpenGolfBoundaryIndex::SegmentHitsBox(FVector2D A, FVector2D B, const FBox2D& Box)
{
    // Liang-Barsky clipping of the segment against the box.
    double Enter = 0, Leave = 1;
    const FVector2D D = B - A;
    const double P[4] = {-D.X, D.X, -D.Y, D.Y};
    const double Q[4] = {A.X - Box.Min.X, Box.Max.X - A.X, A.Y - Box.Min.Y, Box.Max.Y - A.Y};
    for (int32 I = 0; I < 4; ++I)
    {
        if (FMath::IsNearlyZero(P[I], 1e-12))
        {
            if (Q[I] < 0)
                return false;
            continue;
        }
        const double T = Q[I] / P[I];
        if (P[I] < 0)
            Enter = FMath::Max(Enter, T);
        else
            Leave = FMath::Min(Leave, T);
        if (Enter > Leave)
            return false;
    }
    return true;
}

int32 FOpenGolfBoundaryIndex::FaceAt(FVector2D Point) const
{
    if (Edges.IsEmpty() || Point.Y < Origin.Y || Point.Y >= Origin.Y + Cells.Y * CellM)
        return INDEX_NONE;
    TArray<uint8, TInlineAllocator<64>> Parity;
    Parity.SetNumZeroed(FaceKinds.Num());
    for (const int32 EdgeIndex : Rows[CellOf(Point).Y])
    {
        const FEdge& Edge = Edges[EdgeIndex];
        if ((Edge.A.Y > Point.Y) != (Edge.B.Y > Point.Y) &&
            Point.X < (Edge.B.X - Edge.A.X) * (Point.Y - Edge.A.Y) / (Edge.B.Y - Edge.A.Y) + Edge.A.X)
            Parity[Edge.Face] ^= 1;
    }
    return Parity.Find(1);
}

FName FOpenGolfBoundaryIndex::KindAt(FVector2D Point) const
{
    const int32 Face = FaceAt(Point);
    return Face == INDEX_NONE ? NAME_None : FaceKinds[Face];
}

void FOpenGolfBoundaryIndex::ForEachEdgeNear(FVector2D Point, double Radius, TFunctionRef<void(int32 Edge)> Visit) const
{
    if (Edges.IsEmpty())
        return;
    const FVector2D End = Origin + FVector2D(Cells) * CellM;
    if (Point.X + Radius < Origin.X || Point.Y + Radius < Origin.Y || Point.X - Radius > End.X || Point.Y - Radius > End.Y)
        return;
    const FIntPoint Low = CellOf(Point - FVector2D(Radius)), High = CellOf(Point + FVector2D(Radius));
    for (int32 Y = Low.Y; Y <= High.Y; ++Y)
        for (int32 X = Low.X; X <= High.X; ++X)
            for (const int32 EdgeIndex : Grid[Y * Cells.X + X])
                Visit(EdgeIndex);
}

double FOpenGolfBoundaryIndex::DistanceToKindEdge(FVector2D Point, FName Kind, double Limit) const
{
    double Distance = Limit;
    ForEachEdgeNear(Point, Limit, [&](int32 EdgeIndex)
    {
        const FEdge& Edge = Edges[EdgeIndex];
        if (FaceKinds[Edge.Face] == Kind)
            Distance = FMath::Min(Distance, (ClosestPoint(Edge, Point) - Point).Size());
    });
    return Distance;
}

bool FOpenGolfBoundaryIndex::KindEdgeHitsBox(const FBox2D& Box, FName Kind) const
{
    bool bHit = false;
    ForEachEdgeNear(Box.GetCenter(), Box.GetExtent().GetMax(), [&](int32 EdgeIndex)
    {
        const FEdge& Edge = Edges[EdgeIndex];
        bHit = bHit || (FaceKinds[Edge.Face] == Kind && SegmentHitsBox(Edge.A, Edge.B, Box));
    });
    return bHit;
}

FVector2D FOpenGolfBoundaryIndex::Outward(int32 EdgeIndex) const
{
    const FVector2D Direction = (Edges[EdgeIndex].B - Edges[EdgeIndex].A).GetSafeNormal();
    return FVector2D(Direction.Y, -Direction.X);
}

int32 FOpenGolfBoundaryIndex::FaceAcross(int32 EdgeIndex) const
{
    if (Across.IsEmpty())
        Across.Init(INDEX_NONE - 1, Edges.Num());
    if (Across[EdgeIndex] == INDEX_NONE - 1)
    {
        const FEdge& Edge = Edges[EdgeIndex];
        Across[EdgeIndex] = FaceAt((Edge.A + Edge.B) * 0.5 + Outward(EdgeIndex) * 0.002);
    }
    return Across[EdgeIndex];
}
