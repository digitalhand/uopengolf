// SPDX-License-Identifier: MIT
#include "GreenGrid/GreenHeatMap.h"

namespace GreenHeatMapDetail
{
    /** The fill's reach in cells is capped here, which bounds its working grid to about 4 million cells. */
    constexpr int32 MaxReachCells = 1024;
} // namespace GreenHeatMapDetail

const FColor* GreenHeatMap::FRaster::AtWorld(FVector2D World) const
{
    if (Width <= 0 || Height <= 0 || CellCm <= 0)
        return nullptr;
    const FVector2D Right(-Up.Y, Up.X);
    const FVector2D Delta = World - Corner;
    const int32 X = FMath::FloorToInt32((Delta | Right) / CellCm);
    const int32 Y = FMath::FloorToInt32(-(Delta | Up) / CellCm);
    return X >= 0 && X < Width && Y >= 0 && Y < Height ? &Pixels[Y * Width + X] : nullptr;
}

GreenHeatMap::FRaster GreenHeatMap::Build(const FParams& Params, GreenGrid::FIsGreen IsGreen, GreenGrid::FHeight HeightCm)
{
    using namespace GreenHeatMapDetail;
    FRaster Raster;
    const FVector2D Up = Params.Up.IsNearlyZero() ? FVector2D(1, 0) : Params.Up.GetSafeNormal();
    const FVector2D Right(-Up.Y, Up.X);
    Raster.Up = Up;
    Raster.CellCm = Params.CellCm;
    if (Params.CellCm <= 0 || Params.MaxCells < 1 || !IsGreen(Params.Cup))
        return Raster;

    // Cells by their offset from the cup's: X across (along Right), Y along Up. The cup is at the centre of its cell.
    const double Cell = Params.CellCm;
    const int32 Reach = FMath::Clamp(FMath::FloorToInt32(Params.MaxReachCm / Cell), 0, MaxReachCells);
    const int32 Side = 2 * Reach + 1;
    const auto CentreOf = [&](FIntPoint At) { return Params.Cup + Right * (At.X * Cell) + Up * (At.Y * Cell); };
    const auto Index = [Reach, Side](FIntPoint At) { return (At.Y + Reach) * Side + (At.X + Reach); };
    // Every cell the fill has looked at, so none is tested twice.
    TBitArray<> Seen(false, Side * Side);
    TArray<float> Heights;
    Heights.SetNumUninitialized(Side * Side);

    TArray<FIntPoint> Filled;
    Filled.Add(FIntPoint::ZeroValue);
    Seen[Index(FIntPoint::ZeroValue)] = true;
    Heights[Index(FIntPoint::ZeroValue)] = float(HeightCm(Params.Cup));
    FIntPoint Min = FIntPoint::ZeroValue, Max = FIntPoint::ZeroValue;
    const int64 ReachSquared = int64(Reach) * Reach;
    for (int32 Head = 0; Head < Filled.Num(); ++Head)
    {
        for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1)})
        {
            const FIntPoint Next = Filled[Head] + Step;
            if (int64(Next.X) * Next.X + int64(Next.Y) * Next.Y > ReachSquared || Seen[Index(Next)])
                continue;
            Seen[Index(Next)] = true;
            const FVector2D Where = CentreOf(Next);
            if (!IsGreen(Where))
                continue;
            if (Filled.Num() >= Params.MaxCells)
            {
                Raster.bCapped = true;
                continue;
            }
            Heights[Index(Next)] = float(HeightCm(Where));
            Min = Min.ComponentMin(Next);
            Max = Max.ComponentMax(Next);
            Filled.Add(Next);
        }
    }

    Raster.Cells = Filled.Num();
    Raster.LowCm = TNumericLimits<double>::Max();
    Raster.HighCm = TNumericLimits<double>::Lowest();
    for (const FIntPoint& At : Filled)
    {
        Raster.LowCm = FMath::Min(Raster.LowCm, double(Heights[Index(At)]));
        Raster.HighCm = FMath::Max(Raster.HighCm, double(Heights[Index(At)]));
    }

    // The picture: the filled cells with one clear cell all round, row 0 at the far end (the highest Y).
    const int32 Left = Min.X - 1, Top = Max.Y + 1;
    const int32 Width = Max.X - Min.X + 3, Height = Max.Y - Min.Y + 3;
    Raster.Width = Width;
    Raster.Height = Height;
    Raster.Corner = CentreOf(FIntPoint(Left, Top)) - Right * (Cell * 0.5) + Up * (Cell * 0.5);
    Raster.Pixels.SetNumZeroed(Width * Height);
    const double Relief = Raster.HighCm - Raster.LowCm;
    // Pixels that have a colour, green cells first: the clear ones take their nearest green cell's colour below.
    TArray<int32> Coloured;
    Coloured.Reserve(Width * Height);
    TBitArray<> HasColour(false, Width * Height);
    for (const FIntPoint& At : Filled)
    {
        const double Height01 = Relief < GreenGridLook::MinReliefCm ? 0.5 : (Heights[Index(At)] - Raster.LowCm) / Relief;
        // Full colour whatever the grade: the heat map is a height map, with no white for flat ground.
        FColor Color = GreenGrid::HeightColor(Height01, 1.0).ToFColor(true);
        Color.A = 255;
        const int32 Pixel = (Top - At.Y) * Width + (At.X - Left);
        Raster.Pixels[Pixel] = Color;
        HasColour[Pixel] = true;
        Coloured.Add(Pixel);
    }
    // Spreads colour outwards through the clear pixels, so filtering and mips fade the green's edge to clear, not black.
    for (int32 Head = 0; Head < Coloured.Num(); ++Head)
    {
        const int32 Pixel = Coloured[Head];
        const int32 X = Pixel % Width, Y = Pixel / Width;
        for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1)})
        {
            const int32 NX = X + Step.X, NY = Y + Step.Y;
            if (NX < 0 || NX >= Width || NY < 0 || NY >= Height || HasColour[NY * Width + NX])
                continue;
            const int32 Next = NY * Width + NX;
            HasColour[Next] = true;
            Raster.Pixels[Next] = Raster.Pixels[Pixel];
            Raster.Pixels[Next].A = 0;
            Coloured.Add(Next);
        }
    }
    return Raster;
}

bool GreenHeatMap::FAutoSwitch::Update(double DistanceCm, FVector2D Cup, bool bShown)
{
    const bool bNear = DistanceCm <= ShowWithinCm;
    const bool bNewGreen = !LastCup || !LastCup->Equals(Cup, 1.0);
    if (!bNewGreen && bNear == bWasNear)
        return bShown;
    LastCup = Cup;
    bWasNear = bNear;
    return bNear;
}
