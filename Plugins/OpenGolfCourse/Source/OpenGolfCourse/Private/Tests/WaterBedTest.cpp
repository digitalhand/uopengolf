// SPDX-License-Identifier: MIT
// A lake bed carved into flat terrain: full depth in the middle, the ground untouched at and beyond the water's edge, a
// bank between that falls away from the edge, the same carve in a window of the terrain, and vegetation kept off the water.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "OpenGolfTerrain.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterBedCarveTest, "UOpenGolf.Course.Terrain.WaterBedCarve",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FWaterBedCarveTest::RunTest(const FString&)
{
    auto* Terrain = NewObject<UOpenGolfTerrainDefinition>();
    // Flat at 0, with no tee box to level or keep vegetation off.
    Terrain->LevelTeeHalfSizeM = FVector2D::ZeroVector;
    FOpenGolfWaterBed Bed;
    Bed.OutlineM = {{-10, -10}, {10, -10}, {10, 10}, {-10, 10}};
    Bed.LevelM = -0.08;
    Bed.DepthM = 1.5;
    Bed.BankWidthM = 4.0;
    Bed.UpdateBounds();
    Terrain->WaterBeds = {Bed};
    const double Floor = Bed.LevelM - Bed.DepthM;

    TestEqual(TEXT("Full depth in the middle"), Terrain->HeightAt({0, 0}), Floor, 1e-9);
    TestEqual(TEXT("Full depth from a bank's width in"), Terrain->HeightAt({6, 0}), Floor, 1e-9);
    TestEqual(TEXT("Half way across the bank, three quarters of the drop"), Terrain->HeightAt({8, 0}), Floor * 0.75, 1e-9);
    TestTrue(TEXT("The water deepens at once: over 20 cm deep half a metre in"), Bed.LevelM - Terrain->HeightAt({9.5, 0}) > 0.2);
    TestEqual(TEXT("The ground at the water's edge is the bank's own"), Terrain->HeightAt({10, 0}), 0.0, 1e-9);
    TestEqual(TEXT("Beyond the edge nothing changes"), Terrain->HeightAt({10.5, 3}), 0.0, 1e-9);
    TestEqual(TEXT("Nor far away"), Terrain->HeightAt({300, -200}), 0.0, 1e-9);
    // Never steeper than at the edge, where it falls twice the drop over the bank's width.
    const double Steepest = 2 * -Floor / Bed.BankWidthM;
    bool bDescends = true;
    double Previous = Terrain->HeightAt({10, 0});
    for (double X = 9.9; X >= 5.9; X -= 0.1)
    {
        const double Height = Terrain->HeightAt({X, 0});
        bDescends &= Height <= Previous + 1e-12 && Previous - Height <= Steepest * 0.1 + 1e-9;
        Previous = Height;
    }
    TestTrue(TEXT("The bank falls without steps to the bed"), bDescends);
    TestTrue(TEXT("The bank meets the bed level"), Terrain->NormalAt({0, 0}).Equals(FVector::UpVector, 1e-6));
    TestTrue(TEXT("And the shore level"), Terrain->NormalAt({10.5, 0}).Equals(FVector::UpVector, 1e-6));

    // Ground already deeper than the bed is not raised.
    FOpenGolfWaterBed Shallow = Bed;
    Shallow.LevelM = -5.0;
    Shallow.DepthM = 0.0;
    Shallow.UpdateBounds();
    TestEqual(TEXT("A carve never raises the ground"), Shallow.Carve({0, 0}, -10.0), -10.0, 1e-9);

    // A window of the terrain carries the beds it reaches, and only those.
    const UOpenGolfTerrainDefinition* Near = Terrain->MakeWindow(FBox2D(FVector2D(0, 0), FVector2D(30, 30)), 5);
    const UOpenGolfTerrainDefinition* Far = Terrain->MakeWindow(FBox2D(FVector2D(200, 200), FVector2D(260, 260)), 5);
    TestEqual(TEXT("A window over the water carves the same bed"), Near->HeightAt({8, 2}), Terrain->HeightAt({8, 2}), 1e-9);
    TestEqual(TEXT("A window away from it has none"), Far->WaterBeds.Num(), 0);

    // Vegetation keeps off the water.
    TestEqual(TEXT("Keep out of the middle"), Terrain->KeepOutDistance({0, 0}), -10.0, 1e-9);
    TestEqual(TEXT("And 2 m from the edge outside, it may grow"), Terrain->KeepOutDistance({12, 0}), 2.0, 1e-9);
    TestFalse(TEXT("A bed has no bare shore unless given one"), Bed.HasShore());
    TestEqual(TEXT("Without a shore it is the water's edge"), Terrain->ShoreDistance({12, 0}), Terrain->WaterDistance({12, 0}), 1e-12);
    TestFalse(TEXT("And no shore to bake"), Terrain->ShoreBounds().bIsValid);

    // A cut 15 cm wide with the water 20 cm below the bank: a short steep face of soil, then the bank as before.
    FOpenGolfWaterBed Cut = Bed;
    Cut.LevelM = -0.2;
    Cut.LipWidthM = 0.15;
    Cut.UpdateBounds();
    const double Foot = Cut.LevelM - FOpenGolfWaterBed::LipFootM;
    TestEqual(TEXT("The cut starts at the bank's own height"), Cut.Carve({10, 0}, 0.0), 0.0, 1e-9);
    TestTrue(TEXT("It is steep: down past the waterline within half its width"), Cut.Carve({9.925, 0}, 0.0) < Cut.LevelM);
    TestEqual(TEXT("Its foot is under the water"), Cut.Carve({9.85, 0}, 0.0), Foot, 1e-9);
    TestEqual(TEXT("The bed is as deep as without one"), Cut.Carve({0, 0}, 0.0), Cut.LevelM - Cut.DepthM, 1e-9);
    bool bFalls = true;
    double Last = 0.0;
    for (double X = 10.0; X >= 5.0; X -= 0.01)
    {
        const double Height = Cut.Carve({X, 0}, 0.0);
        bFalls &= Height <= Last + 1e-12;
        Last = Height;
    }
    TestTrue(TEXT("The cut and the bank fall without a step back up"), bFalls);
    TestEqual(TEXT("Ground below the cut's foot is not raised"), Cut.Carve({9.9, 0}, -2.0), -2.0, 1e-9);
    Cut.bNaturalBank = true;
    Cut.LevelM = -0.1;
    Cut.LipWidthM = 0.3;
    TestTrue(TEXT("The rounded crest drops less than a millimetre in its first centimetre"), Cut.Carve({9.99, 0}, 0.0) > -0.001);
    TestEqual(TEXT("Halfway down the natural bank meets the waterline"), Cut.Carve({9.85, 0}, 0.0), Cut.LevelM, 1e-9);
    TestEqual(TEXT("The natural bank reaches the same submerged foot"), Cut.Carve({9.7, 0}, 0.0), Cut.LevelM - FOpenGolfWaterBed::LipFootM, 1e-9);

    // A natural bank's face: the turf rolls over a short lip and the bank falls from it, curving inward (steepest under
    // the lip, easing out to the water), its foot 5 cm under the water. With the turf 30 cm over the water the face runs
    // 30 cm from the waterline to the turf, and the edge stands 4 to 12 cm over the water, wandering along it.
    TestEqual(TEXT("Without a face the crest reaches nowhere outside"), Cut.CrestReachM(), 0.0);
    TestEqual(TEXT("And the ground beyond the edge is untouched"), Cut.Carve({10.5, 3}, 0.0), 0.0, 1e-12);
    FOpenGolfWaterBed Face = Cut;
    Face.LevelM = -0.3;
    Face.BankSlopeWidthM = 0.3;
    Face.BankHeightM = 0.3;
    Face.EdgeHeightMinM = 0.04;
    Face.EdgeHeightMaxM = 0.12;
    Face.UpdateBounds();
    const double K = Face.BankCurvature();
    const double FootDepth = FOpenGolfWaterBed::FaceFootM;
    TestEqual(TEXT("The face runs its width from the waterline to the top of its bank"),
        (FMath::Sqrt(Face.BankHeightM + FootDepth) - FMath::Sqrt(FootDepth)) / FMath::Sqrt(K), 0.3, 1e-9);
    TestTrue(TEXT("It reaches past its run for taller banks, within a metre"), Face.CrestReachM() > 0.3 && Face.CrestReachM() < 1.0);
    TestTrue(TEXT("Its foot lies inside the edge"), Face.FaceFootInsetM() > 0.1 && Face.FaceFootInsetM() < 0.5);
    double Lowest = TNumericLimits<double>::Max(), Highest = -TNumericLimits<double>::Max();
    bool bWithin = true, bDry = true, bInward = true, bRolls = true, bGentleToe = true, bSteepTop = true, bMeets = true;
    for (const double Ground : {0.0, 0.25})
    {
        for (double Along = -9.5; Along <= 9.5; Along += 0.25)
        {
            for (const FVector2D Out : {FVector2D(1, 0), FVector2D(0, 1), FVector2D(-1, 0), FVector2D(0, -1)})
            {
                const FVector2D OnEdge = Out * 10.0 + FVector2D(Out.Y, -Out.X) * Along;
                auto At = [&](double X) { return Face.Carve(OnEdge + Out * X, Ground); };
                const double Edge = At(1e-4) - Face.LevelM;
                Lowest = FMath::Min(Lowest, Edge);
                Highest = FMath::Max(Highest, Edge);
                bWithin &= Edge >= 0.04 - 1e-3 && Edge <= 0.12 + 1e-3;
                bMeets &= At(Ground > 0 ? 0.6 : 0.35) == Ground && At(Face.CrestReachM() + 0.01) == Ground;
                // Up the bank a centimetre at a time from just above its lowest foot: each rise at least the last (curved
                // inward) until the roll, which eases to the turf within 12 cm and never steepens again.
                double LastRise = 0.0, Peak = 0.0;
                int32 RollSteps = 0;
                bool bInRoll = false;
                for (double X = -0.24; X < 0.6; X += 0.01)
                {
                    const double Low = At(X), High = At(X + 0.01), Rise = High - Low;
                    bDry &= X < 0 || Low >= Face.LevelM;
                    if (Low < Face.LevelM && High >= Face.LevelM)
                        bGentleToe &= Rise < FMath::Tan(FMath::DegreesToRadians(35.0)) * 0.01;
                    if (!bInRoll && Rise < LastRise - 1e-9)
                        bInRoll = true;
                    if (bInRoll)
                    {
                        bRolls &= Rise <= LastRise + 1e-9;
                        RollSteps += Rise > 1e-6 ? 1 : 0;
                    }
                    Peak = FMath::Max(Peak, Rise);
                    LastRise = Rise;
                }
                bInward &= bInRoll && RollSteps <= 12;
                bSteepTop &= Peak > FMath::Tan(FMath::DegreesToRadians(50.0)) * 0.01;
            }
        }
    }
    TestTrue(TEXT("The edge stands the face's height over the water"), bWithin);
    TestTrue(TEXT("Somewhere under 8 cm"), Lowest < 0.08);
    TestTrue(TEXT("Somewhere over 10 cm"), Highest > 0.10);
    TestTrue(TEXT("Outside the edge the ground never drops under the water"), bDry);
    TestTrue(TEXT("Curved inward up to a short roll into the turf"), bInward);
    TestTrue(TEXT("The roll only eases into the turf"), bRolls);
    TestTrue(TEXT("Under 35 degrees where it meets the water"), bGentleToe);
    TestTrue(TEXT("Over 50 degrees under the lip"), bSteepTop);
    TestTrue(TEXT("It meets the turf, and leaves it as it is past its reach"), bMeets);
    auto TopOf = [&](double Ground)
    {
        double X = -0.3;
        while (X < 1.0 && Face.Carve({10 + X, 0.3}, Ground) < Ground - 1e-3)
            X += 0.005;
        return X;
    };
    TestTrue(TEXT("A taller bank reaches further out"), TopOf(0.25) > TopOf(0.0) + 0.05);
    TestEqual(TEXT("Ground already below the edge is not raised"), Face.Carve({10.3, 0}, -0.29), -0.29, 1e-12);
    TestEqual(TEXT("Nor ground under the water"), Face.Carve({10.1, 0}, -0.5), -0.5, 1e-12);
    TestEqual(TEXT("Past the foot the bed reaches its depth a bank's width in"), Face.Carve({10 - Face.FaceFootInsetM() - Face.BankWidthM - 0.01, 0}, 0.0),
        Face.LevelM - Face.DepthM, 1e-9);
    TestEqual(TEXT("The bed is as deep as without a face"), Face.Carve({0, 0}, 0.0), Face.LevelM - Face.DepthM, 1e-9);
    TestTrue(TEXT("Past the foot it falls away again: over 30 cm deep a metre in"), Face.LevelM - Face.Carve({9, 0.3}, 0.0) > 0.3);
    bool bDeepens = true;
    for (double X = 9.9; X > 5.0; X -= 0.01)
        bDeepens &= Face.Carve({X, 0.3}, 0.0) <= Face.Carve({X + 0.01, 0.3}, 0.0) + 1e-12;
    TestTrue(TEXT("And deepens all the way to the bed"), bDeepens);
    FOpenGolfWaterBed Plain = Face;
    Plain.bNaturalBank = false;
    TestEqual(TEXT("A face needs a natural bank"), Plain.Carve({10.3, 3}, 0.0), 0.0, 1e-12);
    TestEqual(TEXT("Without one the cut is as it was: three quarters down at half its width"), Plain.Carve({9.85, 0}, 0.0),
        (Plain.LevelM - FOpenGolfWaterBed::LipFootM) * 0.75, 1e-9);

    // The bare shore runs up the face to the turf's roll, as high as the ground stands.
    TestTrue(TEXT("Mid-face is shore"), Face.ShoreDistance({10.08, 0.3}, 0.0) < 0);
    TestTrue(TEXT("Past the lip it is turf"), Face.ShoreDistance({10.4, 0.3}, 0.0) > 0);
    TestTrue(TEXT("A taller bank's shore reaches further"), Face.ShoreDistance({10.3, 0.3}, 0.25) < Face.ShoreDistance({10.3, 0.3}, 0.0));
    TestEqual(TEXT("Where the ground is no higher than the edge it is the water's edge"),
        Face.ShoreDistance({10.2, 0.3}, Face.LevelM + 0.02), Face.SignedDistance({10.2, 0.3}), 1e-9);

    // The turf surrounds a natural bank's water as it does play.
    TestFalse(TEXT("Plain water is not play"), Bed.SurroundedByTurf());
    TestTrue(TEXT("Infinitely far from play without regions"), Terrain->DistanceFromPlay({20, 0}) > 1e6);
    Terrain->WaterBeds = {Face};
    TestTrue(TEXT("A natural bank's water is"), Face.SurroundedByTurf());
    TestTrue(TEXT("Its shore is baked out past its face"), Terrain->ShoreBounds().bIsValid && Terrain->ShoreBounds().Max.X > 10 + Face.CrestReachM() - 1e-9);
    TestEqual(TEXT("The terrain measures its shore on the ground's own height"), Terrain->ShoreDistance({10.08, 0.3}), Face.ShoreDistance({10.08, 0.3}, 0.0), 1e-12);
    TestEqual(TEXT("Play is its outline's distance away"), Terrain->DistanceFromPlay({20, 0}), 10.0, 1e-9);
    TestEqual(TEXT("And 0 inside it"), Terrain->DistanceFromPlay({0, 0}), 0.0, 1e-9);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterShoreTest, "UOpenGolf.Course.Terrain.WaterShore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

// A bare shore 1 to 4 m wide round a pond 20 m square: its width wanders within its limits, the same wherever it is
// asked, grass keeps off it, and the baked field matches the queries.
bool FWaterShoreTest::RunTest(const FString&)
{
    auto* Terrain = NewObject<UOpenGolfTerrainDefinition>();
    Terrain->LevelTeeHalfSizeM = FVector2D::ZeroVector;
    FOpenGolfWaterBed Bed;
    Bed.OutlineM = {{-10, -10}, {10, -10}, {10, 10}, {-10, 10}};
    Bed.ShoreMinWidthM = 1.0;
    Bed.ShoreMaxWidthM = 4.0;
    Bed.UpdateBounds();
    Terrain->WaterBeds = {Bed};
    TestTrue(TEXT("The bed has a shore"), Bed.HasShore());

    double Narrowest = TNumericLimits<double>::Max(), Widest = 0;
    for (double Along = -12; Along <= 12; Along += 0.25)
    {
        for (const FVector2D Point : {FVector2D(Along, 11), FVector2D(11, Along), FVector2D(Along, -11), FVector2D(-11, Along)})
        {
            const double Width = Bed.ShoreWidthAt(Point);
            Narrowest = FMath::Min(Narrowest, Width);
            Widest = FMath::Max(Widest, Width);
        }
    }
    TestTrue(TEXT("Never narrower than its least width"), Narrowest >= 1.0 - 1e-9);
    TestTrue(TEXT("Never wider than its greatest"), Widest <= 4.0 + 1e-9);
    TestTrue(TEXT("Its width wanders along the edge, over at least a metre"), Widest - Narrowest > 1.0);
    TestEqual(TEXT("The same width wherever it is asked"), Bed.ShoreWidthAt({11, 3.3}), Bed.ShoreWidthAt({11, 3.3}), 0.0);

    TestTrue(TEXT("Within a metre of the water it is always shore"), Terrain->ShoreDistance({10.9, 2}) < 0);
    TestTrue(TEXT("In the water too"), Terrain->ShoreDistance({0, 0}) < 0);
    TestTrue(TEXT("Over 4 m from the water it never is"), Terrain->ShoreDistance({14.1, 2}) > 0);
    TestEqual(TEXT("The water's own edge is unmoved"), Terrain->WaterDistance({12, 0}), 2.0, 1e-9);
    TestTrue(TEXT("Grass keeps off the shore"), Terrain->KeepOutDistance({10.9, 2}) < 0);

    const FBox2D Bounds = Terrain->ShoreBounds();
    TestTrue(TEXT("The shore's bounds hold the water and its widest shore"),
        Bounds.bIsValid && Bounds.Min.Equals({-14, -14}, 1e-9) && Bounds.Max.Equals({14, 14}, 1e-9));
    Terrain->WaterBeds[0].LevelM = -0.12;
    const TArray<float> Field = Terrain->ShoreField({-14, -14}, {14, 14}, 28, 28);
    TestEqual(TEXT("Three values per texel"), Field.Num(), 28 * 28 * 3);
    if (Field.Num() == 28 * 28 * 3)
    {
        // Texel (Col 25, Row 14) has its centre at (11.5, 0.5).
        const int32 Index = (14 * 28 + 25) * 3;
        TestEqual(TEXT("The field holds the shore distance"), double(Field[Index]), Terrain->ShoreDistance({11.5, 0.5}), 1e-4);
        TestEqual(TEXT("And the water's"), double(Field[Index + 1]), 1.5, 1e-4);
        TestEqual(TEXT("And the nearest water's level"), double(Field[Index + 2]), -0.12, 1e-6);
    }
    TestEqual(TEXT("No grid, no field"), Terrain->ShoreField({0, 0}, {1, 1}, 0, 4).Num(), 0);
    return true;
}
#endif
