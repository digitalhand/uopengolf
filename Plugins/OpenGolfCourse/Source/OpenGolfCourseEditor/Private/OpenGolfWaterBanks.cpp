// SPDX-License-Identifier: MIT
#include "OpenGolfWaterBanks.h"
#include "OpenGolfOutline.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTerrainBoundaries.h"

using namespace OpenGolfTerrainBoundaries;

bool OpenGolfWaterBanks::NeedsFineGround(const FOpenGolfWaterBed& Bed)
{
    return (Bed.LipWidthM > 0 || Bed.CrestReachM() > 0) && Bed.OutlineM.Num() >= 3;
}

double OpenGolfWaterBanks::OutsideM(const FOpenGolfWaterBed& Bed)
{
    // The fine grid covers a graded bank's slope too, so it is drawn as sloped rather than stepped.
    return FMath::Max(ShoreBandOutsideM, Bed.ReachM());
}

double OpenGolfWaterBanks::RowsInsideM(const FOpenGolfWaterBed& Bed)
{
    return Bed.CrestReachM() > 0 ? Bed.FaceFootInsetM() : Bed.LipWidthM;
}

double OpenGolfWaterBanks::InsideM(const FOpenGolfWaterBed& Bed)
{
    // Past a natural bank's face the fine grid reaches the bed, so the bowl is drawn as deep as it is.
    const double Under = Bed.CrestReachM() > 0 ? FMath::Max(ShoreBandInsideM, Bed.BankWidthM) : ShoreBandInsideM;
    return RowsInsideM(Bed) + Under;
}

FBox2D OpenGolfWaterBanks::Bounds(const FOpenGolfWaterBed& Bed)
{
    return Bed.OutlineM.Num() >= 3 ? FBox2D(Bed.OutlineM).ExpandBy(OutsideM(Bed)) : FBox2D(ForceInit);
}

bool OpenGolfWaterBanks::InBand(const FOpenGolfWaterBed& Bed, FVector2D PointM)
{
    if (Bed.BoundsM.bIsValid && !Bed.BoundsM.ExpandBy(OutsideM(Bed)).IsInsideOrOn(PointM))
        return false;
    const double Edge = Bed.SignedDistance(PointM);
    return Edge <= OutsideM(Bed) && Edge >= -InsideM(Bed);
}

TArray<TArray<FVector2D>> OpenGolfWaterBanks::Rows(const FOpenGolfWaterBed& Bed)
{
    // A natural bank has no first-cut face outlining its crest. Sample the crest and the bends below it, or rows across
    // its whole face, from its foot to its reach, so the curve shows.
    TArray<TArray<FVector2D>> Out;
    const bool bFace = Bed.CrestReachM() > 0;
    const double Inside = RowsInsideM(Bed);
    const int32 Divisions = bFace ? FMath::CeilToInt((Inside + Bed.CrestReachM()) / FaceRowSpacingM) : Bed.bNaturalBank ? 4 : 2;
    for (int32 IRow = Bed.bNaturalBank ? 0 : 1; IRow <= Divisions; ++IRow)
    {
        const double InsetM = bFace ? Inside - (Inside + Bed.CrestReachM()) * IRow / Divisions : Bed.LipWidthM * IRow / Divisions;
        Out.Add(OpenGolfOutline::Offset(Bed.OutlineM, -InsetM));
    }
    return Out;
}

void OpenGolfWaterBanks::ForEachPoint(const FOpenGolfWaterBed& Bed, const FBox2D& AreaM, TFunctionRef<void(FVector2D)> Visit)
{
    if (!NeedsFineGround(Bed) || !Bounds(Bed).Intersect(AreaM))
        return;
    for (const TArray<FVector2D>& Row : Rows(Bed))
        for (int32 I = 0; I < Row.Num(); ++I)
        {
            const FVector2D A = Row[I], B = Row[(I + 1) % Row.Num()];
            const int32 Steps = FMath::Max(1, FMath::CeilToInt((B - A).Size() / ShoreRowSpacingM));
            for (int32 S = 0; S < Steps; ++S)
                if (const FVector2D P = FMath::Lerp(A, B, double(S) / Steps); AreaM.IsInside(P))
                    Visit(P);
        }
    // ...and a fine grid over the bank on either side of the rows.
    const FBox2D Band = Bounds(Bed).Overlap(AreaM);
    const double Inside = RowsInsideM(Bed);
    for (double Y = FMath::FloorToDouble(Band.Min.Y / ShoreGridM) * ShoreGridM + ShoreGridM * 0.5; Y < Band.Max.Y; Y += ShoreGridM)
        for (double X = FMath::FloorToDouble(Band.Min.X / ShoreGridM) * ShoreGridM + ShoreGridM * 0.5; X < Band.Max.X; X += ShoreGridM)
        {
            const FVector2D P(X, Y);
            if (!AreaM.IsInside(P))
                continue;
            const double Edge = Bed.SignedDistance(P);
            // Clear of the cut's rows or the face's, whose points already shape it.
            const bool bOnRows = Edge < Bed.CrestReachM() + ShoreGridM * 0.5 && Edge > -(Inside + ShoreGridM * 0.5);
            if (Edge <= OutsideM(Bed) && Edge >= -InsideM(Bed) && !bOnRows)
                Visit(P);
        }
}
