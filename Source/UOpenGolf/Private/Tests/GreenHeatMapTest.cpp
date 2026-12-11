// SPDX-License-Identifier: MIT
// The hole map's heat map of a green on its own, without a world: a round green rising to the east, with a second green
// nearby that it leaves out, and a map whose up is turned from the world's axes. Only the cup's green is filled, in the
// green grid's height colours (red low, yellow halfway, blue high), clear off it with the colours spread outwards so
// the edge fades to clear; row 0 is the map's far end. Then the switch that turns it on within 150 yd of the cup.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "GreenGrid/GreenHeatMap.h"
#include "Misc/AutomationTest.h"

namespace GreenHeatMapTestDetail
{
    constexpr double GreenRadiusCm = 1200;
    /** Another green, 30 m east: within the fill's reach but not joined to the cup's green. */
    const FVector2D OtherCenter(3000, 0);
    constexpr double OtherRadiusCm = 500;
    constexpr double Grade = 0.02;
    constexpr double GroundZ = 500;

    bool IsGreen(FVector2D At) { return At.Size() <= GreenRadiusCm || FVector2D::Distance(At, OtherCenter) <= OtherRadiusCm; }

    GreenHeatMap::FParams Params()
    {
        GreenHeatMap::FParams Result;
        Result.Cup = FVector2D(130, -40);
        Result.Up = FVector2D(FMath::Cos(UE_DOUBLE_PI / 6), FMath::Sin(UE_DOUBLE_PI / 6));
        return Result;
    }

    /** The heat map of the cup's green, rising RiseGrade to the east. */
    GreenHeatMap::FRaster Build(const GreenHeatMap::FParams& Params, double RiseGrade = Grade)
    {
        return GreenHeatMap::Build(Params, [](FVector2D At) { return IsGreen(At); },
            [RiseGrade](FVector2D At) { return GroundZ + RiseGrade * At.X; });
    }

    /** The world XY at the centre of a pixel. */
    FVector2D CentreOf(const GreenHeatMap::FRaster& Raster, int32 X, int32 Y)
    {
        const FVector2D Right(-Raster.Up.Y, Raster.Up.X);
        return Raster.Corner + Right * ((X + 0.5) * Raster.CellCm) - Raster.Up * ((Y + 0.5) * Raster.CellCm);
    }

    /** The row of the pixel at a world XY; -1 off the picture. */
    int32 RowAt(const GreenHeatMap::FRaster& Raster, FVector2D World)
    {
        const FColor* Pixel = Raster.AtWorld(World);
        return Pixel ? int32(Pixel - Raster.Pixels.GetData()) / Raster.Width : -1;
    }

    bool Opaque(const FColor* Pixel) { return Pixel && Pixel->A == 255; }
} // namespace GreenHeatMapTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGreenHeatMapTest, "UOpenGolf.GreenGrid.HeatMap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGreenHeatMapTest::RunTest(const FString&)
{
    using namespace GreenHeatMapTestDetail;
    const GreenHeatMap::FParams P = Params();
    const GreenHeatMap::FRaster Raster = Build(P);
    if (!TestFalse(TEXT("A cup on the green gets a heat map"), Raster.IsEmpty()))
        return false;
    TestEqual(TEXT("A pixel for every cell"), Raster.Pixels.Num(), Raster.Width * Raster.Height);
    const double DiscCells = UE_DOUBLE_PI * GreenRadiusCm * GreenRadiusCm / (P.CellCm * P.CellCm);
    TestTrue(TEXT("The cup's green is filled, about one cell per 25 cm square"), FMath::Abs(Raster.Cells - DiscCells) < DiscCells * 0.03);
    TestFalse(TEXT("A green this size is not capped"), Raster.bCapped);

    bool bOnlyCupGreen = true, bClearBorder = true, bAllColoured = true;
    int32 Opaques = 0;
    for (int32 Y = 0; Y < Raster.Height; ++Y)
    {
        for (int32 X = 0; X < Raster.Width; ++X)
        {
            const FColor& Pixel = Raster.At(X, Y);
            if (Pixel.A == 255)
            {
                ++Opaques;
                bOnlyCupGreen &= CentreOf(Raster, X, Y).Size() <= GreenRadiusCm;
            }
            else if (Pixel.A != 0)
                bClearBorder = false;
            if ((X == 0 || Y == 0 || X == Raster.Width - 1 || Y == Raster.Height - 1) && Pixel.A != 0)
                bClearBorder = false;
            bAllColoured &= FMath::Max3(Pixel.R, Pixel.G, Pixel.B) > 40;
        }
    }
    TestEqual(TEXT("Every filled cell is drawn opaque"), Opaques, Raster.Cells);
    TestTrue(TEXT("Only cells on the cup's green are filled"), bOnlyCupGreen);
    TestTrue(TEXT("Cells are either filled or clear, with a clear cell all round"), bClearBorder);
    TestTrue(TEXT("Clear cells carry a green's colour, so the edge fades to clear rather than black"), bAllColoured);
    TestFalse(TEXT("The other green nearby is left out"), Opaque(Raster.AtWorld(OtherCenter)));
    TestTrue(TEXT("The cup's cell is filled"), Opaque(Raster.AtWorld(P.Cup)));
    TestFalse(TEXT("Just off the green is clear"), Opaque(Raster.AtWorld(FVector2D(0, GreenRadiusCm + 2 * P.CellCm))));

    // Cell centres stand up to a cell inside the rim.
    TestEqual(TEXT("The low end is the green's lowest ground"), Raster.LowCm, GroundZ - Grade * GreenRadiusCm, Grade * 2 * P.CellCm);
    TestEqual(TEXT("The high end is the green's highest ground"), Raster.HighCm, GroundZ + Grade * GreenRadiusCm, Grade * 2 * P.CellCm);
    const FColor* West = Raster.AtWorld(FVector2D(-GreenRadiusCm + 100, 0));
    const FColor* Middle = Raster.AtWorld(FVector2D(0, 0));
    const FColor* East = Raster.AtWorld(FVector2D(GreenRadiusCm - 100, 0));
    TestTrue(TEXT("The low west side is red"), West && West->R > West->G + 40);
    TestTrue(TEXT("Halfway up is yellow"), Middle && Middle->R > 200 && Middle->G > 180 && Middle->B < 120);
    TestTrue(TEXT("The high east side is blue"), East && East->B > East->R + 40 && East->B > East->G);

    TestTrue(TEXT("Row 0 is the map's far end"), RowAt(Raster, P.Cup + P.Up * 800) < RowAt(Raster, P.Cup - P.Up * 800));
    const FVector2D Right(-P.Up.Y, P.Up.X);
    const FColor* Far = Raster.AtWorld(P.Cup + P.Up * 800);
    const FColor* RightSide = Raster.AtWorld(P.Cup + Right * 800);
    TestTrue(TEXT("Columns run left to right across the map"), Far && RightSide
        && (RightSide - Raster.Pixels.GetData()) % Raster.Width > (Far - Raster.Pixels.GetData()) % Raster.Width);

    const GreenHeatMap::FRaster Flat = Build(P, 0.0);
    bool bFlatYellow = !Flat.IsEmpty();
    for (const FColor& Pixel : Flat.Pixels)
        bFlatYellow &= Pixel.A == 0 || (FMath::Abs(Pixel.R - GreenGridLook::MidColor.R) <= 1 && FMath::Abs(Pixel.G - GreenGridLook::MidColor.G) <= 1
            && FMath::Abs(Pixel.B - GreenGridLook::MidColor.B) <= 1);
    TestTrue(TEXT("A level green is coloured as halfway up"), bFlatYellow);

    GreenHeatMap::FParams OffGreen = P;
    OffGreen.Cup = FVector2D(0, GreenRadiusCm + 300);
    const GreenHeatMap::FRaster None = Build(OffGreen);
    TestTrue(TEXT("A cup off the green gets no heat map"), None.IsEmpty() && None.Pixels.IsEmpty());

    // The switch: on as the ball comes to rest within 150 yd, off beyond, the player's choice standing between.
    constexpr double Yard = 91.44;
    const FVector2D Cup(1000, 2000), NextCup(-50000, 8000);
    GreenHeatMap::FAutoSwitch ParThree;
    TestTrue(TEXT("A 120 yd par 3 starts with the heat map on"), ParThree.Update(120 * Yard, Cup, false));
    GreenHeatMap::FAutoSwitch AtTheLine;
    TestTrue(TEXT("150 yd out counts as within"), AtTheLine.Update(150 * Yard, Cup, false));

    GreenHeatMap::FAutoSwitch Hole;
    bool bShown = Hole.Update(400 * Yard, Cup, true);
    TestFalse(TEXT("A 400 yd tee shot starts with it off"), bShown);
    bShown = Hole.Update(200 * Yard, Cup, bShown);
    TestFalse(TEXT("200 yd out it stays off"), bShown);
    bShown = Hole.Update(140 * Yard, Cup, bShown);
    TestTrue(TEXT("Coming to rest 140 yd out turns it on"), bShown);
    bShown = Hole.Update(30 * Yard, Cup, false);
    TestFalse(TEXT("Turned off by the player, it stays off for the next shot within 150 yd"), bShown);
    bShown = Hole.Update(160 * Yard, Cup, bShown);
    TestFalse(TEXT("Beyond 150 yd it is off"), bShown);
    bShown = Hole.Update(170 * Yard, Cup, true);
    TestTrue(TEXT("Turned on by the player beyond 150 yd, it stays on"), bShown);
    bShown = Hole.Update(100 * Yard, Cup, false);
    TestTrue(TEXT("Coming back within 150 yd turns it on"), bShown);
    bShown = Hole.Update(100 * Yard, NextCup, false);
    TestTrue(TEXT("A new green starts from the ball's distance, whatever the player chose on the last"), bShown);
    return true;
}
#endif
