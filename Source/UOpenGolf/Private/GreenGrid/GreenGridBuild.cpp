// SPDX-License-Identifier: MIT
#include "GreenGrid/GreenGridBuild.h"

#include "Containers/HashTable.h"

namespace GreenGridBuildDetail
{
    using namespace GreenGrid;

    /** Run ends closer than this (cm) to their neighbouring sample add no point of their own. */
    constexpr double MinSegmentCm = 0.5;

    struct FGround
    {
        FVector Point;
        FVector Normal;
        /** The ground's steepest fall per unit run. */
        double Grade = 0;
    };

    /** The lifted ground point at At, with the ground's normal and grade over GradeStepCm each side. */
    FGround GroundAt(FHeight HeightCm, FVector2D At, const FParams& Params)
    {
        const double Step = Params.GradeStepCm;
        const double GX = (HeightCm(At + FVector2D(Step, 0)) - HeightCm(At - FVector2D(Step, 0))) / (2 * Step);
        const double GY = (HeightCm(At + FVector2D(0, Step)) - HeightCm(At - FVector2D(0, Step))) / (2 * Step);
        return {FVector(At, HeightCm(At) + Params.LiftCm), FVector(-GX, -GY, 1).GetSafeNormal(), FVector2D(GX, GY).Size()};
    }

    /** The point nearest Outside that is still on the green, between Inside (on it) and Outside (off it). */
    FVector2D EdgeBetween(FIsGreen IsGreen, FVector2D Inside, FVector2D Outside)
    {
        for (int32 Step = 0; Step < GreenGridLook::EdgeRefineSteps; ++Step)
        {
            const FVector2D Middle = (Inside + Outside) * 0.5;
            (IsGreen(Middle) ? Inside : Outside) = Middle;
        }
        return Inside;
    }

    /**
     * One line's run of points on the green as a strip, uncoloured until the green's height range is known; Grades gets
     * each point's grade, in order.
     */
    void AddStrip(TArray<FStrip>& Strips, TArray<double>& Grades, TConstArrayView<FVector2D> Run, FVector2D Direction,
        FHeight HeightCm, const FParams& Params)
    {
        if (Run.Num() < 2)
            return;
        FStrip& Strip = Strips.AddDefaulted_GetRef();
        Strip.Direction = Direction;
        Strip.Points.Reserve(Run.Num());
        Strip.Normals.Reserve(Run.Num());
        for (const FVector2D At : Run)
        {
            const FGround Ground = GroundAt(HeightCm, At, Params);
            Strip.Points.Add(Ground.Point);
            Strip.Normals.Add(Ground.Normal);
            Grades.Add(Ground.Grade);
        }
    }

    /** Colours every strip as a height map, from the lowest ground under the lines to the highest. */
    void ColourStrips(FLayout& Layout, TConstArrayView<double> Grades, const FParams& Params)
    {
        if (Layout.Strips.IsEmpty())
            return;
        Layout.LowCm = TNumericLimits<double>::Max();
        Layout.HighCm = TNumericLimits<double>::Lowest();
        for (const FStrip& Strip : Layout.Strips)
        {
            for (const FVector& Point : Strip.Points)
            {
                Layout.LowCm = FMath::Min(Layout.LowCm, Point.Z - Params.LiftCm);
                Layout.HighCm = FMath::Max(Layout.HighCm, Point.Z - Params.LiftCm);
            }
        }
        const double Relief = Layout.HighCm - Layout.LowCm;
        int32 Next = 0;
        for (FStrip& Strip : Layout.Strips)
        {
            Strip.Colors.Reserve(Strip.Points.Num());
            for (const FVector& Point : Strip.Points)
            {
                const double Height01 = Relief < GreenGridLook::MinReliefCm ? 0.5 : (Point.Z - Params.LiftCm - Layout.LowCm) / Relief;
                Strip.Colors.Add(HeightColor(Height01, Grades[Next++], Params.FlatGrade));
            }
        }
    }
} // namespace GreenGridBuildDetail

FLinearColor GreenGrid::HeightColor(double Height01, double Grade, double FlatGrade)
{
    using namespace GreenGridLook;
    // Blended in sRGB, so halfway from red to yellow reads as orange.
    const double Height = FMath::Clamp(Height01, 0.0, 1.0);
    const bool bUpper = Height >= 0.5;
    const FColor From = bUpper ? MidColor : LowColor, To = bUpper ? HighColor : MidColor;
    const double Along = bUpper ? (Height - 0.5) * 2 : Height * 2;
    const double Coloured = FMath::SmoothStep(FlatGrade, FullColourGrade, Grade);
    const auto Channel = [Along, Coloured](uint8 Low, uint8 High, uint8 Flat)
    {
        return uint8(FMath::Clamp(FMath::RoundToInt32(FMath::Lerp(double(Flat), FMath::Lerp(double(Low), double(High), Along), Coloured)), 0, 255));
    };
    return FLinearColor::FromSRGBColor(
        FColor(Channel(From.R, To.R, FlatColor.R), Channel(From.G, To.G, FlatColor.G), Channel(From.B, To.B, FlatColor.B)));
}

double GreenGrid::GlowSpeed(double Grade, double FlatGrade)
{
    using namespace GreenGridLook;
    const double Steepness = FMath::Clamp((Grade - FlatGrade) / FMath::Max(GlowFullSpeedGrade - FlatGrade, UE_SMALL_NUMBER), 0.0, 1.0);
    return GlowMaxSpeedCm * FMath::Pow(Steepness, GlowSpeedCurve);
}

double GreenGrid::GlowPhase(FIntPoint Node, int32 Direction)
{
    const uint32 Hash = MurmurFinalize32(HashCombineFast(GetTypeHash(Node), uint32(Direction + 1) * 0x9E3779B9u));
    return Hash / 4294967296.0;
}

FVector2D GreenGrid::GlowSpan(double Run, double EdgeCm, double LengthCm)
{
    const double Edge = FMath::Max(EdgeCm, 0.0), Length = FMath::Max(LengthCm, 0.0);
    const double Head = FMath::Clamp(Run, 0.0, 1.0) * (Edge + Length);
    return FVector2D(FMath::Clamp(Head - Length, 0.0, Edge), FMath::Clamp(Head, 0.0, Edge));
}

double GreenGrid::GlowStretch(const FVector& Along, const FVector& ToGlow, double MaxStretch)
{
    const double Max = FMath::Max(MaxStretch, 1.0);
    const double Sine = FVector::CrossProduct(Along.GetSafeNormal(), ToGlow.GetSafeNormal()).Size();
    return 1.0 / FMath::Max(Sine, 1.0 / Max);
}

GreenGrid::FLayout GreenGrid::Build(const FParams& Params, FIsGreen IsGreen, FHeight HeightCm)
{
    using namespace GreenGridBuildDetail;
    FLayout Layout;
    if (Params.SpacingCm <= 0 || Params.SampleCm <= 0 || Params.MaxNodes < 1 || !IsGreen(Params.Cup))
        return Layout;
    const FVector2D U = Params.Axis.IsNearlyZero() ? FVector2D(1, 0) : Params.Axis.GetSafeNormal();
    const FVector2D V(-U.Y, U.X);
    const double Spacing = Params.SpacingCm;
    // A grid position in squares from the cup: X along U, Y along V.
    const auto At = [&](double X, double Y) { return Params.Cup + U * (X * Spacing) + V * (Y * Spacing); };
    const double ReachSquares = Params.MaxReachCm / Spacing;

    // The green's grid points that the cup's node reaches through neighbours on the green, with their heights.
    TMap<FIntPoint, double> Heights;
    TSet<FIntPoint> Seen;
    TArray<FIntPoint> Queue;
    Queue.Add(FIntPoint::ZeroValue);
    Seen.Add(FIntPoint::ZeroValue);
    Heights.Add(FIntPoint::ZeroValue, HeightCm(Params.Cup));
    for (int32 Head = 0; Head < Queue.Num(); ++Head)
    {
        for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1)})
        {
            const FIntPoint Next = Queue[Head] + Step;
            bool bSeen = false;
            Seen.Add(Next, &bSeen);
            if (bSeen || FVector2D(Next.X, Next.Y).Size() > ReachSquares)
                continue;
            const FVector2D Where = At(Next.X, Next.Y);
            if (!IsGreen(Where))
                continue;
            if (Heights.Num() >= Params.MaxNodes)
            {
                Layout.bCapped = true;
                continue;
            }
            Heights.Add(Next, HeightCm(Where));
            Queue.Add(Next);
        }
    }
    Layout.Nodes = Heights.Num();

    // Lines: every row (along U) and column (along V) through a filled point, from one square before its first point
    // to one square after its last. A sample counts while it is on the green and within one square of a filled point on
    // its line, so lines stop at the green's edge, found between the last sample on it and the first off it.
    const auto Filled = [&Heights](int32 X, int32 Y) { return Heights.Contains(FIntPoint(X, Y)); };
    TMap<int32, FIntPoint> Rows, Columns;
    for (const TPair<FIntPoint, double>& Node : Heights)
    {
        FIntPoint& Row = Rows.FindOrAdd(Node.Key.Y, FIntPoint(Node.Key.X, Node.Key.X));
        Row = FIntPoint(FMath::Min(Row.X, Node.Key.X), FMath::Max(Row.Y, Node.Key.X));
        FIntPoint& Column = Columns.FindOrAdd(Node.Key.X, FIntPoint(Node.Key.Y, Node.Key.Y));
        Column = FIntPoint(FMath::Min(Column.X, Node.Key.Y), FMath::Max(Column.Y, Node.Key.Y));
    }
    const int32 PerSquare = FMath::Max(1, FMath::RoundToInt32(Spacing / Params.SampleCm));
    TArray<double> Grades;
    const auto AddLine = [&](bool bRow, int32 Fixed, FIntPoint Extent)
    {
        TArray<FVector2D> Run;
        FVector2D Previous = FVector2D::ZeroVector;
        bool bPreviousOff = false;
        const auto Finish = [&]
        {
            AddStrip(Layout.Strips, Grades, Run, bRow ? U : V, HeightCm, Params);
            Run.Reset();
        };
        for (int32 Sample = (Extent.X - 1) * PerSquare; Sample <= (Extent.Y + 1) * PerSquare; ++Sample)
        {
            const double Along = double(Sample) / PerSquare;
            // The points within one square: the two either side of the sample or, on a grid point, it and its two
            // neighbours. A point off the green is never filled, so its neighbour still finds the edge next to it.
            int32 Below = FMath::FloorToInt32(Along), Above = FMath::CeilToInt32(Along);
            if (Below == Above)
            {
                --Below;
                ++Above;
            }
            bool bNear = false;
            for (int32 Point = Below; Point <= Above && !bNear; ++Point)
                bNear = bRow ? Filled(Point, Fixed) : Filled(Fixed, Point);
            const FVector2D Where = bRow ? At(Along, Fixed) : At(Fixed, Along);
            const bool bOn = bNear && IsGreen(Where);
            if (bOn)
            {
                if (Run.IsEmpty() && bPreviousOff)
                {
                    const FVector2D Edge = EdgeBetween(IsGreen, Where, Previous);
                    if (FVector2D::Distance(Edge, Where) > MinSegmentCm)
                        Run.Add(Edge);
                }
                Run.Add(Where);
            }
            else if (!Run.IsEmpty())
            {
                if (bNear)
                {
                    const FVector2D Edge = EdgeBetween(IsGreen, Run.Last(), Where);
                    if (FVector2D::Distance(Edge, Run.Last()) > MinSegmentCm)
                        Run.Add(Edge);
                }
                Finish();
            }
            bPreviousOff = bNear && !bOn;
            Previous = Where;
        }
        Finish();
    };
    for (const TPair<int32, FIntPoint>& Row : Rows)
        AddLine(true, Row.Key, Row.Value);
    for (const TPair<int32, FIntPoint>& Column : Columns)
        AddLine(false, Column.Key, Column.Value);
    ColourStrips(Layout, Grades, Params);

    // Glows: one on every edge between two filled points that is on the green all along and falls at least FlatGrade.
    struct FCandidate
    {
        FFlow Flow;
        double DistanceSquared = 0;
    };
    TArray<FCandidate> Candidates;
    for (const TPair<FIntPoint, double>& Node : Heights)
    {
        for (int32 Direction = 0; Direction < 2; ++Direction)
        {
            const FIntPoint Other = Node.Key + (Direction == 0 ? FIntPoint(1, 0) : FIntPoint(0, 1));
            const double* OtherHeight = Heights.Find(Other);
            if (!OtherHeight)
                continue;
            const double Grade = FMath::Abs(Node.Value - *OtherHeight) / Spacing;
            if (Grade < Params.FlatGrade)
                continue;
            const FVector2D A = At(Node.Key.X, Node.Key.Y), B = At(Other.X, Other.Y);
            const bool bFromA = Node.Value >= *OtherHeight;
            const FVector2D High = bFromA ? A : B, Low = bFromA ? B : A;
            FCandidate Candidate;
            FFlow& Flow = Candidate.Flow;
            Flow.Grade = Grade;
            Flow.SpeedCmPerS = GlowSpeed(Grade, Params.FlatGrade);
            Flow.Phase = GlowPhase(Node.Key, Direction);
            bool bOnGreen = true;
            for (int32 Sample = 0; Sample <= PerSquare && bOnGreen; ++Sample)
            {
                const FVector2D Where = FMath::Lerp(High, Low, double(Sample) / PerSquare);
                bOnGreen = Sample == 0 || Sample == PerSquare || IsGreen(Where);
                Flow.Path.Add(FVector(Where, HeightCm(Where) + Params.LiftCm));
            }
            if (!bOnGreen)
                continue;
            Candidate.DistanceSquared = FVector2D::DistSquared((A + B) * 0.5, Params.Cup);
            Candidates.Add(MoveTemp(Candidate));
        }
    }
    if (Candidates.Num() > Params.MaxGlows)
    {
        Candidates.Sort([](const FCandidate& Left, const FCandidate& Right) { return Left.DistanceSquared < Right.DistanceSquared; });
        Candidates.SetNum(FMath::Max(Params.MaxGlows, 0));
    }
    Layout.Flows.Reserve(Candidates.Num());
    for (FCandidate& Candidate : Candidates)
        Layout.Flows.Add(MoveTemp(Candidate.Flow));
    return Layout;
}
