// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Algo/Reverse.h"
#include "Engine/StaticMesh.h"
#include "OpenGolfBoundaryIndex.h"
#include "OpenGolfTerrain.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainBoundaryFacesTest, "UOpenGolf.Course.Terrain.BoundaryFaces",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainSquarePlacementTest, "UOpenGolf.Course.Terrain.SquarePlacement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace TerrainBoundaryFacesTestDetail
{
    constexpr double Smallest = 0.25;

    FOpenGolfBoundaryFace Face(FName Kind, std::initializer_list<TArray<FVector2D>> Loops)
    {
        FOpenGolfBoundaryFace Result;
        Result.Kind = Kind;
        for (const TArray<FVector2D>& Loop : Loops)
            Result.Loops.Add({Loop});
        return Result;
    }

    TArray<FVector2D> Box(FVector2D Min, FVector2D Max)
    {
        return {Min, FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y)};
    }

    /** A 6 x 4 m fairway inside a first cut reaching 1.5 m round it, in rough. The first cut runs clockwise on purpose. */
    UOpenGolfTerrainDefinition* MakeDefinition()
    {
        auto* D = NewObject<UOpenGolfTerrainDefinition>();
        D->DefaultSurface = NewObject<UOpenGolfSurfacePreset>();
        D->DetailMinimumM = FVector2D(-10, -10);
        D->DetailMaximumM = FVector2D(10, 10);
        D->LevelTeeHalfSizeM = FVector2D::ZeroVector;
        const TArray<FVector2D> Fairway = Box(FVector2D(-3, -2), FVector2D(3, 2));
        TArray<FVector2D> Cut = Box(FVector2D(-4.5, -3.5), FVector2D(4.5, 3.5));
        Algo::Reverse(Cut);
        D->BoundaryFaces = {Face(TEXT("fairway"), {Fairway}), Face(TEXT("first_cut"), {Cut, Fairway}),
            Face(TEXT("rough"), {Box(D->DetailMinimumM, D->DetailMaximumM), Cut})};
        return D;
    }

    UOpenGolfVegetationPreset* MakePreset(FName Kind, double OverlapM)
    {
        auto* P = NewObject<UOpenGolfVegetationPreset>();
        P->PlacementPattern = EOpenGolfPlacementPattern::Tiled;
        P->Surface = EOpenFairwaySurface::Rough;
        P->BoundaryClearanceM = 0;
        P->EdgeOverlapM = static_cast<float>(OverlapM);
        P->BoundaryKind = Kind;
        for (const double Size : {1.0, 0.5, Smallest})
        {
            FOpenGolfGrassTile Tile;
            Tile.SizeM = Size;
            Tile.Meshes.Add(NewObject<UStaticMesh>());
            P->Tiles.Add(Tile);
        }
        return P;
    }

    bool FlatGround(FVector2D XY, FVector& Position, FVector& Normal)
    {
        Position = FVector(XY.X * 100, XY.Y * 100, 0);
        Normal = FVector::UpVector;
        return true;
    }
}

bool FTerrainBoundaryFacesTest::RunTest(const FString& Parameters)
{
    using namespace TerrainBoundaryFacesTestDetail;
    const UOpenGolfTerrainDefinition* D = MakeDefinition();
    const FOpenGolfBoundaryIndex Index(D->BoundaryFaces);
    TestEqual(TEXT("Fairway holds its centre"), Index.KindAt(FVector2D(0, 0)), FName(TEXT("fairway")));
    TestEqual(TEXT("The first cut's hole is not first cut"), Index.KindAt(FVector2D(2.9, 1.9)), FName(TEXT("fairway")));
    TestEqual(TEXT("First cut between its loops"), Index.KindAt(FVector2D(3.5, 0)), FName(TEXT("first_cut")));
    TestEqual(TEXT("Rough beyond the first cut"), Index.KindAt(FVector2D(6, 6)), FName(TEXT("rough")));
    TestEqual(TEXT("Nothing outside the faces"), Index.KindAt(FVector2D(12, 0)), FName(NAME_None));
    TestEqual(TEXT("Distance to the first cut's nearer edge"), Index.DistanceToKindEdge(FVector2D(3.5, 0), TEXT("first_cut"), 5), 0.5, 1e-9);
    TestEqual(TEXT("A far edge stops at the limit"), Index.DistanceToKindEdge(FVector2D(-8, -8), TEXT("first_cut"), 1), 1.0, 1e-9);
    // Loops are reordered so the face is always on the left: the clockwise first cut's outer edge points out of it.
    for (int32 E = 0; E < Index.Edges.Num(); ++E)
    {
        const auto& Edge = Index.Edges[E];
        const FVector2D Middle = (Edge.A + Edge.B) * 0.5;
        TestEqual(TEXT("An edge's face lies inside its normal"), Index.FaceAt(Middle - Index.Outward(E) * 0.01), Edge.Face);
    }
    TestTrue(TEXT("A box across the fairway's edge is hit"), Index.KindEdgeHitsBox(FBox2D(FVector2D(2.9, 0), FVector2D(3.1, 0.2)), TEXT("fairway")));
    TestFalse(TEXT("A box inside the fairway is not"), Index.KindEdgeHitsBox(FBox2D(FVector2D(2.6, 0), FVector2D(2.8, 0.2)), TEXT("fairway")));

    FString Error;
    TArray<FOpenGolfScatterPoint> Points;
    // Folded blades reach across the line; every tile still touches its kind.
    const UOpenGolfVegetationPreset* Cut = MakePreset(TEXT("first_cut"), 0.05);
    if (!TestTrue(TEXT("First cut scatter succeeds"), D->Scatter(*Cut, nullptr, FlatGround, Points, Error)))
        return false;
    double CutArea = 0;
    bool bTouches = true;
    for (const auto& Point : Points)
    {
        const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
        const double Half = Cut->Tiles[Point.Tile].SizeM * 0.5;
        CutArea += FMath::Square(2 * Half);
        bool bAny = Index.KindAt(Center) == TEXT("first_cut");
        for (const FVector2D Corner : {FVector2D(-1, -1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(1, 1)})
            bAny |= Index.KindAt(Center + Corner * (Half + 0.05)) == TEXT("first_cut");
        bTouches &= bAny;
    }
    TestTrue(TEXT("Every first cut tile touches the first cut"), bTouches);
    // 9 x 7 less 6 x 4 is 39 m2, and one row of smallest tiles reaches across each line, 32 m and 20 m long: the outer
    // row's four corner tiles add what the inner row's four shared corners take away.
    TestEqual(TEXT("First cut tiles cover the first cut and one row past each line"), CutArea, 39 + (32 + 20) * Smallest, 1e-6);
    AddInfo(FString::Printf(TEXT("First cut tiles: %d covering %.2f m2"), Points.Num(), CutArea));

    // Blades with no fold stay wholly on their kind.
    const UOpenGolfVegetationPreset* Fairway = MakePreset(TEXT("fairway"), 0);
    if (!TestTrue(TEXT("Fairway scatter succeeds"), D->Scatter(*Fairway, nullptr, FlatGround, Points, Error)))
        return false;
    double FairwayArea = 0;
    for (const auto& Point : Points)
    {
        const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
        const double Half = Fairway->Tiles[Point.Tile].SizeM * 0.5;
        FairwayArea += FMath::Square(2 * Half);
        TestTrue(TEXT("A fairway tile lies within the fairway"), FMath::Abs(Center.X) + Half <= 3 + 1e-9 && FMath::Abs(Center.Y) + Half <= 2 + 1e-9);
    }
    TestEqual(TEXT("Fairway tiles fill the fairway"), FairwayArea, 24.0, 0.01);

    // A fairway turned off the tile grid: folded tiles cover every point of it right up to the line, with no stepped gap.
    {
        auto* Turned = NewObject<UOpenGolfTerrainDefinition>();
        Turned->DefaultSurface = D->DefaultSurface;
        Turned->DetailMinimumM = D->DetailMinimumM;
        Turned->DetailMaximumM = D->DetailMaximumM;
        Turned->LevelTeeHalfSizeM = FVector2D::ZeroVector;
        auto Turn = [](TArray<FVector2D> Loop)
        {
            for (FVector2D& P : Loop)
                P = P.GetRotated(30);
            return Loop;
        };
        const TArray<FVector2D> Inner = Turn(Box(FVector2D(-3, -2), FVector2D(3, 2)));
        const TArray<FVector2D> Outer = Turn(Box(FVector2D(-4.5, -3.5), FVector2D(4.5, 3.5)));
        TArray<FVector2D> Hole = Inner;
        Algo::Reverse(Hole);
        TArray<FVector2D> OuterHole = Outer;
        Algo::Reverse(OuterHole);
        Turned->BoundaryFaces = {Face(TEXT("fairway"), {Inner}), Face(TEXT("first_cut"), {Outer, Hole}),
            Face(TEXT("rough"), {Box(Turned->DetailMinimumM, Turned->DetailMaximumM), OuterHole})};
        const FOpenGolfBoundaryIndex TurnedIndex(Turned->BoundaryFaces);
        for (const FName Kind : {FName(TEXT("fairway")), FName(TEXT("first_cut"))})
        {
            const UOpenGolfVegetationPreset* Preset = MakePreset(Kind, 0.05);
            if (!TestTrue(TEXT("Turned scatter succeeds"), Turned->Scatter(*Preset, nullptr, FlatGround, Points, Error)))
                return false;
            // Tiles by the 1 m cell holding their centre, so each sample checks only nearby tiles.
            TMultiMap<FIntPoint, FBox2D> Tiles;
            for (const auto& Point : Points)
            {
                const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
                const double Half = Preset->Tiles[Point.Tile].SizeM * 0.5;
                Tiles.Add(FIntPoint(FMath::FloorToInt(Center.X), FMath::FloorToInt(Center.Y)), FBox2D(Center - FVector2D(Half), Center + FVector2D(Half)));
            }
            int32 Samples = 0, Bare = 0;
            for (double Y = -6; Y <= 6; Y += 0.05)
                for (double X = -6; X <= 6; X += 0.05)
                {
                    const FVector2D Sample(X + 0.0123, Y + 0.0071);
                    if (TurnedIndex.KindAt(Sample) != Kind)
                        continue;
                    ++Samples;
                    bool bCovered = false;
                    for (int32 CY = FMath::FloorToInt(Sample.Y) - 1; CY <= FMath::FloorToInt(Sample.Y) + 1 && !bCovered; ++CY)
                        for (int32 CX = FMath::FloorToInt(Sample.X) - 1; CX <= FMath::FloorToInt(Sample.X) + 1 && !bCovered; ++CX)
                            for (auto It = Tiles.CreateConstKeyIterator(FIntPoint(CX, CY)); It && !bCovered; ++It)
                                bCovered = It.Value().IsInsideOrOn(Sample);
                    Bare += !bCovered;
                }
            TestTrue(FString::Printf(TEXT("Turned %s is sampled"), *Kind.ToString()), Samples > 1000);
            TestEqual(FString::Printf(TEXT("Every point of the turned %s lies under a tile"), *Kind.ToString()), Bare, 0);
        }
    }
    return true;
}
bool FTerrainSquarePlacementTest::RunTest(const FString& Parameters)
{
    using namespace TerrainBoundaryFacesTestDetail;
    // A turned fairway crossing several 64 m squares: placing some squares again gives exactly the tiles a full placement
    // puts in them, which is what lets an edit patch the grass square by square.
    auto* D = NewObject<UOpenGolfTerrainDefinition>();
    D->DefaultSurface = NewObject<UOpenGolfSurfacePreset>();
    D->DetailMinimumM = FVector2D(-100, -60);
    D->DetailMaximumM = FVector2D(100, 60);
    D->LevelTeeHalfSizeM = FVector2D::ZeroVector;
    TArray<FVector2D> Fairway;
    for (int32 I = 0; I < 40; ++I)
    {
        const double Angle = 2 * PI * I / 40;
        Fairway.Add(FVector2D(FMath::Cos(Angle) * 85, FMath::Sin(Angle) * 30).GetRotated(17) + FVector2D(-6, 4));
    }
    TArray<FVector2D> Hole = Fairway;
    Algo::Reverse(Hole);
    D->BoundaryFaces = {Face(TEXT("fairway"), {Fairway}), Face(TEXT("rough"), {Box(D->DetailMinimumM, D->DetailMaximumM), Hole})};
    auto* P = NewObject<UOpenGolfVegetationPreset>();
    P->PlacementPattern = EOpenGolfPlacementPattern::Tiled;
    P->Surface = EOpenFairwaySurface::Rough;
    P->BoundaryClearanceM = 0;
    P->EdgeOverlapM = 0.05f;
    P->BoundaryKind = TEXT("fairway");
    P->Seed = 4242;
    for (const double Size : {2.0, 1.0, 0.5})
    {
        FOpenGolfGrassTile Tile;
        Tile.SizeM = Size;
        for (int32 M = 0; M < 3; ++M)
            Tile.Meshes.Add(NewObject<UStaticMesh>());
        P->Tiles.Add(Tile);
    }
    TArray<FOpenGolfScatterPoint> Full, Patch;
    FString Error;
    if (!TestTrue(TEXT("Full placement succeeds"), D->Scatter(*P, nullptr, FlatGround, Full, Error)))
    {
        AddError(Error);
        return false;
    }
    const TSet<FIntPoint> Squares = {UOpenGolfTerrainDefinition::SquareAt(FVector2D(0, 0)), UOpenGolfTerrainDefinition::SquareAt(FVector2D(-70, 10))};
    TestEqual(TEXT("Squares are 64 m"), UOpenGolfTerrainDefinition::SquareAt(FVector2D(63.9, -0.1)), FIntPoint(0, -1));
    if (!TestTrue(TEXT("Square placement succeeds"), D->Scatter(*P, nullptr, FlatGround, Patch, Error, 0, &Squares)))
    {
        AddError(Error);
        return false;
    }
    auto Key = [](const FOpenGolfScatterPoint& Point)
    {
        const FVector L = Point.Transform.GetLocation();
        return FString::Printf(TEXT("%.4f,%.4f,%d,%d,%.5f"), L.X, L.Y, Point.Tile, Point.Seed, Point.Transform.GetRotation().Rotator().Yaw);
    };
    TArray<FString> Expected, Actual;
    for (const auto& Point : Full)
        if (Squares.Contains(UOpenGolfTerrainDefinition::SquareAt(FVector2D(Point.Transform.GetLocation()) / 100)))
            Expected.Add(Key(Point));
    for (const auto& Point : Patch)
        Actual.Add(Key(Point));
    Expected.Sort();
    Actual.Sort();
    TestTrue(TEXT("The squares hold tiles"), Expected.Num() > 500);
    TestTrue(TEXT("The rest of the fairway holds more"), Full.Num() > Expected.Num() + 500);
    TestEqual(TEXT("Square placement places as many tiles as the full placement does there"), Actual.Num(), Expected.Num());
    TestTrue(TEXT("And exactly the same tiles"), Actual == Expected);
    return true;
}

#endif
