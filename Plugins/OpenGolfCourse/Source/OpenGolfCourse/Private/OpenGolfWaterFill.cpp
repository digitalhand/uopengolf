// SPDX-License-Identifier: MIT
#include "OpenGolfWaterFill.h"
#include "OpenFairway/Polygon.h"
#include "Algo/Reverse.h"

namespace OpenGolfWaterFill
{
    namespace
    {
        double DistanceToSegment(const FVector2D& Point, const FVector2D& A, const FVector2D& B)
        {
            const FVector2D AB = B - A;
            const double Length2 = AB.SizeSquared();
            const double T = Length2 > UE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Point - A, AB) / Length2, 0.0, 1.0) : 0.0;
            return FVector2D::Distance(Point, A + AB * T);
        }
    }

    TArray<bool> Rasterize(const TArray<FVector2D>& Outline, const FVector2D& Origin, double Spacing, int32 Columns, int32 Rows)
    {
        TArray<bool> Inside;
        Inside.SetNumZeroed(Columns * Rows);
        const int32 Count = Outline.Num();
        if (Count < 3 || Spacing <= 0.0)
            return Inside;
        // Each row's crossings of the outline, paired off left to right (even-odd).
        TArray<double> Crossings;
        for (int32 Row = 0; Row < Rows; ++Row)
        {
            const double Y = Origin.Y + Row * Spacing;
            Crossings.Reset();
            for (int32 I = 0, J = Count - 1; I < Count; J = I++)
            {
                const FVector2D& A = Outline[J];
                const FVector2D& B = Outline[I];
                if ((A.Y <= Y) != (B.Y <= Y))
                    Crossings.Add(A.X + (Y - A.Y) / (B.Y - A.Y) * (B.X - A.X));
            }
            Crossings.Sort();
            for (int32 K = 0; K + 1 < Crossings.Num(); K += 2)
            {
                const int32 First = FMath::Max(0, FMath::CeilToInt32((Crossings[K] - Origin.X) / Spacing));
                const int32 Last = FMath::Min(Columns - 1, FMath::FloorToInt32((Crossings[K + 1] - Origin.X) / Spacing));
                for (int32 Column = First; Column <= Last; ++Column)
                    Inside[Row * Columns + Column] = true;
            }
        }
        return Inside;
    }

    TArray<TArray<FVector2D>> Trace(const TArray<bool>& Mask, const FVector2D& Origin, double Spacing, int32 Columns, int32 Rows)
    {
        // Every grid edge between an inside and an outside corner carries the boundary through its midpoint. Key a
        // horizontal edge from corner (C, R) east as 2 * (R * Columns + C), a vertical one north from it as that plus 1.
        auto Horizontal = [Columns](int32 C, int32 R) { return 2 * (static_cast<int64>(R) * Columns + C); };
        auto Vertical = [Columns](int32 C, int32 R) { return 2 * (static_cast<int64>(R) * Columns + C) + 1; };
        auto Point = [&](int64 Key)
        {
            const int64 Corner = Key / 2;
            const double C = static_cast<double>(Corner % Columns), R = static_cast<double>(Corner / Columns);
            return Origin + (Key % 2 == 0 ? FVector2D(C + 0.5, R) : FVector2D(C, R + 0.5)) * Spacing;
        };
        // Each square's corners anticlockwise from its south-west one, a b c d, and its edges between them: south (a-b),
        // east (b-c), north (c-d), west (d-a). Each piece of boundary runs with the inside on its left, so outer edges come
        // out anticlockwise and holes clockwise. Diagonal corners meet only at a point, as the 4-connected flood has it.
        static const int8 Pieces[16][4] = {
            {-1, -1, -1, -1}, {0, 3, -1, -1}, {1, 0, -1, -1}, {1, 3, -1, -1},
            {2, 1, -1, -1}, {0, 3, 2, 1}, {2, 0, -1, -1}, {2, 3, -1, -1},
            {3, 2, -1, -1}, {0, 2, -1, -1}, {1, 0, 3, 2}, {1, 2, -1, -1},
            {3, 1, -1, -1}, {0, 1, -1, -1}, {3, 0, -1, -1}, {-1, -1, -1, -1}};
        TMap<int64, int64> Next;
        TArray<int64> Starts;
        for (int32 R = 0; R + 1 < Rows; ++R)
        {
            for (int32 C = 0; C + 1 < Columns; ++C)
            {
                const int32 Case = (Mask[R * Columns + C] ? 1 : 0) | (Mask[R * Columns + C + 1] ? 2 : 0) |
                    (Mask[(R + 1) * Columns + C + 1] ? 4 : 0) | (Mask[(R + 1) * Columns + C] ? 8 : 0);
                const int64 Edges[4] = {Horizontal(C, R), Vertical(C + 1, R), Horizontal(C, R + 1), Vertical(C, R)};
                for (int32 P = 0; P < 4 && Pieces[Case][P] >= 0; P += 2)
                {
                    Next.Add(Edges[Pieces[Case][P]], Edges[Pieces[Case][P + 1]]);
                    Starts.Add(Edges[Pieces[Case][P]]);
                }
            }
        }
        TArray<TArray<FVector2D>> Loops;
        TSet<int64> Done;
        for (const int64 Start : Starts)
        {
            if (Done.Contains(Start))
                continue;
            TArray<FVector2D> Loop;
            int64 Key = Start;
            do
            {
                Done.Add(Key);
                Loop.Add(Point(Key));
                const int64* To = Next.Find(Key);
                if (!To)
                    break;
                Key = *To;
            } while (Key != Start && !Done.Contains(Key));
            if (Loop.Num() >= 3)
                Loops.Add(MoveTemp(Loop));
        }
        return Loops;
    }

    TArray<FVector2D> Simplify(const TArray<FVector2D>& Loop, double ToleranceCm)
    {
        const int32 Count = Loop.Num();
        if (Count <= 4 || ToleranceCm <= 0.0)
            return Loop;
        // Split the loop at its first point and the point furthest from it, then keep the worst point of each span until
        // every dropped point is within the tolerance.
        int32 Far = 0;
        for (int32 I = 1; I < Count; ++I)
            if (FVector2D::DistSquared(Loop[0], Loop[I]) > FVector2D::DistSquared(Loop[0], Loop[Far]))
                Far = I;
        TArray<bool> Keep;
        Keep.SetNumZeroed(Count);
        Keep[0] = Keep[Far] = true;
        TArray<TPair<int32, int32>> Spans = {{0, Far}, {Far, Count}};
        while (!Spans.IsEmpty())
        {
            const TPair<int32, int32> Span = Spans.Pop(EAllowShrinking::No);
            const FVector2D& A = Loop[Span.Key % Count];
            const FVector2D& B = Loop[Span.Value % Count];
            double Worst = -1.0;
            int32 WorstAt = INDEX_NONE;
            for (int32 I = Span.Key + 1; I < Span.Value; ++I)
            {
                const double Distance = DistanceToSegment(Loop[I % Count], A, B);
                if (Distance > Worst)
                {
                    Worst = Distance;
                    WorstAt = I;
                }
            }
            if (WorstAt != INDEX_NONE && Worst > ToleranceCm)
            {
                Keep[WorstAt % Count] = true;
                Spans.Add({Span.Key, WorstAt});
                Spans.Add({WorstAt, Span.Value});
            }
        }
        TArray<FVector2D> Kept;
        for (int32 I = 0; I < Count; ++I)
            if (Keep[I])
                Kept.Add(Loop[I]);
        return Kept.Num() >= 3 ? Kept : Loop;
    }

    FResult Flood(const TArray<FVector2D>& SeedOutlineCm, double LevelCm, FGround GroundCm, const FSettings& Settings)
    {
        FResult Result;
        if (SeedOutlineCm.Num() < 3)
            return Result;
        const double SpillLimit = FMath::Max(Settings.SpillLimitCm, 0.0);
        const double Skirt = FMath::Max(Settings.SkirtCm, 0.0);
        FBox2D Bounds(SeedOutlineCm);
        Bounds = Bounds.ExpandBy(SpillLimit);

        // The grid covers the spill limit with room around it for the skirt, so nothing reaches its rim.
        double Cell = FMath::Max(Settings.CellCm, 1.0);
        FVector2D Origin;
        int32 Columns = 0, Rows = 0;
        for (;;)
        {
            const double Margin = Skirt + 2.0 * Cell;
            Origin = Bounds.Min - FVector2D(Margin);
            const FVector2D Size = Bounds.GetSize() + FVector2D(2.0 * Margin);
            Columns = FMath::CeilToInt32(Size.X / Cell) + 1;
            Rows = FMath::CeilToInt32(Size.Y / Cell) + 1;
            if (static_cast<int64>(Columns) * Rows <= FMath::Max<int64>(Settings.MaxSamples, 64))
                break;
            Cell *= 1.25;
        }
        Result.CellCm = Cell;
        const int32 Count = Columns * Rows;
        auto At = [&](int32 I) { return Origin + FVector2D(I % Columns, I / Columns) * Cell; };

        const TArray<bool> InSeed = Rasterize(SeedOutlineCm, Origin, Cell, Columns, Rows);
        // Within the spill limit: inside the outline, or no further from it than the limit. Worked out when first asked.
        TArray<uint8> Limit;
        Limit.SetNumZeroed(Count);
        auto InLimit = [&](int32 I)
        {
            if (Limit[I] == 0)
                Limit[I] = InSeed[I] || OpenFairway::Polygon::DistanceToOutline(SeedOutlineCm, At(I)) <= SpillLimit ? 1 : 2;
            return Limit[I] == 1;
        };
        // The ground, sampled when first needed: 0 not yet, 1 known, 2 unknown.
        TArray<double> Ground;
        Ground.SetNumUninitialized(Count);
        TArray<uint8> Sampled;
        Sampled.SetNumZeroed(Count);
        bool bAnyKnown = false;
        auto GroundAt = [&](int32 I) -> TOptional<double>
        {
            if (Sampled[I] == 0)
            {
                const TOptional<double> Height = GroundCm(At(I));
                Sampled[I] = Height.IsSet() ? 1 : 2;
                if (Height.IsSet())
                {
                    Ground[I] = *Height;
                    bAnyKnown = true;
                }
            }
            return Sampled[I] == 1 ? TOptional<double>(Ground[I]) : TOptional<double>();
        };
        // Below the level, or, where the ground is unknown, inside the outline.
        auto Wet = [&](int32 I)
        {
            if (!InLimit(I))
                return false;
            const TOptional<double> Height = GroundAt(I);
            return Height.IsSet() ? *Height < LevelCm : InSeed[I];
        };

        // 1 water, 2 the skirt under the bank.
        TArray<uint8> Mask;
        Mask.SetNumZeroed(Count);
        TArray<int32> Water;
        for (int32 I = 0; I < Count; ++I)
        {
            if (InSeed[I] && Wet(I))
            {
                Mask[I] = 1;
                Water.Add(I);
            }
        }
        const int32 Steps4[4] = {1, -1, Columns, -Columns};
        for (int32 Head = 0; Head < Water.Num(); ++Head)
        {
            for (const int32 Step : Steps4)
            {
                const int32 J = Water[Head] + Step;
                if (Mask[J])
                    continue;
                if (Wet(J))
                {
                    Mask[J] = 1;
                    Water.Add(J);
                }
                else if (!Result.bSpilled && !InLimit(J))
                {
                    const TOptional<double> Height = GroundAt(J);
                    if (Height.IsSet() && *Height < LevelCm)
                    {
                        Result.bSpilled = true;
                        Result.SpillAtCm = At(J);
                    }
                }
            }
        }

        // Nothing known of the ground anywhere: the drawn outline holds the water, as it always did.
        if (!bAnyKnown)
        {
            TArray<FVector2D> Edge = SeedOutlineCm;
            if (OpenFairway::Polygon::SignedArea(Edge) < 0.0)
                Algo::Reverse(Edge);
            Result.EdgesCm.Add(MoveTemp(Edge));
            return Result;
        }
        if (Water.IsEmpty())
            return Result;
        for (const int32 I : Water)
            if (Sampled[I] == 1)
                Result.LowestGroundCm = Result.LowestGroundCm.IsSet() ? FMath::Min(*Result.LowestGroundCm, Ground[I]) : Ground[I];

        // The skirt: out over the bank (ground at or above the level), never over other low ground.
        const int32 Steps8[8] = {1, -1, Columns, -Columns, Columns + 1, Columns - 1, -Columns + 1, -Columns - 1};
        TArray<int32> Front = Water;
        for (int32 Ring = 0; Ring < FMath::CeilToInt32(Skirt / Cell) && !Front.IsEmpty(); ++Ring)
        {
            TArray<int32> Grown;
            for (const int32 I : Front)
            {
                for (const int32 Step : Steps8)
                {
                    const int32 J = I + Step;
                    if (Mask[J])
                        continue;
                    const TOptional<double> Height = GroundAt(J);
                    if (Height.IsSet() && *Height >= LevelCm)
                    {
                        Mask[J] = 2;
                        Grown.Add(J);
                    }
                }
            }
            Front = MoveTemp(Grown);
        }

        TArray<bool> Inside;
        Inside.SetNumUninitialized(Count);
        for (int32 I = 0; I < Count; ++I)
            Inside[I] = Mask[I] != 0;
        // Marching squares leaves steps of up to a quarter cell along a slanting edge; under the bank they do not show.
        const double Tolerance = FMath::Max(0.3 * Cell, 5.0);
        for (TArray<FVector2D>& Loop : Trace(Inside, Origin, Cell, Columns, Rows))
        {
            // Holes wind clockwise: the islands keep their ground, and the surface runs on beneath them.
            if (OpenFairway::Polygon::SignedArea(Loop) <= 0.0)
                continue;
            TArray<FVector2D> Edge = Simplify(Loop, Tolerance);
            if (Edge.Num() >= 3 && OpenFairway::Polygon::SignedArea(Edge) > 0.0)
                Result.EdgesCm.Add(MoveTemp(Edge));
        }
        return Result;
    }
}
