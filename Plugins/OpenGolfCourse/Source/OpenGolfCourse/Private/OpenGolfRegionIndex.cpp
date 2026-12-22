// SPDX-License-Identifier: MIT
#include "OpenGolfRegionIndex.h"
#include "OpenFairway/Polygon.h"

namespace
{
    // Fine enough that a cell holds a few edges, coarse enough that a search from deep inside a region crosses few cells.
    constexpr double RegionIndexCellM = 2.0;
    constexpr int32 RegionIndexMaxCells = 512;
    // A cell's edge, found from a floor, can sit a rounding error off: a search stops only once the nearest edge found
    // beats every unread cell by more than this, so no unread edge can be nearer.
    constexpr double RegionIndexSlackM = 1e-9;
    // Points this close to the edge of the bounds are answered by walks round the outlines, so the edges outside, which
    // the grid leaves out, are always farther than OpenFairway::Polygon::OnEdge.
    constexpr double RegionIndexBorderM = 0.001;
}

FOpenGolfRegionIndex::FOpenGolfRegionIndex(TConstArrayView<const TArray<FVector2D>*> InOutlines, const FBox2D& BoundsM)
    : Bounds(BoundsM)
{
    if (Bounds.bIsValid && Bounds.GetSize().X > 0 && Bounds.GetSize().Y > 0)
    {
        const FVector2D Extent = Bounds.GetSize();
        Cell = FMath::Max(RegionIndexCellM, Extent.GetMax() / RegionIndexMaxCells);
        Size = FIntPoint(FMath::Max(1, FMath::CeilToInt(Extent.X / Cell)), FMath::Max(1, FMath::CeilToInt(Extent.Y / Cell)));
    }
    Outlines.SetNum(InOutlines.Num());
    for (int32 I = 0; I < InOutlines.Num(); ++I)
    {
        const TArray<FVector2D>& Source = *InOutlines[I];
        FOutline& Outline = Outlines[I];
        Outline.Data = Source.GetData();
        Outline.Num = Source.Num();
        if (Size.X == 0 || Outline.Num == 0)
            continue;
        // An edge's cells are those of its bounds; every point of the edge falls in one of them, clamped to the grid. Only
        // an edge reaching the bounds goes in cells, and only one whose height reaches them goes in rows: the rest can
        // neither be nearer than the edge of the bounds nor span the height of a point inside them.
        struct FSpan
        {
            FIntPoint Low, High;
            bool bCells;
        };
        TArray<FSpan> Spans;
        Spans.SetNumUninitialized(Outline.Num);
        bool bAny = false;
        for (int32 K = 0; K < Outline.Num; ++K)
        {
            const FVector2D A = Source[K], B = Source[(K + 1) % Outline.Num];
            const FVector2D Min = FVector2D::Min(A, B), Max = FVector2D::Max(A, B);
            const bool bRows = Max.Y >= Bounds.Min.Y && Min.Y <= Bounds.Max.Y;
            const bool bCells = bRows && Max.X >= Bounds.Min.X && Min.X <= Bounds.Max.X;
            FSpan& Span = Spans[K];
            Span = {CellOf(Min), CellOf(Max), bCells};
            if (!bRows)
            {
                Span.Low.Y = 1;
                Span.High.Y = 0;
                continue;
            }
            Outline.Low = !bAny ? Span.Low : FIntPoint(FMath::Min(Outline.Low.X, Span.Low.X), FMath::Min(Outline.Low.Y, Span.Low.Y));
            Outline.High = !bAny ? Span.High : FIntPoint(FMath::Max(Outline.High.X, Span.High.X), FMath::Max(Outline.High.Y, Span.High.Y));
            bAny = true;
        }
        if (!bAny)
            continue;
        const int32 Width = Outline.High.X - Outline.Low.X + 1, Height = Outline.High.Y - Outline.Low.Y + 1;
        // Counting, then filling, keeps every cell's and row's list in one array.
        TArray<int32> CellCounts, RowCounts;
        CellCounts.SetNumZeroed(Width * Height);
        RowCounts.SetNumZeroed(Height);
        for (const FSpan& Span : Spans)
            for (int32 Y = Span.Low.Y; Y <= Span.High.Y; ++Y)
            {
                ++RowCounts[Y - Outline.Low.Y];
                if (Span.bCells)
                    for (int32 X = Span.Low.X; X <= Span.High.X; ++X)
                        ++CellCounts[(Y - Outline.Low.Y) * Width + X - Outline.Low.X];
            }
        auto Starts = [](const TArray<int32>& Counts, TArray<int32>& Start, TArray<int32>& Items)
        {
            Start.SetNumUninitialized(Counts.Num() + 1);
            Start[0] = 0;
            for (int32 C = 0; C < Counts.Num(); ++C)
                Start[C + 1] = Start[C] + Counts[C];
            Items.SetNumUninitialized(Start.Last());
        };
        Starts(CellCounts, Outline.CellStart, Outline.CellItems);
        Starts(RowCounts, Outline.RowStart, Outline.RowItems);
        TArray<int32> CellFill(Outline.CellStart), RowFill(Outline.RowStart);
        for (int32 K = 0; K < Outline.Num; ++K)
            for (int32 Y = Spans[K].Low.Y; Y <= Spans[K].High.Y; ++Y)
            {
                Outline.RowItems[RowFill[Y - Outline.Low.Y]++] = K;
                if (Spans[K].bCells)
                    for (int32 X = Spans[K].Low.X; X <= Spans[K].High.X; ++X)
                        Outline.CellItems[CellFill[(Y - Outline.Low.Y) * Width + X - Outline.Low.X]++] = K;
            }
    }
}

bool FOpenGolfRegionIndex::Covers(int32 I, const TArray<FVector2D>& Outline) const
{
    return Outlines.IsValidIndex(I) && Outlines[I].Data == Outline.GetData() && Outlines[I].Num == Outline.Num();
}

bool FOpenGolfRegionIndex::InGrid(FVector2D Point) const
{
    return Size.X > 0 && Bounds.ExpandBy(-RegionIndexBorderM).IsInsideOrOn(Point);
}

FIntPoint FOpenGolfRegionIndex::CellOf(FVector2D Point) const
{
    return FIntPoint(FMath::Clamp(FMath::FloorToInt((Point.X - Bounds.Min.X) / Cell), 0, Size.X - 1),
        FMath::Clamp(FMath::FloorToInt((Point.Y - Bounds.Min.Y) / Cell), 0, Size.Y - 1));
}

double FOpenGolfRegionIndex::Nearest(const FOutline& Outline, FVector2D Point, double Cap) const
{
    // Edges outside the bounds are at least this far.
    const double Limit = FMath::Min(Cap, FMath::Min(FMath::Min(Point.X - Bounds.Min.X, Bounds.Max.X - Point.X), FMath::Min(Point.Y - Bounds.Min.Y, Bounds.Max.Y - Point.Y)));
    double Best = TNumericLimits<double>::Max();
    // An outline without edges is infinitely far, as a walk round it finds.
    if (Outline.Num == 0)
        return Best;
    if (Outline.Low.X > Outline.High.X || Outline.CellItems.IsEmpty())
        return Limit;
    const FIntPoint Center = CellOf(Point);
    const int32 Width = Outline.High.X - Outline.Low.X + 1;
    auto Visit = [&](int32 X, int32 Y)
    {
        const int32 C = (Y - Outline.Low.Y) * Width + X - Outline.Low.X;
        for (int32 Item = Outline.CellStart[C]; Item < Outline.CellStart[C + 1]; ++Item)
        {
            const int32 K = Outline.CellItems[Item];
            Best = FMath::Min(Best, OpenFairway::Polygon::EdgeDistance(Outline.Data[K], Outline.Data[(K + 1) % Outline.Num], Point));
        }
    };
    // Rings nearer than the outline's cells are empty.
    const int32 Gap = FMath::Max3(0, FMath::Max(Outline.Low.X - Center.X, Center.X - Outline.High.X), FMath::Max(Outline.Low.Y - Center.Y, Center.Y - Outline.High.Y));
    for (int32 Ring = Gap;; ++Ring)
    {
        const int32 X0 = Center.X - Ring, X1 = Center.X + Ring, Y0 = Center.Y - Ring, Y1 = Center.Y + Ring;
        const int32 ColLo = FMath::Max(X0, Outline.Low.X), ColHi = FMath::Min(X1, Outline.High.X);
        for (int32 Y = FMath::Max(Y0, Outline.Low.Y); Y <= FMath::Min(Y1, Outline.High.Y); ++Y)
        {
            if (Y == Y0 || Y == Y1)
            {
                for (int32 X = ColLo; X <= ColHi; ++X)
                    Visit(X, Y);
            }
            else
            {
                if (X0 >= Outline.Low.X)
                    Visit(X0, Y);
                if (X1 != X0 && X1 <= Outline.High.X)
                    Visit(X1, Y);
            }
        }
        if (X0 <= Outline.Low.X && Y0 <= Outline.Low.Y && X1 >= Outline.High.X && Y1 >= Outline.High.Y)
            break;
        // Every unread cell lies outside the rings read so far, at least this far from the point.
        const double Unread = FMath::Min(FMath::Min(Point.X - (Bounds.Min.X + X0 * Cell), Bounds.Min.X + (X1 + 1) * Cell - Point.X),
            FMath::Min(Point.Y - (Bounds.Min.Y + Y0 * Cell), Bounds.Min.Y + (Y1 + 1) * Cell - Point.Y));
        if (FMath::Min(Best, Limit) <= Unread - RegionIndexSlackM)
            break;
    }
    return Best < Limit ? Best : Limit;
}

bool FOpenGolfRegionIndex::Inside(const FOutline& Outline, FVector2D Point) const
{
    const int32 Row = CellOf(Point).Y;
    if (Outline.Low.X > Outline.High.X || Row < Outline.Low.Y || Row > Outline.High.Y)
        return false;
    // Only an edge spanning the point's height can cross its ray, and every such edge is listed in the point's row.
    bool bInside = false;
    for (int32 Item = Outline.RowStart[Row - Outline.Low.Y]; Item < Outline.RowStart[Row - Outline.Low.Y + 1]; ++Item)
    {
        const int32 K = Outline.RowItems[Item];
        // Contains pairs each vertex with the one before it.
        if (OpenFairway::Polygon::Crosses(Outline.Data[(K + 1) % Outline.Num], Outline.Data[K], Point))
            bInside = !bInside;
    }
    return bInside;
}

double FOpenGolfRegionIndex::DistanceTo(int32 I, const TArray<FVector2D>& Outline, FVector2D Point) const
{
    return InGrid(Point) ? Nearest(Outlines[I], Point, TNumericLimits<double>::Max()) : OpenFairway::Polygon::DistanceToOutline(Outline, Point);
}

bool FOpenGolfRegionIndex::Contains(int32 I, const TArray<FVector2D>& Outline, FVector2D Point) const
{
    if (!InGrid(Point))
        return OpenFairway::Polygon::Contains(Outline, Point);
    const FOutline& Indexed = Outlines[I];
    if (Indexed.Num < 3)
        return false;
    // Within OnEdge of an edge counts as inside: a search capped there finds any such edge.
    return Nearest(Indexed, Point, OpenFairway::Polygon::OnEdge) < OpenFairway::Polygon::OnEdge || Inside(Indexed, Point);
}

double FOpenGolfRegionIndex::DistanceFrom(int32 I, const TArray<FVector2D>& Outline, FVector2D Point) const
{
    if (!InGrid(Point))
        return OpenFairway::Polygon::DistanceFromOutline(Outline, Point);
    const FOutline& Indexed = Outlines[I];
    if (Indexed.Num >= 3 && Inside(Indexed, Point))
        return 0.0;
    const double Distance = Nearest(Indexed, Point, TNumericLimits<double>::Max());
    return Indexed.Num >= 3 && Distance < OpenFairway::Polygon::OnEdge ? 0.0 : Distance;
}
