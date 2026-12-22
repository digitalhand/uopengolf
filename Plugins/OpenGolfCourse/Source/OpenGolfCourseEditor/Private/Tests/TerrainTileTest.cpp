// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTerrainBuilder.h"
#include "OpenGolfTerrainTiles.h"

namespace TerrainTileTestDetail
{
    UOpenGolfSurfacePreset* Preset(EOpenFairwaySurface Surface)
    {
        auto* Result = NewObject<UOpenGolfSurfacePreset>();
        Result->Surface = Surface;
        return Result;
    }

    TArray<FVector2D> Circle(FVector2D Centre, double Radius, int32 Count = 40)
    {
        TArray<FVector2D> Points;
        for (int32 I = 0; I < Count; ++I)
        {
            const double A = 2 * PI * I / Count;
            Points.Add(Centre + FVector2D(FMath::Cos(A), FMath::Sin(A) * 0.8) * Radius);
        }
        return Points;
    }

    /** Course ground with a green straddling the edge x = 0 between squares (-1, -1) and (0, -1). */
    UOpenGolfTerrainDefinition* Course(UOpenGolfSurfacePreset*& Green)
    {
        auto* D = NewObject<UOpenGolfTerrainDefinition>();
        D->DefaultSurface = Preset(EOpenFairwaySurface::Rough);
        D->DetailSpacingM = 2;
        D->MinimumM = FVector2D(-64, -64);
        D->MaximumM = FVector2D(192, 128);
        D->ElevationOriginM = FVector2D(-64, -64);
        D->ElevationSpacingM = 1;
        D->ElevationSize = FIntPoint(257, 193);
        for (int32 Y = 0; Y < D->ElevationSize.Y; ++Y)
            for (int32 X = 0; X < D->ElevationSize.X; ++X)
                D->ElevationM.Add(0.02 * X + 0.5 * FMath::Sin(Y * 0.1));
        FOpenGolfTerrainRegion Fairway;
        Fairway.Name = TEXT("way/1");
        Fairway.Surface = Preset(EOpenFairwaySurface::Fairway);
        Fairway.SpacingM = 1;
        Fairway.OutlineM = Circle(FVector2D(-4, -34), 26);
        FOpenGolfTerrainRegion GreenRegion;
        GreenRegion.Name = TEXT("way/2");
        Green = GreenRegion.Surface = Preset(EOpenFairwaySurface::Green);
        GreenRegion.SpacingM = 0.5;
        GreenRegion.OutlineM = Circle(FVector2D(-0.63, -33.7), 12, 57);
        D->Regions = {Fairway, GreenRegion};
        return D;
    }

    TSet<FVector2D> EdgeVertices(const OpenGolfTerrainTiles::FTile& Tile, double X)
    {
        TSet<FVector2D> Result;
        for (const auto& T : Tile.Triangles)
            for (int32 I : {T.A, T.B, T.C})
                if (Tile.Points[I].X == X)
                    Result.Add(Tile.Points[I]);
        return Result;
    }
} // namespace TerrainTileTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainTileTest, "UOpenGolf.Course.Terrain.Tiles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTerrainTileTest::RunTest(const FString& Parameters)
{
    namespace Detail = TerrainTileTestDetail;
    UOpenGolfSurfacePreset* Green = nullptr;
    const auto* D = Detail::Course(Green);
    OpenGolfTerrainTiles::FTile West, East;
    FString Error;
    if (!TestTrue(TEXT("West square triangulates"), OpenGolfTerrainTiles::Triangulate(*D, {-1, -1}, West, Error)) ||
        !TestTrue(TEXT("East square triangulates"), OpenGolfTerrainTiles::Triangulate(*D, {0, -1}, East, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("Each triangle has a surface"), West.Surfaces.Num(), West.Triangles.Num());

    const TSet<FVector2D> WestEdge = Detail::EdgeVertices(West, 0), EastEdge = Detail::EdgeVertices(East, 0);
    TestTrue(TEXT("The shared edge has vertices"), WestEdge.Num() > 128);
    TestEqual(TEXT("Both squares place the same vertices along their shared edge"), WestEdge.Num(), EastEdge.Num());
    TestTrue(TEXT("The shared edge vertices match exactly"), WestEdge.Difference(EastEdge).IsEmpty());

    const auto& Outline = D->Regions[1].OutlineM;
    double LongestGreenEdge = 0;
    int32 Crossing = 0, GreenTriangles = 0;
    for (const auto* Tile : {&West, &East})
        for (int32 I = 0; I < Tile->Triangles.Num(); ++I)
        {
            const auto& T = Tile->Triangles[I];
            int32 Inside = 0, Outside = 0;
            for (int32 V : {T.A, T.B, T.C})
            {
                const FVector2D P = Tile->Points[V];
                if (UOpenGolfTerrainDefinition::DistanceToOutline(Outline, P) < 1e-3)
                    continue;
                ++(UOpenGolfTerrainDefinition::Contains(Outline, P) ? Inside : Outside);
            }
            Crossing += Inside > 0 && Outside > 0;
            if (Tile->Surfaces[I] != Green)
                continue;
            ++GreenTriangles;
            for (const auto& [A, B] : {TPair<int32, int32>(T.A, T.B), {T.B, T.C}, {T.C, T.A}})
                LongestGreenEdge = FMath::Max(LongestGreenEdge, FVector2D::Distance(Tile->Points[A], Tile->Points[B]));
        }
    TestEqual(TEXT("No triangle crosses the green's edge"), Crossing, 0);
    TestTrue(TEXT("The green is covered"), GreenTriangles > 1500);
    TestTrue(FString::Printf(TEXT("Green triangles are at most 0.8 m across (longest %.2f m)"), LongestGreenEdge), LongestGreenEdge <= 0.8);
    TestTrue(FString::Printf(TEXT("A square stays within its vertex budget (%d)"), West.Points.Num()), West.Points.Num() < 20000);

    OpenGolfTerrainTiles::FTile Outside;
    TestFalse(TEXT("A square outside the elevation grid is refused"), OpenGolfTerrainTiles::Triangulate(*D, {5, 5}, Outside, Error));
    return true;
}

// A square's folder is named by its content: a build that changes nothing finds every square's meshes where it left them,
// and a moved outline or a new material renames only the squares it reaches.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainTileKeyTest, "UOpenGolf.Course.Terrain.TileKey",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTerrainTileKeyTest::RunTest(const FString& Parameters)
{
    namespace Detail = TerrainTileTestDetail;
    UOpenGolfSurfacePreset* Green = nullptr;
    auto* D = Detail::Course(Green);
    auto* Grey = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"));
    auto* Grid = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/WorldGridMaterial.WorldGridMaterial"));
    if (!TestNotNull(TEXT("The engine's default material loads"), Grey) || !TestNotNull(TEXT("The world grid material loads"), Grid))
        return false;
    D->DefaultSurface->Material = Grey;
    for (FOpenGolfTerrainRegion& Region : D->Regions)
        Region.Surface->Material = Grey;
    auto Key = [&](FIntPoint Tile)
    {
        FString Result, Error;
        if (!UOpenGolfTerrainBuilder::CourseTileKey(*D, Tile, Result, Error))
            AddError(FString::Printf(TEXT("Square %d,%d has no key: %s"), Tile.X, Tile.Y, *Error));
        return Result;
    };
    const FString West = Key({-1, -1}), East = Key({0, -1}), Far = Key({1, 0});
    TestEqual(TEXT("A key has 32 digits, as a generated folder name"), West.Len(), 32);
    TestTrue(TEXT("A key is upper-case hex"), !West.IsEmpty() && Algo::AllOf(West, [](TCHAR C) { return FChar::IsDigit(C) || (C >= 'A' && C <= 'F'); }));
    TestEqual(TEXT("The same square of the same course has the same key"), Key({-1, -1}), West);
    TestNotEqual(TEXT("Two squares have different keys"), West, East);

    TArray<FVector2D>& Ring = D->Regions[1].OutlineM;
    const int32 Point = Ring.IndexOfByPredicate([](const FVector2D& P) { return P.X < -8; });
    if (!TestTrue(TEXT("The green has a point in the west square"), Point != INDEX_NONE))
        return false;
    const FVector2D Before = Ring[Point];
    Ring[Point] += FVector2D(-0.4, 0.3);
    TestNotEqual(TEXT("A moved outline point changes its square's key"), Key({-1, -1}), West);
    TestEqual(TEXT("A square the outline does not reach keeps its key"), Key({1, 0}), Far);
    Ring[Point] = Before;
    TestEqual(TEXT("Moving the point back restores the key"), Key({-1, -1}), West);

    Green->Material = Grid;
    TestNotEqual(TEXT("A new material on a surface changes the key"), Key({-1, -1}), West);
    TestEqual(TEXT("A square without that surface keeps its key"), Key({1, 0}), Far);
    return true;
}

// Outlines that run side by side, as a bunker's lip does along the desert behind it, cross a square's side within SnapM of
// a regular vertex. Moving both crossings there would carry one outline over the other just inside the square.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainTileCloseOutlinesTest, "UOpenGolf.Course.Terrain.TilesCloseOutlines",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTerrainTileCloseOutlinesTest::RunTest(const FString& Parameters)
{
    namespace Detail = TerrainTileTestDetail;
    UOpenGolfSurfacePreset* Unused = nullptr;
    auto* D = Detail::Course(Unused);
    FOpenGolfTerrainRegion Desert, Bunker;
    Desert.Name = TEXT("bare/1");
    Desert.Surface = Detail::Preset(EOpenFairwaySurface::Rough);
    Desert.OutlineM = {{20.274, -0.903}, {20.279, -0.895}, {20.971, 0.026}, {21.251, 0.465}, {21.414, 0.963}, {27, 0.963}, {27, -0.903}};
    Bunker.Name = TEXT("way/1");
    Bunker.Surface = Detail::Preset(EOpenFairwaySurface::Sand);
    Bunker.OutlineM = {{20.262, -0.891}, {20.959, 0.037}, {21.24, 0.477}, {21.399, 0.968}, {15, 0.968}, {15, -0.891}};
    Desert.SpacingM = Bunker.SpacingM = 0.5;
    D->Regions = {Desert, Bunker};

    OpenGolfTerrainTiles::FTile South, North;
    FString Error;
    if (!TestTrue(TEXT("The south square triangulates"), OpenGolfTerrainTiles::Triangulate(*D, {0, -1}, South, Error)) ||
        !TestTrue(TEXT("The north square triangulates"), OpenGolfTerrainTiles::Triangulate(*D, {0, 0}, North, Error)))
    {
        AddError(Error);
        return false;
    }
    auto Edge = [](const OpenGolfTerrainTiles::FTile& Tile)
    {
        TSet<FVector2D> Result;
        for (const FVector2D& P : Tile.Points)
            if (P.Y == 0)
                Result.Add(P);
        return Result;
    };
    const TSet<FVector2D> SouthEdge = Edge(South), NorthEdge = Edge(North);
    TestEqual(TEXT("Both squares place the same vertices along their shared edge"), SouthEdge.Num(), NorthEdge.Num());
    TestTrue(TEXT("The shared edge vertices match exactly"), SouthEdge.Difference(NorthEdge).IsEmpty());
    return true;
}

namespace TerrainTileTestDetail
{
    /** Course ground with a pond whose natural bank (Training's maintained pond) straddles the edge x = 0. */
    UOpenGolfTerrainDefinition* Pond()
    {
        UOpenGolfSurfacePreset* Unused = nullptr;
        auto* D = Course(Unused);
        D->Regions.Reset();
        for (float& Height : D->ElevationM)
            Height = 0.0f;
        FOpenGolfWaterBed Bed;
        Bed.OutlineM = Circle(FVector2D(0, -34), 15, 120);
        Bed.LevelM = -0.16;
        Bed.DepthM = 1.95;
        Bed.BankWidthM = 4.0;
        Bed.bNaturalBank = true;
        Bed.BankSlopeWidthM = 0.17;
        Bed.BankHeightM = 0.16;
        Bed.EdgeHeightMinM = 0.02;
        Bed.EdgeHeightMaxM = 0.07;
        Bed.ShoreMaxWidthM = 0.04;
        Bed.UpdateBounds();
        D->WaterBeds = {Bed};
        return D;
    }

    /** The mesh's height at P: HeightAt at the corners of the triangle holding P, interpolated, as the ground draws it. */
    TOptional<double> MeshHeight(const UOpenGolfTerrainDefinition& D, const OpenGolfTerrainTiles::FTile& Tile, FVector2D P)
    {
        for (const auto& T : Tile.Triangles)
        {
            const FVector2D A = Tile.Points[T.A], B = Tile.Points[T.B], C = Tile.Points[T.C];
            const double Area = FVector2D::CrossProduct(B - A, C - A);
            if (FMath::Abs(Area) < 1e-12)
                continue;
            const double U = FVector2D::CrossProduct(B - P, C - P) / Area, V = FVector2D::CrossProduct(C - P, A - P) / Area;
            const double W = 1.0 - U - V;
            if (U >= -1e-9 && V >= -1e-9 && W >= -1e-9)
                return U * D.HeightAt(A) + V * D.HeightAt(B) + W * D.HeightAt(C);
        }
        return {};
    }
} // namespace TerrainTileTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainTileWaterBankTest, "UOpenGolf.Course.Terrain.TilesWaterBank",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTerrainTileWaterBankTest::RunTest(const FString& Parameters)
{
    namespace Detail = TerrainTileTestDetail;
    const auto* D = Detail::Pond();
    const FOpenGolfWaterBed& Bed = D->WaterBeds[0];
    if (!TestTrue(TEXT("The pond has a natural bank's face"), Bed.CrestReachM() > 0.05))
        return false;
    OpenGolfTerrainTiles::FTile West, East;
    FString Error;
    if (!TestTrue(TEXT("West square triangulates"), OpenGolfTerrainTiles::Triangulate(*D, {-1, -1}, West, Error)) ||
        !TestTrue(TEXT("East square triangulates"), OpenGolfTerrainTiles::Triangulate(*D, {0, -1}, East, Error)))
    {
        AddError(Error);
        return false;
    }

    // The face is sampled as Training's boundary ground samples it: many points across its run, on both squares.
    for (const auto& [Name, Tile] : {TPair<const TCHAR*, const OpenGolfTerrainTiles::FTile*>(TEXT("West"), &West), {TEXT("East"), &East}})
    {
        int32 OnFace = 0;
        for (const FVector2D& P : Tile->Points)
        {
            const double Edge = Bed.SignedDistance(P);
            OnFace += Edge > -Bed.FaceFootInsetM() - 0.01 && Edge < Bed.CrestReachM() + 0.01;
        }
        TestTrue(FString::Printf(TEXT("%s square samples the face (%d points)"), Name, OnFace), OnFace > 2000);
    }

    // The face crosses the seam as finely: both squares put the same vertices on it, a few centimetres apart there.
    const TSet<FVector2D> WestEdge = Detail::EdgeVertices(West, 0), EastEdge = Detail::EdgeVertices(East, 0);
    TestEqual(TEXT("Both squares place the same vertices along their shared edge"), WestEdge.Num(), EastEdge.Num());
    TestTrue(TEXT("The shared edge vertices match exactly"), WestEdge.Difference(EastEdge).IsEmpty());
    int32 SeamFace = 0;
    for (const FVector2D& P : WestEdge)
    {
        const double Edge = Bed.SignedDistance(P);
        SeamFace += Edge > -Bed.FaceFootInsetM() - 0.01 && Edge < Bed.CrestReachM() + 0.01;
    }
    TestTrue(FString::Printf(TEXT("The seam carries the face's rows (%d vertices on it)"), SeamFace), SeamFace >= 8);

    // Across the face, at the seam and in the middle of each square, the mesh draws the carved ground within a centimetre.
    double Worst = 0;
    for (const FVector2D& Across : {FVector2D(0, 1), FVector2D(-1, 0), FVector2D(1, 0)})
    {
        const FVector2D OnEdge = FVector2D(0, -34) + Across * FVector2D(15, 12) * (Across.X == 0 ? FVector2D(0, 1) : FVector2D(1, 0));
        const FVector2D From = Across.X == 0 ? FVector2D(0.0, OnEdge.Y) : OnEdge;
        for (double X = -Bed.FaceFootInsetM(); X <= Bed.CrestReachM(); X += 0.005)
        {
            const FVector2D P = From + Across * X;
            const auto* Tile = P.X < 0 ? &West : &East;
            if (const TOptional<double> Mesh = Detail::MeshHeight(*D, *Tile, P))
                Worst = FMath::Max(Worst, FMath::Abs(*Mesh - D->HeightAt(P)));
        }
    }
    TestTrue(FString::Printf(TEXT("The mesh draws the face within 1 cm (worst %.4f m)"), Worst), Worst < 0.01);

    // The same pond with its turf 2 m over the water, taller than the face: the bank is graded down to the face's top,
    // and the fine ground covers the slope, so the mesh draws a slope rather than a step.
    auto* Tall = Detail::Pond();
    FOpenGolfWaterBed& Graded = Tall->WaterBeds[0];
    Graded.LevelM = -2.0;
    Graded.GradeReachM = Graded.MeasureGradeReach([Tall](FVector2D P) { return Tall->HeightBeforeWaterBeds(P); });
    if (!TestTrue(FString::Printf(TEXT("The tall bank is graded (reach %.2f m)"), Graded.GradeReachM), Graded.ReachM() > Graded.CrestReachM() + 1.5))
        return false;
    OpenGolfTerrainTiles::FTile TallWest, TallEast;
    if (!TestTrue(TEXT("West square triangulates on the tall bank"), OpenGolfTerrainTiles::Triangulate(*Tall, {-1, -1}, TallWest, Error)) ||
        !TestTrue(TEXT("East square triangulates on the tall bank"), OpenGolfTerrainTiles::Triangulate(*Tall, {0, -1}, TallEast, Error)))
    {
        AddError(Error);
        return false;
    }
    int32 OnSlope = 0;
    for (const FVector2D& P : TallWest.Points)
    {
        const double Edge = Graded.SignedDistance(P);
        OnSlope += Edge > Graded.CrestReachM() + 0.2 && Edge < Graded.ReachM() - 0.2;
    }
    TestTrue(FString::Printf(TEXT("The slope is finely sampled (%d points)"), OnSlope), OnSlope > 1000);
    const TSet<FVector2D> TallWestEdge = Detail::EdgeVertices(TallWest, 0), TallEastEdge = Detail::EdgeVertices(TallEast, 0);
    TestTrue(TEXT("The squares still meet exactly"), TallWestEdge.Num() == TallEastEdge.Num() && TallWestEdge.Difference(TallEastEdge).IsEmpty());
    double WorstSlope = 0, Highest = -1e9;
    for (const FVector2D& Across : {FVector2D(0, 1), FVector2D(-1, 0), FVector2D(1, 0)})
    {
        const FVector2D OnEdge = FVector2D(0, -34) + Across * FVector2D(15, 12) * (Across.X == 0 ? FVector2D(0, 1) : FVector2D(1, 0));
        const FVector2D From = Across.X == 0 ? FVector2D(0.0, OnEdge.Y) : OnEdge;
        for (double X = -Graded.FaceFootInsetM(); X <= Graded.ReachM() + 0.5; X += 0.005)
        {
            const FVector2D P = From + Across * X;
            const auto* Tile = P.X < 0 ? &TallWest : &TallEast;
            if (const TOptional<double> Mesh = Detail::MeshHeight(*Tall, *Tile, P))
                WorstSlope = FMath::Max(WorstSlope, FMath::Abs(*Mesh - Tall->HeightAt(P)));
            Highest = FMath::Max(Highest, Tall->HeightAt(P));
        }
    }
    TestTrue(FString::Printf(TEXT("The mesh draws the face and slope within 4 cm (worst %.4f m)"), WorstSlope), WorstSlope < 0.04);
    TestTrue(TEXT("And the slope meets the turf"), FMath::IsNearlyEqual(Highest, 0.0, 1e-9));
    return true;
}
#endif
