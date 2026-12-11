// SPDX-License-Identifier: MIT
#include "OpenGolfTerrainBoundaries.h"
#include "OpenGolfBoundaryIndex.h"
#include "OpenGolfOutline.h"
#include "OpenGolfTerrain.h"
#include "Algo/Reverse.h"
#include "CompGeom/Delaunay2.h"

namespace OpenGolfTerrainBoundaries
{
    namespace
    {
        using UE::Geometry::FIndex2i;

        bool CheckFaces(const UOpenGolfTerrainDefinition& D, FString& Error)
        {
            if (D.BoundaryFaces.IsEmpty())
            {
                Error = TEXT("The terrain has no boundary faces.");
                return false;
            }
            const FBox2D Detail(D.DetailMinimumM - FVector2D(0.001), D.DetailMaximumM + FVector2D(0.001));
            TMap<FName, const UOpenGolfSurfacePreset*> Presets;
            for (const FOpenGolfBoundaryFace& Face : D.BoundaryFaces)
            {
                if (Face.Kind.IsNone() || !Face.Surface || !Face.Surface->Material)
                {
                    Error = FString::Printf(TEXT("Boundary face '%s' needs a kind and a surface preset with a material."), *Face.Kind.ToString());
                    return false;
                }
                if (const UOpenGolfSurfacePreset** Existing = Presets.Find(Face.Kind); Existing && *Existing != Face.Surface)
                {
                    Error = FString::Printf(TEXT("Every '%s' face must use the same surface preset."), *Face.Kind.ToString());
                    return false;
                }
                Presets.Add(Face.Kind, Face.Surface);
                if (Face.Loops.IsEmpty())
                {
                    Error = FString::Printf(TEXT("A '%s' face has no outline."), *Face.Kind.ToString());
                    return false;
                }
                for (const FOpenGolfBoundaryLoop& Loop : Face.Loops)
                {
                    if (Loop.PointsM.Num() < 3)
                    {
                        Error = FString::Printf(TEXT("A '%s' face has a loop with fewer than three points."), *Face.Kind.ToString());
                        return false;
                    }
                    for (const FVector2D& Point : Loop.PointsM)
                        if (!FMath::IsFinite(Point.X) || !FMath::IsFinite(Point.Y) || !Detail.IsInside(Point))
                        {
                            Error = FString::Printf(TEXT("A '%s' face reaches outside the detailed area at (%.2f, %.2f)."),
                                *Face.Kind.ToString(), Point.X, Point.Y);
                            return false;
                        }
                }
            }
            return true;
        }

        /** Exact shared points are kept apart only by real distance: a tenth of a millimetre keys a point. */
        FInt64Point Key(FVector2D Point)
        {
            return FInt64Point(FMath::RoundToInt64(Point.X * 10000), FMath::RoundToInt64(Point.Y * 10000));
        }
    }

    float GroundCut(FName Kind)
    {
        static const TMap<FName, float> Cuts = {{TEXT("rough"), 1.f}, {TEXT("first_cut"), 2.f}, {TEXT("fairway"), 3.f},
            {TEXT("collar"), 4.f}, {TEXT("green"), 5.f}, {TEXT("teebox"), 6.f}};
        return Cuts.FindRef(Kind);
    }

    bool Triangulate(const UOpenGolfTerrainDefinition& D, FGround& Out, FString& Error)
    {
        Out = FGround();
        if (!CheckFaces(D, Error))
            return false;
        const FOpenGolfBoundaryIndex Index(D.BoundaryFaces);
        TMap<FInt64Point, int32> PointIndex;
        auto AddPoint = [&](FVector2D Point)
        {
            if (const int32* Found = PointIndex.Find(Key(Point)))
                return *Found;
            PointIndex.Add(Key(Point), Out.Points.Num());
            return Out.Points.Add(Point);
        };
        const FVector2D Min = D.DetailMinimumM, Max = D.DetailMaximumM;
        // The detailed area's border meets the Landscape, so its vertices stay on the Landscape's grid.
        auto OnBorder = [&](FVector2D A, FVector2D B, int32 Axis)
        {
            return (FMath::IsNearlyEqual(A[Axis], Min[Axis], 1e-6) && FMath::IsNearlyEqual(B[Axis], Min[Axis], 1e-6)) ||
                   (FMath::IsNearlyEqual(A[Axis], Max[Axis], 1e-6) && FMath::IsNearlyEqual(B[Axis], Max[Axis], 1e-6));
        };
        TSet<uint64> Seen;
        TArray<FIndex2i> Edges;
        for (const FOpenGolfBoundaryIndex::FEdge& Edge : Index.Edges)
        {
            const int32 First = AddPoint(Edge.A), Last = AddPoint(Edge.B);
            if (First == Last)
                continue;
            const uint64 Pair = (uint64(FMath::Min(First, Last)) << 32) | uint32(FMath::Max(First, Last));
            if (Seen.Contains(Pair))
                continue;
            Seen.Add(Pair);
            TArray<FVector2D> Inner;
            const bool bAlongY = OnBorder(Edge.A, Edge.B, 0), bAlongX = OnBorder(Edge.A, Edge.B, 1);
            if (bAlongX || bAlongY)
            {
                const int32 Axis = bAlongX ? 0 : 1;
                const double Step = D.LandscapeSpacingM, Base = D.MinimumM[Axis];
                const double Low = FMath::Min(Edge.A[Axis], Edge.B[Axis]), High = FMath::Max(Edge.A[Axis], Edge.B[Axis]);
                for (double Grid = Base + FMath::FloorToDouble((Low - Base) / Step + 1) * Step; Grid < High - 1e-6; Grid += Step)
                    if (Grid > Low + 1e-6)
                    {
                        FVector2D Point = Edge.A;
                        Point[Axis] = Grid;
                        Inner.Add(Point);
                    }
                if (Edge.A[Axis] > Edge.B[Axis])
                    Algo::Reverse(Inner);
            }
            else
            {
                const int32 Steps = FMath::Max(1, FMath::CeilToInt((Edge.B - Edge.A).Size() / EdgeSpacingM));
                for (int32 S = 1; S < Steps; ++S)
                    Inner.Add(FMath::Lerp(Edge.A, Edge.B, double(S) / Steps));
            }
            int32 Previous = First;
            for (const FVector2D& Point : Inner)
            {
                const int32 Next = AddPoint(Point);
                Edges.Emplace(Previous, Next);
                Previous = Next;
            }
            Edges.Emplace(Previous, Last);
        }
        auto NearEdge = [&](FVector2D Point)
        {
            bool bNear = false;
            Index.ForEachEdgeNear(Point, EdgeClearanceM, [&](int32 E)
            {
                bNear = bNear || (FOpenGolfBoundaryIndex::ClosestPoint(Index.Edges[E], Point) - Point).Size() < EdgeClearanceM;
            });
            return bNear;
        };
        // A water bed with a cut or a natural bank's face at its edge: the bank there needs far finer ground than open rough.
        const FBox2D Detail(Min, Max);
        TArray<const FOpenGolfWaterBed*> Cuts;
        for (const FOpenGolfWaterBed& Bed : D.WaterBeds)
            if ((Bed.LipWidthM > 0 || Bed.CrestReachM() > 0) && Bed.OutlineM.Num() >= 3)
                Cuts.Add(&Bed);
        // A natural bank's face runs outside the outline; the fine ground reaches past it. Inside, it reaches the cut's
        // foot, or the face's.
        auto Outside = [](const FOpenGolfWaterBed& Bed) { return FMath::Max(ShoreBandOutsideM, Bed.CrestReachM()); };
        auto Inside = [](const FOpenGolfWaterBed& Bed) { return Bed.CrestReachM() > 0 ? Bed.FaceFootInsetM() : Bed.LipWidthM; };
        // Past a natural bank's face the fine grid reaches the bed, so the bowl is drawn as deep as it is.
        auto Under = [](const FOpenGolfWaterBed& Bed) { return Bed.CrestReachM() > 0 ? FMath::Max(ShoreBandInsideM, Bed.BankWidthM) : ShoreBandInsideM; };
        auto AtCut = [&](FVector2D Point)
        {
            for (const FOpenGolfWaterBed* Bed : Cuts)
            {
                if (Bed->BoundsM.bIsValid && !Bed->BoundsM.ExpandBy(Outside(*Bed)).IsInsideOrOn(Point))
                    continue;
                const double Edge = Bed->SignedDistance(Point);
                if (Edge <= Outside(*Bed) && Edge >= -(Inside(*Bed) + Under(*Bed)))
                    return true;
            }
            return false;
        };
        // Open ground at the detail spacing, and regions with a finer spacing (a contoured green) at their own, as BuildTerrain.
        for (double Y = Min.Y + D.DetailSpacingM * 0.5; Y < Max.Y; Y += D.DetailSpacingM)
            for (double X = Min.X + D.DetailSpacingM * 0.5; X < Max.X; X += D.DetailSpacingM)
            {
                const FVector2D P(X, Y);
                bool bFine = false;
                for (const auto& R : D.Regions)
                    bFine |= R.SpacingM < D.DetailSpacingM && D.Contains(R.OutlineM, P);
                if (!bFine && !NearEdge(P) && !AtCut(P))
                    AddPoint(P);
            }
        for (const FOpenGolfWaterBed* Bed : Cuts)
        {
            // A natural bank has no first-cut face outlining its crest. Sample the crest and the bends below it, or rows
            // across its whole face, from its foot to its reach, so the curve shows.
            const bool bFace = Bed->CrestReachM() > 0;
            const int32 Divisions = bFace ? FMath::CeilToInt((Inside(*Bed) + Bed->CrestReachM()) / FaceRowSpacingM) : Bed->bNaturalBank ? 4 : 2;
            for (int32 IRow = Bed->bNaturalBank ? 0 : 1; IRow <= Divisions; ++IRow)
            {
                const double InsetM = bFace ? Inside(*Bed) - (Inside(*Bed) + Bed->CrestReachM()) * IRow / Divisions : Bed->LipWidthM * IRow / Divisions;
                const TArray<FVector2D> Row = OpenGolfOutline::Offset(Bed->OutlineM, -InsetM);
                for (int32 I = 0; I < Row.Num(); ++I)
                {
                    const FVector2D A = Row[I], B = Row[(I + 1) % Row.Num()];
                    const int32 Steps = FMath::Max(1, FMath::CeilToInt((B - A).Size() / ShoreRowSpacingM));
                    for (int32 S = 0; S < Steps; ++S)
                        if (const FVector2D P = FMath::Lerp(A, B, double(S) / Steps); Detail.IsInside(P) && !NearEdge(P))
                            AddPoint(P);
                }
            }
            // ...and a fine grid over the bank on either side of it.
            const FBox2D Band = FBox2D(Bed->OutlineM).ExpandBy(Outside(*Bed));
            for (double Y = FMath::FloorToDouble(Band.Min.Y / ShoreGridM) * ShoreGridM + ShoreGridM * 0.5; Y < Band.Max.Y; Y += ShoreGridM)
                for (double X = FMath::FloorToDouble(Band.Min.X / ShoreGridM) * ShoreGridM + ShoreGridM * 0.5; X < Band.Max.X; X += ShoreGridM)
                {
                    const FVector2D P(X, Y);
                    const double Edge = Bed->SignedDistance(P);
                    // Clear of the cut's rows or the face's, whose points already shape it.
                    const bool bOnCut = Edge < Bed->CrestReachM() + ShoreGridM * 0.5 && Edge > -(Inside(*Bed) + ShoreGridM * 0.5);
                    if (Detail.IsInside(P) && AtCut(P) && !bOnCut && !NearEdge(P))
                        AddPoint(P);
                }
        }
        for (int32 RI = 0; RI < D.Regions.Num(); ++RI)
        {
            const auto& R = D.Regions[RI];
            if (R.SpacingM >= D.DetailSpacingM || R.OutlineM.Num() < 3)
                continue;
            const FBox2D Box(R.OutlineM);
            for (double Y = Box.Min.Y + R.SpacingM * 0.5; Y < Box.Max.Y; Y += R.SpacingM)
                for (double X = Box.Min.X + R.SpacingM * 0.5; X < Box.Max.X; X += R.SpacingM)
                {
                    const FVector2D P(X, Y);
                    if (!D.Contains(R.OutlineM, P) || NearEdge(P))
                        continue;
                    bool bFiner = false;
                    for (int32 Other = 0; Other < D.Regions.Num(); ++Other)
                        if (Other != RI && (D.Regions[Other].SpacingM < R.SpacingM || (D.Regions[Other].SpacingM == R.SpacingM && Other > RI)))
                            bFiner |= D.Contains(D.Regions[Other].OutlineM, P);
                    if (!bFiner)
                        AddPoint(P);
                }
        }
        if (Out.Points.Num() > 200000)
        {
            Error = TEXT("Boundary ground exceeds 200,000 vertices; increase sample spacing.");
            return false;
        }
        UE::Geometry::FDelaunay2 Delaunay;
        Delaunay.bAutomaticallyFixEdgesToDuplicateVertices = true;
        if (!Delaunay.Triangulate(Out.Points, Edges))
        {
            Error = TEXT("Could not triangulate the boundary faces. Check for boundaries that cross themselves.");
            return false;
        }
        for (const auto& Triangle : Delaunay.GetTriangles())
        {
            const FVector2D A = Out.Points[Triangle.A], B = Out.Points[Triangle.B], C = Out.Points[Triangle.C];
            const double Area = FMath::Abs(FVector2D::CrossProduct(B - A, C - A)) * 0.5;
            const int32 Face = Index.FaceAt((A + B + C) / 3);
            if (Face == INDEX_NONE)
            {
                if (Area < 1e-6)
                    continue;
                const FVector2D Centre = (A + B + C) / 3;
                Error = FString::Printf(TEXT("The boundary faces leave a gap near (%.2f, %.2f)."), Centre.X, Centre.Y);
                return false;
            }
            Out.Triangles.Add(Triangle);
            Out.Faces.Add(Face);
        }
        return !Out.Triangles.IsEmpty();
    }

    double PivotReachM(const FBox& Box)
    {
        return FVector2D(FMath::Max(FMath::Abs(Box.Min.X), FMath::Abs(Box.Max.X)), FMath::Max(FMath::Abs(Box.Min.Y), FMath::Abs(Box.Max.Y))).Size() / 100 + 0.01;
    }

    bool TileEdgeData(const FOpenGolfBoundaryIndex& Index, FName Kind, FVector2D Center, double Reach, double Rise, TArray<float>& Out)
    {
        Out.Init(0, EdgeDataFloats);
        const bool bInside = Index.KindAt(Center) == Kind;
        // The kind's edges with ground of another kind across them; the detailed area's border is not a line.
        TArray<int32, TInlineAllocator<64>> Near;
        Index.ForEachEdgeNear(Center, Reach + Rise, [&](int32 E)
        {
            const int32 Across = Index.FaceAcross(E);
            if (Index.FaceKinds[Index.Edges[E].Face] == Kind && Across != INDEX_NONE && Index.FaceKinds[Across] != Kind)
                Near.AddUnique(E);
        });
        int32 Nearest = INDEX_NONE;
        double Best = Reach + Rise;
        FVector2D Closest = Center;
        for (const int32 E : Near)
        {
            const FVector2D Point = FOpenGolfBoundaryIndex::ClosestPoint(Index.Edges[E], Center);
            if (const double Distance = (Point - Center).Size(); Distance < Best)
            {
                Best = Distance;
                Nearest = E;
                Closest = Point;
            }
        }
        if (Nearest == INDEX_NONE || (bInside && Best >= Reach))
        {
            if (!bInside)
                return false;
            if (Nearest == INDEX_NONE)
            {
                Out[0] = float(EEdgeMode::Inside);
                return true;
            }
        }
        else if (!bInside && Best >= Reach)
            return false;
        auto Rises = [&](int32 E)
        {
            return Index.FaceSurfaces[Index.FaceAcross(E)] != EOpenFairwaySurface::Sand;
        };
        auto Write = [&](int32 Slot, FVector2D Normal, FVector2D Point)
        {
            Out[Slot] = float(Normal.X);
            Out[Slot + 1] = float(Normal.Y);
            Out[Slot + 2] = float(FVector2D::DotProduct(Normal, Point));
        };
        if (Best >= Reach)
        {
            // Wholly inside: no fold, only the rough's rise, measured from the nearest point of the boundary.
            const FVector2D Normal = (Closest - Center).GetSafeNormal();
            Out[0] = float(EEdgeMode::Both);
            Write(1, Normal, Closest);
            Write(4, Normal, Closest);
            Out[7] = Rises(Nearest) ? 3.f : 0.f;
            return true;
        }
        const FVector2D NormalA = Index.Outward(Nearest);
        const FVector2D DirectionA = (Index.Edges[Nearest].B - Index.Edges[Nearest].A).GetSafeNormal();
        // A second line where the boundary turns within the tile: at a corner, a tight bend or across a narrow strip.
        int32 Second = INDEX_NONE;
        double SecondBest = Reach;
        const double Cosine = FMath::Cos(FMath::DegreesToRadians(CornerDeg));
        for (const int32 E : Near)
        {
            const FVector2D Direction = (Index.Edges[E].B - Index.Edges[E].A).GetSafeNormal();
            const double Distance = (FOpenGolfBoundaryIndex::ClosestPoint(Index.Edges[E], Center) - Center).Size();
            if (E != Nearest && FVector2D::DotProduct(Direction, DirectionA) < Cosine && Distance < SecondBest)
            {
                SecondBest = Distance;
                Second = E;
            }
        }
        Write(1, NormalA, Index.Edges[Nearest].A);
        Out[7] = Rises(Nearest) ? 1.f : 0.f;
        if (Second == INDEX_NONE)
        {
            Out[0] = float(EEdgeMode::Both);
            Write(4, NormalA, Index.Edges[Nearest].A);
            Out[7] *= 3;
            return true;
        }
        // The far end of the second edge lies inside line A at a convex corner (the kind is inside both lines) and
        // outside it at a concave one (inside either).
        const FOpenGolfBoundaryIndex::FEdge& Other = Index.Edges[Second];
        const double OffsetA = FVector2D::DotProduct(NormalA, Index.Edges[Nearest].A);
        const double SideA = FVector2D::DotProduct(NormalA, Other.A) - OffsetA, SideB = FVector2D::DotProduct(NormalA, Other.B) - OffsetA;
        const double Far = FMath::Abs(SideA) > FMath::Abs(SideB) ? SideA : SideB;
        Out[0] = float(Far <= 0 ? EEdgeMode::Both : EEdgeMode::Either);
        Write(4, Index.Outward(Second), Other.A);
        Out[7] += Rises(Second) ? 2.f : 0.f;
        return true;
    }
}
