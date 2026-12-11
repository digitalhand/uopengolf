// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Materials/Material.h"
#include "OpenGolfBoundaryIndex.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTerrainBoundaries.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoundarySurfacesTest, "UOpenGolf.Course.BoundarySurfaces",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoundaryGrassEdgesTest, "UOpenGolf.Course.BoundaryGrassEdges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace BoundarySurfaceTestDetail
{
    UOpenGolfSurfacePreset* Preset(EOpenFairwaySurface Surface)
    {
        auto* Result = NewObject<UOpenGolfSurfacePreset>();
        Result->Surface = Surface;
        Result->Material = UMaterial::GetDefaultMaterial(MD_Surface);
        return Result;
    }

    FOpenGolfBoundaryFace Face(FName Kind, UOpenGolfSurfacePreset* Surface, std::initializer_list<TArray<FVector2D>> Loops)
    {
        FOpenGolfBoundaryFace Result;
        Result.Kind = Kind;
        Result.Surface = Surface;
        for (const TArray<FVector2D>& Loop : Loops)
            Result.Loops.Add({Loop});
        return Result;
    }

    TArray<FVector2D> Box(FVector2D Min, FVector2D Max)
    {
        return {Min, FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y)};
    }

    double Area(const TArray<FVector2D>& Loop)
    {
        double Twice = 0;
        for (int32 I = 0; I < Loop.Num(); ++I)
            Twice += FVector2D::CrossProduct(Loop[I], Loop[(I + 1) % Loop.Num()]);
        return FMath::Abs(Twice) * 0.5;
    }

    UOpenGolfTerrainDefinition* Definition()
    {
        auto* D = NewObject<UOpenGolfTerrainDefinition>();
        D->MinimumM = FVector2D(-20, -16);
        D->MaximumM = FVector2D(20, 16);
        D->DetailMinimumM = FVector2D(-12, -8);
        D->DetailMaximumM = FVector2D(12, 8);
        D->LandscapeSpacingM = 4;
        D->DetailSpacingM = 2;
        D->DefaultSurface = Preset(EOpenFairwaySurface::Rough);
        return D;
    }
}

bool FBoundarySurfacesTest::RunTest(const FString& Parameters)
{
    using namespace BoundarySurfaceTestDetail;
    UOpenGolfTerrainDefinition* D = Definition();
    // A fairway with a round bunker in it, a first cut round the fairway, and rough to the detailed area's border.
    TArray<FVector2D> Bunker;
    for (int32 I = 0; I < 24; ++I)
        Bunker.Add(FVector2D(2, 0) + FVector2D(FMath::Cos(2 * PI * I / 24), FMath::Sin(2 * PI * I / 24)) * 1.5);
    const TArray<FVector2D> Fairway = Box(FVector2D(-6, -3), FVector2D(6, 3)), Cut = Box(FVector2D(-8, -5), FVector2D(8, 5));
    const TArray<FVector2D> Detail = Box(D->DetailMinimumM, D->DetailMaximumM);
    auto* Rough = D->DefaultSurface.Get();
    D->BoundaryFaces = {Face(TEXT("rough"), Rough, {Detail, Cut}), Face(TEXT("first_cut"), Rough, {Cut, Fairway}),
        Face(TEXT("fairway"), Preset(EOpenFairwaySurface::Fairway), {Fairway, Bunker}),
        Face(TEXT("bunker"), Preset(EOpenFairwaySurface::Sand), {Bunker})};
    OpenGolfTerrainBoundaries::FGround Ground;
    FString Error;
    if (!TestTrue(TEXT("Boundary faces triangulate"), OpenGolfTerrainBoundaries::Triangulate(*D, Ground, Error)))
    {
        AddError(Error);
        return false;
    }
    TMap<FName, double> Areas;
    for (int32 I = 0; I < Ground.Triangles.Num(); ++I)
    {
        const auto& T = Ground.Triangles[I];
        Areas.FindOrAdd(D->BoundaryFaces[Ground.Faces[I]].Kind) += Area({Ground.Points[T.A], Ground.Points[T.B], Ground.Points[T.C]});
    }
    // Each kind's triangles add up to its face exactly, so none crosses a boundary and none is missing.
    TestEqual(TEXT("Rough area"), Areas.FindRef(TEXT("rough")), 24.0 * 16 - 16 * 10, 1e-6);
    TestEqual(TEXT("First cut area"), Areas.FindRef(TEXT("first_cut")), 16.0 * 10 - 12 * 6, 1e-6);
    TestEqual(TEXT("Fairway area"), Areas.FindRef(TEXT("fairway")), 12.0 * 6 - Area(Bunker), 1e-6);
    TestEqual(TEXT("Bunker area"), Areas.FindRef(TEXT("bunker")), Area(Bunker), 1e-6);
    // Each kind's ground draws its own cut (turf_field.FIXED_CUTS); sand draws itself.
    for (const auto& [CutKind, CutValue] : TArray<TPair<FName, float>>{{TEXT("rough"), 1.f}, {TEXT("first_cut"), 2.f},
             {TEXT("fairway"), 3.f}, {TEXT("collar"), 4.f}, {TEXT("green"), 5.f}, {TEXT("teebox"), 6.f}, {TEXT("bunker"), 0.f}, {TEXT("bunker_fairway"), 0.f}})
        TestEqual(*FString::Printf(TEXT("%s ground cut"), *CutKind.ToString()), OpenGolfTerrainBoundaries::GroundCut(CutKind), CutValue);
    // Both meshes on a shared edge use its exact points.
    TSet<FVector2D> Points(Ground.Points);
    bool bShared = true;
    for (const FVector2D& Point : Bunker)
        bShared &= Points.Contains(Point);
    TestTrue(TEXT("The bunker's edge points are ground vertices"), bShared);
    // The border keeps the Landscape's 4 m grid.
    int32 Border = 0;
    for (const FVector2D& Point : Ground.Points)
        if (FMath::IsNearlyEqual(Point.Y, D->DetailMinimumM.Y))
        {
            ++Border;
            TestTrue(TEXT("Border vertex on the Landscape grid"), FMath::IsNearlyZero(FMath::Fmod(Point.X - D->MinimumM.X, 4.0), 1e-9));
        }
    TestEqual(TEXT("Border vertices along the south edge"), Border, 7);

    // A pond in the rough with a 15 cm cut at its edge: rows of points draw the cut's face, a fine grid the bank, and
    // the faces still tile the area.
    {
        FOpenGolfWaterBed Pond;
        Pond.OutlineM = Box(FVector2D(-11, -7.5), FVector2D(-9, -5.5));
        Pond.LipWidthM = 0.15;
        Pond.UpdateBounds();
        D->WaterBeds = {Pond};
        OpenGolfTerrainBoundaries::FGround Shored;
        TestTrue(TEXT("Faces with a cut pond triangulate"), OpenGolfTerrainBoundaries::Triangulate(*D, Shored, Error));
        int32 OnCut = 0, OnBank = 0;
        double RoughArea = 0;
        for (const FVector2D& Point : Shored.Points)
        {
            const double Edge = Pond.SignedDistance(Point);
            OnCut += Edge < -0.05 && Edge > -0.2 ? 1 : 0;
            OnBank += Edge > 0.2 && Edge < 1.0 ? 1 : 0;
        }
        for (int32 I = 0; I < Shored.Triangles.Num(); ++I)
            if (D->BoundaryFaces[Shored.Faces[I]].Kind == TEXT("rough"))
            {
                const auto& T = Shored.Triangles[I];
                RoughArea += Area({Shored.Points[T.A], Shored.Points[T.B], Shored.Points[T.C]});
            }
        // Two rows of 8 m at 10 cm, less the corners the outline's grid trims.
        TestTrue(FString::Printf(TEXT("The cut's face has its rows (%d points)"), OnCut), OnCut >= 140);
        TestTrue(FString::Printf(TEXT("The bank outside has its grid (%d points)"), OnBank), OnBank >= 60);
        TestEqual(TEXT("And the rough's area is unchanged"), RoughArea, 24.0 * 16 - 16 * 10, 1e-6);
        D->WaterBeds.Reset();
    }

    // The same pond with a natural bank's face: rows across the face every few centimetres, from its foot inside to its
    // reach outside, so the curve shows.
    {
        FOpenGolfWaterBed Pond;
        Pond.OutlineM = Box(FVector2D(-11, -7.5), FVector2D(-9, -5.5));
        Pond.LevelM = -0.3;
        Pond.bNaturalBank = true;
        Pond.BankSlopeWidthM = 0.3;
        Pond.BankHeightM = 0.3;
        Pond.EdgeHeightMinM = 0.04;
        Pond.EdgeHeightMaxM = 0.12;
        Pond.UpdateBounds();
        D->WaterBeds = {Pond};
        OpenGolfTerrainBoundaries::FGround Faced;
        TestTrue(TEXT("Faces with a natural bank's pond triangulate"), OpenGolfTerrainBoundaries::Triangulate(*D, Faced, Error));
        int32 Outside = 0, Inside = 0;
        double RoughArea = 0;
        for (const FVector2D& Point : Faced.Points)
        {
            const double Edge = Pond.SignedDistance(Point);
            Outside += Edge > 0.02 && Edge < 0.3 ? 1 : 0;
            Inside += Edge < -0.02 && Edge > -0.2 ? 1 : 0;
        }
        for (int32 I = 0; I < Faced.Triangles.Num(); ++I)
            if (D->BoundaryFaces[Faced.Faces[I]].Kind == TEXT("rough"))
            {
                const auto& T = Faced.Triangles[I];
                RoughArea += Area({Faced.Points[T.A], Faced.Points[T.B], Faced.Points[T.C]});
            }
        // Rows 4 cm apart along an 8 m outline at 10 cm: six or more outside its edge and three or more inside.
        TestTrue(FString::Printf(TEXT("The face has its rows outside (%d points)"), Outside), Outside >= 6 * 60);
        TestTrue(FString::Printf(TEXT("And inside (%d points)"), Inside), Inside >= 3 * 50);
        TestEqual(TEXT("And the rough's area is unchanged"), RoughArea, 24.0 * 16 - 16 * 10, 1e-6);
        D->WaterBeds.Reset();
    }

    // A gap between faces is refused, and so are two presets for one kind.
    D->BoundaryFaces.RemoveAt(3);
    TestFalse(TEXT("A gap is refused"), OpenGolfTerrainBoundaries::Triangulate(*D, Ground, Error));
    TestTrue(TEXT("The gap is located"), Error.Contains(TEXT("gap near")));
    D->BoundaryFaces.Add(Face(TEXT("bunker"), Preset(EOpenFairwaySurface::Sand), {Bunker}));
    D->BoundaryFaces[1].Surface = Preset(EOpenFairwaySurface::Rough);
    D->BoundaryFaces.Add(Face(TEXT("first_cut"), Rough, {Box(FVector2D(10, 6), FVector2D(11, 7))}));
    TestFalse(TEXT("Two presets for one kind are refused"), OpenGolfTerrainBoundaries::Triangulate(*D, Ground, Error));
    return true;
}

bool FBoundaryGrassEdgesTest::RunTest(const FString& Parameters)
{
    using namespace BoundarySurfaceTestDetail;
    using OpenGolfTerrainBoundaries::EEdgeMode;
    UOpenGolfTerrainDefinition* D = Definition();
    // An L-shaped first cut (a concave corner at the origin) and a bunker, in rough.
    const TArray<FVector2D> Cut = {{-4, -4}, {4, -4}, {4, 0}, {0, 0}, {0, 4}, {-4, 4}};
    const TArray<FVector2D> Bunker = Box(FVector2D(5, -3), FVector2D(7, -1));
    auto* Rough = D->DefaultSurface.Get();
    D->BoundaryFaces = {Face(TEXT("rough"), Rough, {Box(D->DetailMinimumM, D->DetailMaximumM), Cut, Bunker}),
        Face(TEXT("first_cut"), Rough, {Cut}), Face(TEXT("bunker"), Preset(EOpenFairwaySurface::Sand), {Bunker})};
    const FOpenGolfBoundaryIndex Index(D->BoundaryFaces);
    TArray<float> Data;
    auto Mode = [&Data]() { return FMath::RoundToInt(Data[0]); };
    auto Outside = [&Data](int32 Slot, FVector2D P) { return Data[Slot] * P.X + Data[Slot + 1] * P.Y > Data[Slot + 2]; };

    // A straight edge: one line, the bottom of the L, with the first cut above it.
    if (TestTrue(TEXT("Straight edge tile"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("first_cut"), FVector2D(2, -4.1), 0.25, 0, Data)))
    {
        TestEqual(TEXT("One line"), Mode(), int32(EEdgeMode::Both));
        TestEqual(TEXT("Line normal points out"), FVector2D(Data[1], Data[2]), FVector2D(0, -1));
        TestEqual(TEXT("Line offset"), Data[3], 4.f);
        TestTrue(TEXT("Second line repeats the first"), Data[4] == Data[1] && Data[5] == Data[2] && Data[6] == Data[3]);
        TestTrue(TEXT("A root below the line folds"), Outside(1, FVector2D(2, -4.01)));
        TestFalse(TEXT("A root above the line stands"), Outside(1, FVector2D(2, -3.99)));
    }
    // A convex corner: inside both lines.
    if (TestTrue(TEXT("Convex corner tile"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("first_cut"), FVector2D(4.1, -4.1), 0.25, 0, Data)))
    {
        TestEqual(TEXT("Convex corner keeps blades inside both lines"), Mode(), int32(EEdgeMode::Both));
        TestTrue(TEXT("Past the side folds"), Outside(1, FVector2D(4.05, -3.9)) || Outside(4, FVector2D(4.05, -3.9)));
        TestFalse(TEXT("Inside the corner stands"), Outside(1, FVector2D(3.95, -3.95)) || Outside(4, FVector2D(3.95, -3.95)));
    }
    // A concave corner: inside either line.
    if (TestTrue(TEXT("Concave corner tile"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("first_cut"), FVector2D(0.1, 0.1), 0.25, 0, Data)))
    {
        TestEqual(TEXT("Concave corner keeps blades inside either line"), Mode(), int32(EEdgeMode::Either));
        TestTrue(TEXT("The notch folds"), Outside(1, FVector2D(0.05, 0.05)) && Outside(4, FVector2D(0.05, 0.05)));
        TestFalse(TEXT("Below the notch stands"), Outside(1, FVector2D(0.05, -0.05)) && Outside(4, FVector2D(0.05, -0.05)));
    }
    TestFalse(TEXT("A tile clear of its kind is removed"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("first_cut"), FVector2D(2, -5), 0.25, 0, Data));
    if (TestTrue(TEXT("Deep tile"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("first_cut"), FVector2D(-2, -2), 0.25, 0.9, Data)))
        TestEqual(TEXT("A tile well inside never folds"), Mode(), int32(EEdgeMode::Inside));
    // The rough rises from the first cut's line, but not from the bunker's.
    if (TestTrue(TEXT("Rising tile"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("rough"), FVector2D(2, -4.6), 0.25, 0.9, Data)))
    {
        TestEqual(TEXT("A rising tile has a line"), Mode(), int32(EEdgeMode::Both));
        TestFalse(TEXT("...that folds none of it"), Outside(1, FVector2D(2, -4.4)));
        TestEqual(TEXT("It rises from both copies of the line"), Data[7], 3.f);
    }
    if (TestTrue(TEXT("Tile at the bunker"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("rough"), FVector2D(4.9, -2), 0.25, 0.9, Data)))
    {
        TestEqual(TEXT("Bunker line normal"), FVector2D(Data[1], Data[2]), FVector2D(1, 0));
        TestEqual(TEXT("No rise beside sand"), Data[7], 0.f);
    }
    // The detailed area's border is no line: rough there keeps standing.
    if (TestTrue(TEXT("Border tile"), OpenGolfTerrainBoundaries::TileEdgeData(Index, TEXT("rough"), FVector2D(11.9, 7.9), 0.25, 0.9, Data)))
        TestEqual(TEXT("Rough at the border never folds"), Mode(), int32(EEdgeMode::Inside));
    return true;
}

#endif
