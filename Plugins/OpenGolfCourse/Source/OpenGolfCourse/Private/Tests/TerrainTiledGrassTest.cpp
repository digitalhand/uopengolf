// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/StaticMesh.h"
#include "OpenGolfPlayDistance.h"
#include "OpenGolfTerrain.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainTiledGrassTest, "UOpenGolf.Course.Terrain.TiledGrass",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainTiledGrassEdgeOverlapTest, "UOpenGolf.Course.Terrain.TiledGrassEdgeOverlap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainGrassFillsMappedRoughTest, "UOpenGolf.Course.Terrain.GrassFillsMappedRough",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainGrassRoughInsideFairwayTest, "UOpenGolf.Course.Terrain.GrassRoughInsideFairway",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace TerrainTiledGrassTestDetail
{
    constexpr double Smallest = 0.25;

    /** A 6 x 4 m elliptical fairway in rough, with the level tee nearby. */
    UOpenGolfTerrainDefinition* MakeDefinition()
    {
        auto* D = NewObject<UOpenGolfTerrainDefinition>();
        D->DefaultSurface = NewObject<UOpenGolfSurfacePreset>();
        D->DetailMinimumM = FVector2D(-20, -20);
        D->DetailMaximumM = FVector2D(20, 20);
        D->LevelTeeCenterM = FVector2D(0, -8);
        D->LevelTeeHalfSizeM = FVector2D(1, 1);
        auto* Fairway = NewObject<UOpenGolfSurfacePreset>();
        Fairway->Surface = EOpenFairwaySurface::Fairway;
        FOpenGolfTerrainRegion Region;
        Region.Surface = Fairway;
        for (int32 I = 0; I < 48; ++I)
            Region.OutlineM.Emplace(6 * FMath::Cos(2 * PI * I / 48), 4 * FMath::Sin(2 * PI * I / 48));
        D->Regions.Add(Region);
        return D;
    }

    UOpenGolfVegetationPreset* MakePreset()
    {
        auto* P = NewObject<UOpenGolfVegetationPreset>();
        P->PlacementPattern = EOpenGolfPlacementPattern::Tiled;
        P->BoundaryClearanceM = 0.3f;
        P->MaximumDistanceFromPlayM = 5;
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

    FIntPoint SmallestCell(FVector2D XY)
    {
        return FIntPoint(FMath::FloorToInt(XY.X / Smallest), FMath::FloorToInt(XY.Y / Smallest));
    }

    /** Smallest-tile cells under every tile's footprint; false when two tiles share a cell. */
    bool CoveredCells(const UOpenGolfVegetationPreset& P, const TArray<FOpenGolfScatterPoint>& Points, TSet<FIntPoint>& OutCovered)
    {
        bool bDisjoint = true;
        for (const auto& Point : Points)
        {
            const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
            const double Half = P.Tiles[Point.Tile].SizeM * 0.5;
            const int32 Cells = FMath::RoundToInt(2 * Half / Smallest);
            const FIntPoint Origin = SmallestCell(Center - FVector2D(Half) + FVector2D(Smallest * 0.5));
            for (int32 Y = 0; Y < Cells; ++Y)
                for (int32 X = 0; X < Cells; ++X)
                {
                    bool bAlready = false;
                    OutCovered.Add(Origin + FIntPoint(X, Y), &bAlready);
                    bDisjoint &= !bAlready;
                }
        }
        return bDisjoint;
    }

    /**
     * Samples near the fairway's outline that tiles should cover: on the rough side up to RoughSideM out, and on the
     * fairway side up to FairwaySideM in, where the blade material trims them. Returns how many samples were missed.
     */
    int32 MissedNearOutline(const UOpenGolfTerrainDefinition& D, const TSet<FIntPoint>& Covered, double RoughSideM, double FairwaySideM, int32& OutSamples)
    {
        int32 Missed = 0;
        OutSamples = 0;
        for (double Y = -4.5; Y <= 4.5; Y += 0.01)
            for (double X = -6.5; X <= 6.5; X += 0.01)
            {
                // The outline follows the 6 x 4 m ellipse to within 2 cm; skip samples far from it before measuring.
                if (FMath::Abs(FMath::Sqrt(X * X / 36 + Y * Y / 16) - 1) > 0.05)
                    continue;
                const FVector2D XY(X, Y);
                const double Edge = UOpenGolfTerrainDefinition::DistanceToOutline(D.Regions[0].OutlineM, XY);
                const bool bRough = D.SurfaceAt(XY)->Surface == EOpenFairwaySurface::Rough;
                if (Edge > (bRough ? RoughSideM : FairwaySideM))
                    continue;
                ++OutSamples;
                Missed += Covered.Contains(SmallestCell(XY)) ? 0 : 1;
            }
        return Missed;
    }
} // namespace TerrainTiledGrassTestDetail

bool FTerrainTiledGrassTest::RunTest(const FString& Parameters)
{
    using namespace TerrainTiledGrassTestDetail;
    UOpenGolfTerrainDefinition* D = MakeDefinition();
    UOpenGolfVegetationPreset* P = MakePreset();
    FString Error;
    TArray<FOpenGolfScatterPoint> First, Again;
    TestTrue(TEXT("Tiled fill succeeds"), D->Scatter(*P, nullptr, FlatGround, First, Error));
    TestTrue(TEXT("The band is filled"), First.Num() > 100);
    D->Scatter(*P, nullptr, FlatGround, Again, Error);
    bool bSame = First.Num() == Again.Num();
    for (int32 I = 0; bSame && I < First.Num(); ++I)
        bSame = First[I].Transform.Equals(Again[I].Transform) && First[I].Seed == Again[I].Seed && First[I].Tile == Again[I].Tile;
    TestTrue(TEXT("The seed reproduces every tile"), bSame);

    // Footprints, as smallest-tile cells: none may repeat, and together they must cover the band.
    TSet<FIntPoint> Covered;
    bool bDisjoint = true, bClear = true, bQuarterTurns = true, bSunk = true, bAllSizes = true, bInBand = true;
    TArray<int32> PerSize = {0, 0, 0};
    for (const auto& Point : First)
    {
        const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
        const double Half = P->Tiles[Point.Tile].SizeM * 0.5;
        ++PerSize[Point.Tile];
        const double Yaw = FMath::Fmod(FMath::Abs(Point.Transform.Rotator().Yaw) + 0.001, 90.0);
        bQuarterTurns &= Yaw < 0.01;
        bSunk &= FMath::IsNearlyEqual(Point.Transform.GetLocation().Z, -2.0, 0.001) && Point.Transform.GetScale3D().Equals(FVector::OneVector);
        bInBand &= D->DistanceFromPlay(Center) <= 5;
        const bool bSmallestTile = Point.Tile == P->Tiles.Num() - 1;
        for (const FVector2D Corner : {FVector2D(-1, -1), FVector2D(1, -1), FVector2D(-1, 1), FVector2D(1, 1)})
        {
            // Larger tiles keep their whole footprint clear; the smallest are judged at their centre.
            const FVector2D Check = bSmallestTile ? Center : Center + Corner * Half;
            bClear &= D->SurfaceAt(Check)->Surface == EOpenFairwaySurface::Rough &&
                      UOpenGolfTerrainDefinition::DistanceToOutline(D->Regions[0].OutlineM, Check) >= 0.3 - 0.0001 &&
                      D->TeeBoxDistance(Check) >= 0.3 - 0.0001;
        }
        const int32 Cells = FMath::RoundToInt(2 * Half / Smallest);
        const FIntPoint Origin = SmallestCell(Center - FVector2D(Half) + FVector2D(Smallest * 0.5));
        for (int32 Y = 0; Y < Cells; ++Y)
            for (int32 X = 0; X < Cells; ++X)
            {
                bool bAlready = false;
                Covered.Add(Origin + FIntPoint(X, Y), &bAlready);
                bDisjoint &= !bAlready;
            }
    }
    for (const int32 Count : PerSize)
        bAllSizes &= Count > 0;
    TestTrue(TEXT("Tiles never overlap"), bDisjoint);
    TestTrue(TEXT("Tiles keep clear of play and the tee"), bClear);
    TestTrue(TEXT("Tiles turn in quarter turns"), bQuarterTurns);
    TestTrue(TEXT("Tiles sit 2 cm into the ground at full size"), bSunk);
    TestTrue(TEXT("Edges use every tile size"), bAllSizes);
    TestTrue(TEXT("Tiles stay in the distance band"), bInBand);
    int32 Samples = 0, Missed = 0;
    for (double Y = -12; Y <= 12; Y += 0.1)
        for (double X = -12; X <= 12; X += 0.1)
        {
            const FVector2D XY(X, Y);
            const double FromPlay = D->DistanceFromPlay(XY);
            // The band is judged at tile centres, so its outer edge is ragged by up to half a tile diagonal.
            if (FromPlay < 0.55 || FromPlay > 4.25 || D->TeeBoxDistance(XY) < 0.55)
                continue;
            ++Samples;
            Missed += Covered.Contains(SmallestCell(XY)) ? 0 : 1;
        }
    TestTrue(TEXT("The band has samples"), Samples > 1000);
    TestTrue(FString::Printf(TEXT("Tiles cover the band (%d of %d samples missed)"), Missed, Samples), Missed <= Samples / 100);

    // Curved ground: a mound in the rough makes smaller tiles where a flat field had whole ones.
    int32 FlatSmall = 0, CurvedSmall = 0;
    for (const auto& Point : First)
        FlatSmall += Point.Tile > 0 && FVector2D::Distance(FVector2D(Point.Transform.GetLocation()) / 100, FVector2D(0, 7)) < 2 ? 1 : 0;
    FOpenGolfTerrainMound Mound;
    Mound.CenterM = FVector2D(0, 7);
    Mound.RadiusM = FVector2D(2, 2);
    Mound.HeightM = 0.8f;
    D->Mounds.Add(Mound);
    TArray<FOpenGolfScatterPoint> Curved;
    D->Scatter(*P, nullptr, FlatGround, Curved, Error);
    for (const auto& Point : Curved)
        CurvedSmall += Point.Tile > 0 && FVector2D::Distance(FVector2D(Point.Transform.GetLocation()) / 100, FVector2D(0, 7)) < 2 ? 1 : 0;
    TestTrue(TEXT("Curved ground halves tiles"), CurvedSmall > FlatSmall);
    D->Mounds.Reset();

    TArray<FOpenGolfScatterPoint> Turned;
    D->Scatter(*P, nullptr, FlatGround, Turned, Error, 30);
    bool bFollowsTerrain = !Turned.IsEmpty();
    for (const auto& Point : Turned)
        bFollowsTerrain &= FMath::Fmod(FMath::Fmod(Point.Transform.Rotator().Yaw - 30, 90.0) + 90.001, 90.0) < 0.01;
    TestTrue(TEXT("The grid turns with the terrain"), bFollowsTerrain);

    {
        // A pond past the fairway with a bare shore 1 to 4 m wide: the grass that grew there keeps off the shore.
        FOpenGolfWaterBed Bed;
        Bed.OutlineM = {{-3, 9}, {3, 9}, {3, 14}, {-3, 14}};
        Bed.ShoreMinWidthM = 1;
        Bed.ShoreMaxWidthM = 4;
        Bed.UpdateBounds();
        int32 OnShoreBefore = 0;
        for (const auto& Point : First)
        {
            const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
            OnShoreBefore += Bed.ShoreDistance(Center, 0.0) < 0 && Bed.SignedDistance(Center) > 0 ? 1 : 0;
        }
        D->WaterBeds = {Bed};
        TArray<FOpenGolfScatterPoint> Shored;
        TestTrue(TEXT("Fill beside a shore succeeds"), D->Scatter(*P, nullptr, FlatGround, Shored, Error));
        bool bOffShore = true;
        int32 NearShore = 0;
        for (const auto& Point : Shored)
        {
            const double Shore = D->ShoreDistance(FVector2D(Point.Transform.GetLocation()) / 100);
            bOffShore &= Shore >= P->BoundaryClearanceM - 1e-6;
            NearShore += Shore < P->BoundaryClearanceM + 0.5 ? 1 : 0;
        }
        TestTrue(TEXT("Without the shore, grass grew where it lies"), OnShoreBefore > 0);
        TestTrue(TEXT("No tile stands on the shore"), bOffShore);
        TestTrue(TEXT("The grass still reaches the shore's edge"), NearShore > 0);
        // A natural bank: the turf surrounds the water as it does play, right up to its crest (no clearance, as the
        // Training rough), and the last blades stand a little longer, as the mower cannot reach them.
        const float Clearance = P->BoundaryClearanceM;
        P->BoundaryClearanceM = 0;
        TArray<FOpenGolfScatterPoint> Hugging;
        TestTrue(TEXT("Fill to a plain shore succeeds"), D->Scatter(*P, nullptr, FlatGround, Hugging, Error));
        D->WaterBeds[0].bNaturalBank = true;
        TArray<FOpenGolfScatterPoint> Natural;
        TestTrue(TEXT("Fill round a natural bank succeeds"), D->Scatter(*P, nullptr, FlatGround, Natural, Error));
        TestTrue(TEXT("The grass's band reaches round the water as round play"), Natural.Num() > Hugging.Num());
        bool bLongAtCrest = false, bFullAway = true, bNeverShort = true, bOffNatural = true;
        for (const auto& Point : Natural)
        {
            const double Shore = Bed.ShoreDistance(FVector2D(Point.Transform.GetLocation()) / 100, 0.0);
            const double Height = Point.Transform.GetScale3D().Z;
            bOffNatural &= Shore >= -1e-6;
            bLongAtCrest |= Shore < 0.3 && Height > 1.05;
            bFullAway &= Shore < 0.3 || FMath::IsNearlyEqual(Height, 1.0);
            bNeverShort &= Height >= 1.0 - 1e-9 && Height <= 1.15 + 1e-9;
        }
        TestTrue(TEXT("No tile stands on a natural bank's shore"), bOffNatural);
        TestTrue(TEXT("Natural bank blades stand longer at the crest"), bLongAtCrest && bFullAway && bNeverShort);
        P->BoundaryClearanceM = Clearance;
        D->WaterBeds.Reset();
    }

    {
        P->RoughEdgeTaperM = 1.2f;
        TArray<FOpenGolfScatterPoint> Tapered;
        TestTrue(TEXT("Tapered fill succeeds"), D->Scatter(*P, nullptr, FlatGround, Tapered, Error));
        bool bKeptPlacement = Tapered.Num() == First.Num();
        bool bCorrectHeights = bKeptPlacement, bNearFairway = false, bNearTee = false, bFullHeight = false;
        for (int32 I = 0; I < FMath::Min(First.Num(), Tapered.Num()); ++I)
        {
            const auto& Before = First[I];
            const auto& After = Tapered[I];
            const FVector2D Center = FVector2D(Before.Transform.GetLocation()) / 100;
            const double FromFairway = D->DistanceFromSurface(Center, EOpenFairwaySurface::Fairway);
            const double FromTee = D->TeeBoxDistance(Center);
            const double Scale = After.Transform.GetScale3D().Z;
            bKeptPlacement &= After.Transform.GetLocation().Equals(Before.Transform.GetLocation()) &&
                After.Transform.GetRotation().Equals(Before.Transform.GetRotation()) &&
                FVector2D(After.Transform.GetScale3D()).Equals(FVector2D(1, 1)) && After.Tile == Before.Tile && After.Seed == Before.Seed;
            const double Distance = FMath::Min(FromFairway, FromTee);
            bCorrectHeights &= Scale >= 0.45 && Scale <= 1.0 && (Distance >= 1.2 ? Scale == 1.0 : Scale < 1.0);
            bNearFairway |= FromFairway < 0.5 && Scale < 0.66;
            bNearTee |= FromTee < 0.5 && Scale < 0.66;
            bFullHeight |= Distance > 1.2 && Scale == 1;
        }
        TestTrue(TEXT("Only tile height changes"), bKeptPlacement);
        TestTrue(TEXT("Fairway and tee edges taper into full-height rough"), bCorrectHeights && bNearFairway && bNearTee && bFullHeight);
        P->RoughEdgeTaperM = -1;
        TestFalse(TEXT("Negative taper is rejected"), D->Scatter(*P, nullptr, FlatGround, Tapered, Error));
        P->RoughEdgeTaperM = 0;
    }

    {
        P->RoughEdgeTaperM = 1.2f;
        P->VisualFairwayCollarWidthM = 2;
        auto* Fringe = NewObject<UOpenGolfSurfacePreset>();
        Fringe->Surface = EOpenFairwaySurface::Fringe;
        FOpenGolfTerrainRegion& Region = D->Regions.AddDefaulted_GetRef();
        Region.Surface = Fringe;
        Region.OutlineM = {{7.2, -2}, {10, -2}, {10, 2}, {7.2, 2}};
        TArray<FOpenGolfScatterPoint> Collared;
        TestTrue(TEXT("Rough placement with a visual collar succeeds"), D->Scatter(*P, nullptr, FlatGround, Collared, Error));
        bool bOutsideCollar = !Collared.IsEmpty(), bApproachHasRough = false, bTaperedAtCollar = false;
        for (const auto& Point : Collared)
        {
            const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
            const double FairwayDistance = D->DistanceFromSurface(Center, EOpenFairwaySurface::Fairway);
            const double FringeDistance = D->DistanceFromSurface(Center, EOpenFairwaySurface::Fringe);
            bOutsideCollar &= FairwayDistance >= 2 || FringeDistance <= 1;
            bApproachHasRough |= Center.X > 6 && Center.X < 7.2 && FMath::Abs(Center.Y) < 1;
            bTaperedAtCollar |= FairwayDistance > 2 && FairwayDistance < 2.6 && FringeDistance > 2 &&
                Point.Transform.GetScale3D().Z >= 0.50 && Point.Transform.GetScale3D().Z < 0.75;
        }
        TestTrue(TEXT("Tall rough stays outside the visual collar"), bOutsideCollar);
        TestTrue(TEXT("The gap next to the green fringe keeps rough blades"), bApproachHasRough);
        TestTrue(TEXT("Rough tapers at the new outer edge"), bTaperedAtCollar);
        TestTrue(TEXT("The visual collar still plays as rough"), D->SurfaceAt(FVector2D(0, 5))->Surface == EOpenFairwaySurface::Rough);
        P->RoughEdgeTaperM = 0;
        P->bFillVisualFairwayCollar = true;
        TArray<FOpenGolfScatterPoint> ShortTiles;
        TestTrue(TEXT("Short collar placement succeeds"), D->Scatter(*P, nullptr, FlatGround, ShortTiles, Error));
        bool bShortGrassFillsCollar = !ShortTiles.IsEmpty();
        for (const auto& Point : ShortTiles)
        {
            const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
            const double FairwayDistance = D->DistanceFromSurface(Center, EOpenFairwaySurface::Fairway);
            const double FringeDistance = D->DistanceFromSurface(Center, EOpenFairwaySurface::Fringe);
            bShortGrassFillsCollar &= FairwayDistance > 0 && FairwayDistance < 2 && FringeDistance > 1 &&
                Point.Transform.GetScale3D().Equals(FVector::OneVector);
        }
        TestTrue(TEXT("Short blades fill the collar and preserve the gap before the fringe"), bShortGrassFillsCollar);
        D->Regions.Pop();
        P->bFillVisualFairwayCollar = false;
        P->VisualFairwayCollarWidthM = 0;
    }

    TArray<FOpenGolfScatterPoint> None;
    D->Scatter(*P, nullptr, [](FVector2D, FVector&, FVector&) { return false; }, None, Error);
    TestTrue(TEXT("Missing ground stays empty"), None.IsEmpty());
    P->Tiles[1].SizeM = 0.4f;
    TestFalse(TEXT("Sizes that do not halve are rejected"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    P->Tiles = {P->Tiles[0]};
    P->Tiles[0].SizeM = 0.05f;
    P->MaximumDistanceFromPlayM = 0;
    TestFalse(TEXT("The tile budget is bounded"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    TestTrue(TEXT("A failure returns no tiles"), None.IsEmpty() && !Error.IsEmpty());
    return true;
}

// Blades whose material trims them along the course field (the rooted mowing fold) need tiles across each outline:
// judged at their centres, the smallest tiles stop on a staircase the material cannot fill (owner screenshots, 2026-12-01).
bool FTerrainTiledGrassEdgeOverlapTest::RunTest(const FString& Parameters)
{
    using namespace TerrainTiledGrassTestDetail;
    constexpr double Overlap = 0.05;
    UOpenGolfTerrainDefinition* D = MakeDefinition();
    UOpenGolfVegetationPreset* P = MakePreset();
    P->BoundaryClearanceM = 0;
    // A green in the rough, which the blade material does not fold on: tiles must never cross onto it.
    auto* Green = NewObject<UOpenGolfSurfacePreset>();
    Green->Surface = EOpenFairwaySurface::Green;
    FOpenGolfTerrainRegion& GreenRegion = D->Regions.AddDefaulted_GetRef();
    GreenRegion.Surface = Green;
    for (int32 I = 0; I < 32; ++I)
        GreenRegion.OutlineM.Emplace(9 + FMath::Cos(2 * PI * I / 32), FMath::Sin(2 * PI * I / 32));
    FString Error;

    TArray<FOpenGolfScatterPoint> Centred, Repeated;
    TestTrue(TEXT("Centre-judged fill succeeds"), D->Scatter(*P, nullptr, FlatGround, Centred, Error));
    TSet<FIntPoint> CentredCells;
    CoveredCells(*P, Centred, CentredCells);
    int32 Samples = 0;
    const int32 CentredMissed = MissedNearOutline(*D, CentredCells, 0.02, 0.0, Samples);
    TestTrue(TEXT("The outline has samples"), Samples > 500);
    TestTrue(FString::Printf(TEXT("Centre-judged tiles leave steps along the outline (%d of %d missed)"), CentredMissed, Samples),
        CentredMissed > Samples / 20);

    P->EdgeOverlapM = static_cast<float>(Overlap);
    P->EdgeOverlapSurfaces = {EOpenFairwaySurface::Fairway};
    TArray<FOpenGolfScatterPoint> Overlapped;
    TestTrue(TEXT("Overlapping fill succeeds"), D->Scatter(*P, nullptr, FlatGround, Overlapped, Error));
    TSet<FIntPoint> OverlappedCells;
    TestTrue(TEXT("Overlapping tiles never share a cell"), CoveredCells(*P, Overlapped, OverlappedCells));
    TestTrue(TEXT("The overlap only adds tiles"), OverlappedCells.Includes(CentredCells) && OverlappedCells.Num() > CentredCells.Num());
    const int32 OverlappedMissed = MissedNearOutline(*D, OverlappedCells, 0.02, Overlap - 0.005, Samples);
    TestEqual(FString::Printf(TEXT("Tiles cover both sides of the outline (%d samples)"), Samples), OverlappedMissed, 0);

    const int32 SmallestTile = P->Tiles.Num() - 1;
    bool bOnlySmallestCross = true, bOnlyListed = true, bNearOutline = true, bQuarterTurns = true;
    for (const auto& Point : Overlapped)
    {
        const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
        bQuarterTurns &= FMath::Fmod(FMath::Abs(Point.Transform.Rotator().Yaw) + 0.001, 90.0) < 0.01;
        const EOpenFairwaySurface Under = D->SurfaceAt(Center)->Surface;
        if (Under == EOpenFairwaySurface::Rough)
            continue;
        bOnlyListed &= Under == EOpenFairwaySurface::Fairway;
        bOnlySmallestCross &= Point.Tile == SmallestTile;
        bNearOutline &= UOpenGolfTerrainDefinition::DistanceToOutline(D->Regions[0].OutlineM, Center) < (Smallest * 0.5 + Overlap) * UE_SQRT_2;
    }
    TestTrue(TEXT("Only the smallest tiles cross the outline"), bOnlySmallestCross);
    TestTrue(TEXT("Tiles cross only onto the listed surfaces, never the green"), bOnlyListed);
    TestTrue(TEXT("Crossing tiles stay within their grown half diagonal of the outline"), bNearOutline);
    TestTrue(TEXT("Crossing tiles keep quarter turns"), bQuarterTurns);

    P->EdgeOverlapM = 0;
    D->Scatter(*P, nullptr, FlatGround, Repeated, Error);
    bool bSame = Repeated.Num() == Centred.Num();
    for (int32 I = 0; bSame && I < Centred.Num(); ++I)
        bSame = Centred[I].Transform.Equals(Repeated[I].Transform) && Centred[I].Seed == Repeated[I].Seed && Centred[I].Tile == Repeated[I].Tile;
    TestTrue(TEXT("No overlap keeps the centre test, tile for tile"), bSame);

    TArray<FOpenGolfScatterPoint> None;
    P->EdgeOverlapM = -0.01f;
    TestFalse(TEXT("A negative overlap is rejected"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    P->EdgeOverlapM = 0.3f;
    TestFalse(TEXT("An overlap past a quarter metre is rejected"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    P->EdgeOverlapM = static_cast<float>(Overlap);
    P->EdgeOverlapSurfaces.Reset();
    TestFalse(TEXT("An overlap with no surfaces to cross onto is rejected"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    P->EdgeOverlapSurfaces = {EOpenFairwaySurface::Rough};
    TestFalse(TEXT("An overlap onto the preset's own surface is rejected"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    P->EdgeOverlapSurfaces = {EOpenFairwaySurface::Fairway};
    P->BoundaryClearanceM = 0.1f;
    TestFalse(TEXT("An overlap with a boundary clearance is rejected"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    P->BoundaryClearanceM = 0;
    P->PlacementPattern = EOpenGolfPlacementPattern::RandomSeparated;
    P->MinimumSeparationM = 0.5f;
    P->EdgeOverlapM = 0;
    TestTrue(TEXT("Scattered placement without an overlap succeeds"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    P->EdgeOverlapM = static_cast<float>(Overlap);
    TestFalse(TEXT("An overlap on scattered placement is rejected"), D->Scatter(*P, nullptr, FlatGround, None, Error));
    return true;
}

// A mapped rough is its hole's grass: the rough's band of blades, 5 m here, reaches all through it (bFillPlayBand),
// and stops at the band everywhere else.
bool FTerrainGrassFillsMappedRoughTest::RunTest(const FString& Parameters)
{
    using namespace TerrainTiledGrassTestDetail;
    UOpenGolfTerrainDefinition* D = MakeDefinition();
    UOpenGolfVegetationPreset* P = MakePreset();
    auto* Mapped = NewObject<UOpenGolfSurfacePreset>();
    Mapped->Surface = EOpenFairwaySurface::Rough;
    FOpenGolfTerrainRegion Rough;
    Rough.Surface = Mapped;
    Rough.OutlineM = {{-8, -6}, {18, -6}, {18, 6}, {-8, 6}};  // Holds the fairway and reaches 12 m past it.
    D->Regions.Insert(Rough, 0);  // Drawn first, so the fairway nests in it.
    FString Error;
    auto Beyond = [&](const TArray<FOpenGolfScatterPoint>& Points, double& OutFarthest)
    {
        int32 Count = 0;
        OutFarthest = 0;
        for (const auto& Point : Points)
        {
            const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
            const double FromPlay = D->DistanceFromPlay(Center);
            Count += FromPlay > 5.5 ? 1 : 0;
            if (D->PlayBandFill(Center) < -1e-6)
                OutFarthest = FMath::Max(OutFarthest, FromPlay);
        }
        return Count;
    };

    TArray<FOpenGolfScatterPoint> Banded, Filled, FirstCut, Tufts;
    double OutsideFarthest = 0;
    TestTrue(TEXT("Fill without the flag succeeds"), D->Scatter(*P, nullptr, FlatGround, Banded, Error));
    TestEqual(TEXT("Without bFillPlayBand the band stops at 5 m"), Beyond(Banded, OutsideFarthest), 0);
    TestTrue(TEXT("Without the flag there is no fill to measure"), D->PlayBandFill(FVector2D(15, 0)) == TNumericLimits<double>::Lowest());

    Mapped->bFillPlayBand = true;
    TestEqual(TEXT("The fill is the distance to the rough's edge inside it"), D->PlayBandFill(FVector2D(15, 0)), 3.0, 1e-9);
    TestEqual(TEXT("...and minus the distance outside it"), D->PlayBandFill(FVector2D(20, 0)), -2.0, 1e-9);
    TestTrue(TEXT("Fill with a mapped rough succeeds"), D->Scatter(*P, nullptr, FlatGround, Filled, Error));
    TestTrue(TEXT("Blades grow past the band inside the mapped rough"), Beyond(Filled, OutsideFarthest) > 50);
    TestTrue(FString::Printf(TEXT("Outside it the band still stops at 5 m (farthest %.2f m)"), OutsideFarthest), OutsideFarthest <= 5.0 + 1e-6);
    TSet<FIntPoint> Covered;
    CoveredCells(*P, Filled, Covered);
    int32 Samples = 0, Missed = 0;
    for (double Y = -5.3; Y <= 5.3; Y += 0.1)
        for (double X = 11.5; X <= 17.3; X += 0.1)
        {
            ++Samples;
            Missed += Covered.Contains(SmallestCell(FVector2D(X, Y))) ? 0 : 1;
        }
    TestTrue(FString::Printf(TEXT("Tiles cover the mapped rough past the band (%d of %d samples missed)"), Missed, Samples), Missed <= Samples / 100);

    // The first cut measures its band from the fairway alone: a mapped rough does not spread it.
    P->bUseDistanceSurface = true;
    P->DistanceSurface = EOpenFairwaySurface::Fairway;
    TestTrue(TEXT("A fairway-measured band succeeds"), D->Scatter(*P, nullptr, FlatGround, FirstCut, Error));
    bool bFromFairway = !FirstCut.IsEmpty();
    for (const auto& Point : FirstCut)
        bFromFairway &= D->DistanceFromSurface(FVector2D(Point.Transform.GetLocation()) / 100, EOpenFairwaySurface::Fairway) <= 5.0 + 1e-6;
    TestTrue(TEXT("A band measured from one surface ignores the mapped rough"), bFromFairway);

    // Scattered tufts take the same band.
    P->bUseDistanceSurface = false;
    P->PlacementPattern = EOpenGolfPlacementPattern::RandomSeparated;
    P->MinimumSeparationM = 0.8f;
    P->SpacingM = 0.8f;
    TestTrue(TEXT("Scattered tufts succeed"), D->Scatter(*P, nullptr, FlatGround, Tufts, Error));
    TestTrue(TEXT("Tufts grow past the band inside the mapped rough"), Beyond(Tufts, OutsideFarthest) > 20);
    TestTrue(FString::Printf(TEXT("Tufts outside it stay in the band (farthest %.2f m)"), OutsideFarthest), OutsideFarthest <= 5.0 + 1e-6);
    return true;
}

// Rough drawn over a fairway, as round the Training range's tee, is rough: distances from the fairway are measured from
// the rough's edge, so the first cut lines that edge instead of filling the rough.
bool FTerrainGrassRoughInsideFairwayTest::RunTest(const FString& Parameters)
{
    using namespace TerrainTiledGrassTestDetail;
    UOpenGolfTerrainDefinition* D = MakeDefinition();
    D->LevelTeeHalfSizeM = FVector2D::ZeroVector;
    UOpenGolfSurfacePreset* Fairway = D->Regions[0].Surface;
    auto Box = [](UOpenGolfSurfacePreset* Surface, double X, double Y)
    {
        FOpenGolfTerrainRegion Region;
        Region.Surface = Surface;
        Region.OutlineM = {{-X, -Y}, {X, -Y}, {X, Y}, {-X, Y}};
        return Region;
    };
    auto* Rough = NewObject<UOpenGolfSurfacePreset>();
    Rough->Surface = EOpenFairwaySurface::Rough;
    // A tee 6 x 4 m, standing in rough 20 x 16 m, on a fairway 36 x 30 m.
    D->Regions = {Box(Fairway, 18, 15), Box(Rough, 10, 8), Box(Fairway, 3, 2)};

    auto Near = [this, D](const TCHAR* What, FVector2D PointM, double Expected)
    {
        TestEqual(What, D->DistanceFromSurface(PointM, EOpenFairwaySurface::Fairway), Expected, 1e-6);
        TestEqual(FString(What) + TEXT(", from any play"), D->DistanceFromPlay(PointM), Expected, 1e-6);
        const FOpenGolfPlayDistance Fast(*D, FBox2D(PointM, PointM), 30);
        TestEqual(FString(What) + TEXT(", by the capped measure"), Fast.At(PointM), Expected, 1e-6);
    };
    Near(TEXT("The fairway is on itself"), FVector2D(14, 0), 0);
    Near(TEXT("The tee is on itself"), FVector2D(1, 1), 0);
    Near(TEXT("Rough near the fairway is its distance from the rough's edge"), FVector2D(9, 0), 1);
    Near(TEXT("Rough near the tee is its distance from the tee"), FVector2D(4.5, 0), 1.5);
    Near(TEXT("Outside the fairway the rough inside it changes nothing"), FVector2D(20, 0), 2);

    UOpenGolfVegetationPreset* FirstCut = MakePreset();
    FirstCut->bUseDistanceSurface = true;
    FirstCut->DistanceSurface = EOpenFairwaySurface::Fairway;
    FirstCut->MaximumDistanceFromPlayM = 1;
    TArray<FOpenGolfScatterPoint> Points;
    FString Error;
    TestTrue(TEXT("A first cut is placed"), D->Scatter(*FirstCut, nullptr, FlatGround, Points, Error));
    int32 Lining = 0, Beyond = 0;
    for (const auto& Point : Points)
    {
        const FVector2D Center = FVector2D(Point.Transform.GetLocation()) / 100;
        const double FromEdge = FMath::Min(10 - FMath::Abs(Center.X), 8 - FMath::Abs(Center.Y));
        const double FromTee = FMath::Max(FMath::Abs(Center.X) - 3, FMath::Abs(Center.Y) - 2);
        if (FromEdge > 0 && FromTee > 0)
            (FMath::Min(FromEdge, FromTee) > 1.5 ? Beyond : Lining)++;
    }
    TestTrue(FString::Printf(TEXT("It lines the rough's edges (%d tiles)"), Lining), Lining > 40);
    TestEqual(TEXT("It does not fill the rough"), Beyond, 0);
    return true;
}
#endif
