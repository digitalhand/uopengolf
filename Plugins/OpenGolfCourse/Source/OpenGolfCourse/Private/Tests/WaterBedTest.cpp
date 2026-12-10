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
    return true;
}
#endif
