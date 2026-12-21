// SPDX-License-Identifier: MIT
// The green grid's layout on its own, without a world: a round green rising to the east with a flat west end and a
// bunker cut into it. Lines lie on the grid through the cup, stay on the green and reach its edge; glows run downhill,
// faster where it is steeper, and keep off flat ground; lines are a height map of the green, red low, yellow halfway
// and green high, and white where it is flat.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "GreenGrid/GreenGridBuild.h"
#include "Misc/AutomationTest.h"

namespace GreenGridBuildTestDetail
{
    constexpr double GreenRadiusCm = 1200;
    const FVector2D BunkerCenter(500, 400);
    constexpr double BunkerRadiusCm = 150;
    /** The green rises this grade to the east of FlatBelowX and is level west of it. */
    constexpr double Grade = 0.02;
    constexpr double FlatBelowX = -300;
    constexpr double GroundZ = 500;

    bool IsGreen(FVector2D At) { return At.Size() <= GreenRadiusCm && FVector2D::Distance(At, BunkerCenter) > BunkerRadiusCm; }
    double Height(FVector2D At) { return GroundZ + Grade * FMath::Max(At.X, FlatBelowX); }

    GreenGrid::FParams Params()
    {
        GreenGrid::FParams Result;
        // Off the grid's own lines on purpose: the grid is anchored on the cup, wherever it is.
        Result.Cup = FVector2D(130, -40);
        Result.Axis = FVector2D(FMath::Cos(UE_DOUBLE_PI / 6), FMath::Sin(UE_DOUBLE_PI / 6));
        return Result;
    }

    GreenGrid::FLayout Build(const GreenGrid::FParams& Params)
    {
        return GreenGrid::Build(Params, [](FVector2D At) { return IsGreen(At); }, [](FVector2D At) { return Height(At); });
    }

    /** Distance along U from the cup to the green's rim. */
    double RimAlong(FVector2D Cup, FVector2D U)
    {
        const double B = FVector2D::DotProduct(Cup, U);
        return -B + FMath::Sqrt(B * B - (Cup.SizeSquared() - GreenRadiusCm * GreenRadiusCm));
    }

    /** The colour as the screen shows it, 0-255 per channel. */
    FColor SRGB(const FLinearColor& Color) { return Color.ToFColor(true); }

    /** Within a step of rounding, channel by channel. */
    bool SameColour(const FLinearColor& A, const FLinearColor& B)
    {
        const FColor X = SRGB(A), Y = SRGB(B);
        return FMath::Abs(X.R - Y.R) <= 1 && FMath::Abs(X.G - Y.G) <= 1 && FMath::Abs(X.B - Y.B) <= 1;
    }

    /** Some channel well short of full: the colour is not white, nor washed towards it. */
    /**
     * Far from white in all channels together: every full height colour is, even the muted blend three quarters of the
     * way from yellow to blue, while a colour paled towards the white of flat ground is not.
     */
    bool HasNoWhite(const FLinearColor& Color)
    {
        const FColor C = SRGB(Color);
        return 3 * 255 - (int32(C.R) + C.G + C.B) > 200;
    }
} // namespace GreenGridBuildTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGreenGridBuildTest, "UOpenGolf.GreenGrid.Build",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGreenGridBuildTest::RunTest(const FString&)
{
    using namespace GreenGridBuildTestDetail;
    using GreenGrid::HeightColor;
    using GreenGrid::GlowSpeed;
    using GreenGridLook::FlatGrade;
    const FLinearColor Low = FLinearColor::FromSRGBColor(GreenGridLook::LowColor);
    const FLinearColor Mid = FLinearColor::FromSRGBColor(GreenGridLook::MidColor);
    const FLinearColor High = FLinearColor::FromSRGBColor(GreenGridLook::HighColor);
    const FLinearColor Flat = FLinearColor::FromSRGBColor(GreenGridLook::FlatColor);

    TestTrue(TEXT("The green's lowest ground is red"), SameColour(HeightColor(0.0, 0.02), Low) && SRGB(Low).R > 2 * SRGB(Low).G);
    TestTrue(TEXT("Halfway up is yellow"), SameColour(HeightColor(0.5, 0.02), Mid));
    TestTrue(TEXT("The highest ground is blue"), SameColour(HeightColor(1.0, 0.02), High)
        && SRGB(High).B > SRGB(High).R && SRGB(High).B > SRGB(High).G);
    const FColor Orange = SRGB(HeightColor(0.25, 0.02));
    TestTrue(TEXT("A quarter of the way up blends red and yellow"), Orange.R >= SRGB(Low).R && Orange.R <= SRGB(Mid).R
        && Orange.G > SRGB(Low).G + 40 && Orange.G < SRGB(Mid).G - 40);
    const FColor YellowBlue = SRGB(HeightColor(0.75, 0.02));
    TestTrue(TEXT("Three quarters up blends yellow and blue"), YellowBlue.R < SRGB(Mid).R - 40 && YellowBlue.R > SRGB(High).R + 40
        && YellowBlue.B > SRGB(Mid).B + 40 && YellowBlue.B < SRGB(High).B - 40);
    TestTrue(TEXT("Heights beyond the range keep its end colours"),
        SameColour(HeightColor(-1.0, 0.02), Low) && SameColour(HeightColor(2.0, 0.02), High));
    bool bFlatWhite = true, bSlopeColoured = true;
    for (const double Height : {0.0, 0.25, 0.5, 0.75, 1.0})
    {
        bFlatWhite &= SameColour(HeightColor(Height, 0.0), Flat) && SameColour(HeightColor(Height, FlatGrade), Flat);
        bSlopeColoured &= HasNoWhite(HeightColor(Height, 0.01)) && SameColour(HeightColor(Height, 0.01), HeightColor(Height, 0.05));
    }
    TestTrue(TEXT("Flat ground is white at any height"), bFlatWhite);
    TestTrue(TEXT("A 1% slope or steeper has its full colour, with no white in it"), bSlopeColoured);
    const FColor Washed = SRGB(HeightColor(0.0, (FlatGrade + GreenGridLook::FullColourGrade) * 0.5));
    TestTrue(TEXT("Nearly flat ground is a paler colour"), Washed.G > SRGB(Low).G + 40 && Washed.G < 255 - 40);

    TestEqual(TEXT("A glow on level ground stands still"), GlowSpeed(GreenGridLook::FlatGrade), 0.0);
    TestTrue(TEXT("A glow on a yellow (level) line barely moves"), GlowSpeed(0.0075) < 2.0);
    TestTrue(TEXT("Steeper edges run faster"),
        GlowSpeed(0.005) < GlowSpeed(0.01) && GlowSpeed(0.01) < GlowSpeed(0.02) && GlowSpeed(0.02) < GlowSpeed(0.03));
    TestTrue(TEXT("A 3% slope runs far faster than a 1% one"), GlowSpeed(0.03) > 10 * GlowSpeed(0.01));
    TestEqual(TEXT("Steep edges run at the top speed"), GlowSpeed(0.1), GreenGridLook::GlowMaxSpeedCm);

    // A glow slides in at its edge's high end and out at its low end.
    using GreenGrid::GlowSpan;
    constexpr double Edge = GreenGridLook::SpacingCm, Length = GreenGridLook::GlowLengthCm;
    TestTrue(TEXT("A glow starts its pass with no length at the edge's high end"), GlowSpan(0.0).Equals(FVector2D(0, 0)));
    TestTrue(TEXT("A glow ends its pass with no length at the edge's low end"), GlowSpan(1.0).Equals(FVector2D(Edge, Edge)));
    const FVector2D Middle = GlowSpan(0.5);
    TestTrue(TEXT("Mid-edge a glow has its whole length"), FMath::IsNearlyEqual(Middle.Y - Middle.X, Length, 1e-9)
        && Middle.X > 0 && Middle.Y < Edge);
    bool bOnEdge = true, bForward = true, bSmooth = true;
    constexpr int32 Steps = 400;
    FVector2D Previous = GlowSpan(0.0);
    for (int32 Step = 1; Step <= Steps; ++Step)
    {
        const FVector2D Span = GlowSpan(double(Step) / Steps);
        bOnEdge &= Span.X >= 0 && Span.X <= Span.Y && Span.Y <= Edge && Span.Y - Span.X <= Length + 1e-9;
        bForward &= Span.X >= Previous.X && Span.Y >= Previous.Y;
        // Each end moves at most one step of the pass, so the glow never jumps or pops.
        bSmooth &= Span.X - Previous.X <= (Edge + Length) / Steps + 1e-9 && Span.Y - Previous.Y <= (Edge + Length) / Steps + 1e-9;
        Previous = Span;
    }
    TestTrue(TEXT("A glow stays on its edge and is never longer than GlowLengthCm"), bOnEdge);
    TestTrue(TEXT("A glow only moves downhill through its pass"), bForward);
    TestTrue(TEXT("A glow grows in and shrinks out without a jump"), bSmooth);

    // A glow seen end-on is lengthened to make up for its foreshortening, within GlowMaxStretch.
    using GreenGrid::GlowStretch;
    const FVector GlowEdge(100, 0, 0);
    TestTrue(TEXT("A glow seen side-on keeps its length"), FMath::IsNearlyEqual(GlowStretch(GlowEdge, FVector(0, 500, -200)), 1.0, 1e-9));
    TestTrue(TEXT("A glow seen at 30 degrees doubles"),
        FMath::IsNearlyEqual(GlowStretch(GlowEdge, FVector(FMath::Cos(UE_DOUBLE_PI / 6), 0, -FMath::Sin(UE_DOUBLE_PI / 6))), 2.0, 1e-9));
    TestTrue(TEXT("A glow seen end-on stretches only to GlowMaxStretch"),
        FMath::IsNearlyEqual(GlowStretch(GlowEdge, FVector(1000, 0, -10)), GreenGridLook::GlowMaxStretch, 1e-9));
    TestTrue(TEXT("Seen from the other end, the same"),
        FMath::IsNearlyEqual(GlowStretch(GlowEdge, FVector(-1000, 0, -10)), GreenGridLook::GlowMaxStretch, 1e-9));

    const GreenGrid::FParams Params = GreenGridBuildTestDetail::Params();
    const FVector2D U = Params.Axis.GetSafeNormal(), V(-U.Y, U.X);
    const GreenGrid::FLayout Layout = Build(Params);
    if (!TestFalse(TEXT("The green has a grid"), Layout.IsEmpty()))
        return false;
    TestFalse(TEXT("A green this size is not capped"), Layout.bCapped);
    TestTrue(TEXT("The grid fills the green"), Layout.Nodes > 300);

    bool bThroughCup = false, bOnGrid = true, bOnGreen = true, bOnGround = true, bWithinRim = true;
    double FarthestAlongCupRow = 0;
    for (const GreenGrid::FStrip& Strip : Layout.Strips)
    {
        const bool bAlongU = Strip.Direction.Equals(U, 1e-9);
        TestTrue(TEXT("Every strip runs along one of the grid's two directions"), bAlongU || Strip.Direction.Equals(V, 1e-9));
        TestEqual(TEXT("Every point has a normal"), Strip.Normals.Num(), Strip.Points.Num());
        TestEqual(TEXT("Every point has a colour"), Strip.Colors.Num(), Strip.Points.Num());
        for (const FVector& Point : Strip.Points)
        {
            const FVector2D At(Point);
            const double Along = FVector2D::DotProduct(At - Params.Cup, U) / Params.SpacingCm;
            const double Across = FVector2D::DotProduct(At - Params.Cup, V) / Params.SpacingCm;
            const double Fixed = bAlongU ? Across : Along;
            bOnGrid &= FMath::IsNearlyEqual(Fixed, FMath::RoundToDouble(Fixed), 1e-6);
            bOnGreen &= IsGreen(At);
            bOnGround &= FMath::IsNearlyEqual(Point.Z, Height(At) + Params.LiftCm, 1e-6);
            bThroughCup |= FVector2D::Distance(At, Params.Cup) < 1.0;
            if (bAlongU && FMath::IsNearlyZero(Across, 1e-6))
            {
                FarthestAlongCupRow = FMath::Max(FarthestAlongCupRow, Along * Params.SpacingCm);
                bWithinRim &= Along * Params.SpacingCm <= RimAlong(Params.Cup, U) + 1e-6;
            }
        }
    }
    TestTrue(TEXT("A line passes through the cup"), bThroughCup);
    TestTrue(TEXT("Every line lies on the 1 m grid through the cup"), bOnGrid);
    TestTrue(TEXT("Every line point is on the green, none in the bunker"), bOnGreen);
    TestTrue(TEXT("Lines lie just above the ground"), bOnGround);
    TestTrue(TEXT("Lines stop at the green's edge"), bWithinRim);
    TestTrue(TEXT("The cup's line reaches the green's edge"), FarthestAlongCupRow >= RimAlong(Params.Cup, U) - 1.0);
    // The rim a little short of a grid point that is off the green: 11.9 squares east of the first cup, where the line
    // ends, and 11.9 west of the second, where it starts. Both still reach it.
    for (const double CupX : {10.0, -10.0})
    {
        GreenGrid::FParams NearPoint = Params;
        NearPoint.Cup = FVector2D(CupX, 0);
        NearPoint.Axis = FVector2D(1, 0);
        double East = 0, West = 0;
        for (const GreenGrid::FStrip& Strip : Build(NearPoint).Strips)
        {
            if (!Strip.Direction.Equals(FVector2D(1, 0), 1e-9))
                continue;
            for (const FVector& Point : Strip.Points)
            {
                if (FMath::IsNearlyZero(Point.Y, 1e-6))
                {
                    East = FMath::Max(East, Point.X);
                    West = FMath::Min(West, Point.X);
                }
            }
        }
        TestTrue(FString::Printf(TEXT("With the cup at x = %.0f, its line reaches the rim at both ends"), CupX),
            East >= GreenRadiusCm - 1.0 && West <= -GreenRadiusCm + 1.0);
    }
    // Colours: a height map from the flat west end, the lowest ground, up to the east rim. Points within a grade step of
    // the slope's foot are left out: their grades mix the two sides.
    const double Foot = GroundZ + Grade * FlatBelowX;
    TestTrue(TEXT("The height range runs from the flat end"), FMath::IsNearlyEqual(Layout.LowCm, Foot, 1e-6));
    TestTrue(TEXT("The height range reaches the east rim"),
        Layout.HighCm > GroundZ + Grade * (GreenRadiusCm - Params.SpacingCm) && Layout.HighCm <= GroundZ + Grade * GreenRadiusCm + 1e-6);
    const double Relief = Layout.HighCm - Layout.LowCm;
    int32 Sloping = 0, Level = 0;
    bool bHeightColours = true, bLevelWhite = true, bLowRed = false, bHighBlue = false;
    TArray<TPair<double, FColor>> ByHeight;
    for (const GreenGrid::FStrip& Strip : Layout.Strips)
    {
        for (int32 Index = 0; Index < Strip.Points.Num(); ++Index)
        {
            const FVector& Point = Strip.Points[Index];
            const FLinearColor& Color = Strip.Colors[Index];
            const double Height01 = (Point.Z - Params.LiftCm - Layout.LowCm) / Relief;
            if (Point.X > FlatBelowX + Params.GradeStepCm)
            {
                ++Sloping;
                bHeightColours &= SameColour(Color, HeightColor(Height01, Grade));
                bLowRed |= Height01 < 0.1 && SRGB(Color).R > 200 && SRGB(Color).G < 100;
                bHighBlue |= Height01 > 0.95 && SRGB(Color).B > SRGB(Color).R + 100 && SRGB(Color).B > SRGB(Color).G;
                ByHeight.Emplace(Point.Z, SRGB(Color));
            }
            else if (Point.X < FlatBelowX - Params.GradeStepCm)
            {
                ++Level;
                bLevelWhite &= SameColour(Color, Flat);
            }
        }
    }
    TestTrue(TEXT("Both the slope and the level end have lines"), Sloping > 0 && Level > 0);
    TestTrue(TEXT("Every line point on the slope has its height's colour"), bHeightColours);
    TestTrue(TEXT("The level end is white"), bLevelWhite);
    TestTrue(TEXT("The foot of the slope is red"), bLowRed);
    TestTrue(TEXT("The top of the slope is blue"), bHighBlue);
    ByHeight.Sort([](const TPair<double, FColor>& A, const TPair<double, FColor>& B) { return A.Key < B.Key; });
    bool bRedToBlue = true;
    for (int32 Index = 1; Index < ByHeight.Num(); ++Index)
    {
        const FColor Lower = ByHeight[Index - 1].Value, Higher = ByHeight[Index].Value;
        // A step of rounding in each channel of each.
        bRedToBlue &= int32(Higher.G) - Higher.R >= int32(Lower.G) - Lower.R - 4;
    }
    TestTrue(TEXT("Climbing the slope, the lines turn from red through yellow to blue"), bRedToBlue);
    GreenGrid::FParams Turned = Params;
    Turned.Axis = FVector2D(0, 1);
    const GreenGrid::FLayout Square = Build(Turned);
    TestTrue(TEXT("Lines laid another way span the same heights"), FMath::IsNearlyEqual(Square.LowCm, Layout.LowCm, 1e-6)
        && FMath::Abs(Square.HighCm - Layout.HighCm) < Grade * Params.SampleCm);

    if (!TestTrue(TEXT("Sloping edges carry glows"), Layout.Flows.Num() > 50))
        return false;
    bool bDownhill = true, bSloping = true, bInRange = true, bOffFlat = true;
    double FastestAlongU = 0, FastestAlongV = 0;
    for (const GreenGrid::FFlow& Flow : Layout.Flows)
    {
        TestEqual(TEXT("A glow's path follows the ground every sample"), Flow.Path.Num(), int32(Params.SpacingCm / Params.SampleCm) + 1);
        const FVector Top = Flow.Path[0], Bottom = Flow.Path.Last();
        bDownhill &= Top.Z > Bottom.Z && Bottom.X < Top.X;
        bSloping &= Flow.Grade >= Params.FlatGrade;
        bInRange &= Flow.SpeedCmPerS == GlowSpeed(Flow.Grade, Params.FlatGrade) && Flow.SpeedCmPerS >= 0
            && Flow.SpeedCmPerS <= GreenGridLook::GlowMaxSpeedCm && Flow.Phase >= 0 && Flow.Phase < 1;
        bOffFlat &= FMath::Max(Top.X, Bottom.X) > FlatBelowX;
        double& Fastest = FMath::Abs(FVector2D::DotProduct(FVector2D(Bottom - Top).GetSafeNormal(), U)) > 0.99 ? FastestAlongU : FastestAlongV;
        Fastest = FMath::Max(Fastest, Flow.SpeedCmPerS);
    }
    TestTrue(TEXT("Every glow runs downhill"), bDownhill);
    TestTrue(TEXT("Only sloping edges carry glows"), bSloping);
    TestTrue(TEXT("Glow speeds follow their edge's grade, and starts are in range"), bInRange);
    TestTrue(TEXT("The flat end has no glows"), bOffFlat);
    // Along U the slope falls 1.73 % an edge, along V 1 %.
    TestTrue(TEXT("Glows on the steeper grid direction run faster"), FastestAlongU > FastestAlongV && FastestAlongV > 0);

    const GreenGrid::FLayout Again = Build(Params);
    bool bSame = Again.Flows.Num() == Layout.Flows.Num();
    for (int32 Index = 0; bSame && Index < Layout.Flows.Num(); ++Index)
        bSame = Again.Flows[Index].Phase == Layout.Flows[Index].Phase && Again.Flows[Index].Path[0] == Layout.Flows[Index].Path[0];
    TestTrue(TEXT("The same green lays out the same glows"), bSame);
    TestNotEqual(TEXT("Crossing edges at one point start apart"), GreenGrid::GlowPhase(FIntPoint(3, -2), 0), GreenGrid::GlowPhase(FIntPoint(3, -2), 1));

    GreenGrid::FParams OffGreen = Params;
    OffGreen.Cup = FVector2D(5000, 0);
    const GreenGrid::FLayout Off = Build(OffGreen);
    TestTrue(TEXT("A cup off the green has no grid"), Off.IsEmpty() && Off.Flows.IsEmpty() && Off.Nodes == 0);

    GreenGrid::FParams Capped = Params;
    Capped.MaxNodes = 50;
    Capped.MaxGlows = 10;
    const GreenGrid::FLayout Small = Build(Capped);
    TestTrue(TEXT("The fill stops at the node cap"), Small.bCapped && Small.Nodes == 50);
    TestEqual(TEXT("The glows stop at their cap"), Small.Flows.Num(), 10);
    return true;
}
#endif
