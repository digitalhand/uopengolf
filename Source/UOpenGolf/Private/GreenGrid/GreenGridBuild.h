// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "GreenGrid/GreenGridLook.h"

/**
 * The green grid's layout, apart from any world: square lines over one green with a line through the cup, coloured as a
 * height map of the green (HeightColor), and a glow on every sloping edge that runs from its high end to its low end. Pure
 * and thread-safe; the ground comes from the two callbacks, so it runs on a worker and in tests alike. All positions are
 * world cm.
 */
namespace GreenGrid
{
    struct FParams
    {
        /** The grid's anchor: a line of each direction passes through it. */
        FVector2D Cup = FVector2D::ZeroVector;
        /** One line direction (the other is square to it); any length, the zero vector meaning +X. */
        FVector2D Axis = FVector2D(1, 0);
        double SpacingCm = GreenGridLook::SpacingCm;
        double SampleCm = GreenGridLook::SampleCm;
        double GradeStepCm = GreenGridLook::GradeStepCm;
        double LiftCm = GreenGridLook::LiftCm;
        double MaxReachCm = GreenGridLook::MaxReachCm;
        int32 MaxNodes = GreenGridLook::MaxNodes;
        int32 MaxGlows = GreenGridLook::MaxGlows;
        double FlatGrade = GreenGridLook::FlatGrade;
    };

    /** A stretch of one grid line on the green: ground points every SampleCm with their normals and colours. */
    struct FStrip
    {
        TArray<FVector> Points;
        TArray<FVector> Normals;
        /** HeightColor at each point, for the green's height range. */
        TArray<FLinearColor> Colors;
        /** Along the line, unit, in XY. */
        FVector2D Direction = FVector2D(1, 0);
    };

    /** One grid edge's glow: it runs along Path, from the edge's high end to its low end, and starts again at the top. */
    struct FFlow
    {
        TArray<FVector> Path;
        /** Fall over the edge's length: positive, at least FParams::FlatGrade. */
        double Grade = 0;
        /** GlowSpeed of Grade: steeper edges run faster, near-level ones barely move. */
        double SpeedCmPerS = 0;
        /** Where in its run the glow starts, 0 to 1. */
        double Phase = 0;
    };

    struct FLayout
    {
        TArray<FStrip> Strips;
        TArray<FFlow> Flows;
        /** Grid points on the green that the cup's node reaches. */
        int32 Nodes = 0;
        /** The fill stopped at FParams::MaxNodes. */
        bool bCapped = false;
        /** The lowest and highest ground (cm, without the lift) under the lines: the ends of the height colours. */
        double LowCm = 0, HighCm = 0;
        bool IsEmpty() const { return Strips.IsEmpty(); }
    };

    /** True where the ground is the putting green. */
    using FIsGreen = TFunctionRef<bool(FVector2D)>;
    /** The ground's world height (cm) at a world XY. */
    using FHeight = TFunctionRef<double(FVector2D)>;

    /**
     * A line's colour where the ground stands Height01 of the way up the green's height range (0 lowest, 1 highest) and
     * falls Grade at its steepest: GreenGridLook's LowColor, MidColor and HighColor blended along the height, turning to
     * FlatColor where the ground is flatter than FullColourGrade, wholly below FlatGrade.
     */
    FLinearColor HeightColor(double Height01, double Grade, double FlatGrade = GreenGridLook::FlatGrade);
    /** How fast a glow runs down an edge of this grade (cm/s): 0 at FlatGrade, GreenGridLook::GlowMaxSpeedCm when steep. */
    double GlowSpeed(double Grade, double FlatGrade = GreenGridLook::FlatGrade);
    /** A fixed start in [0, 1) for the glow on the edge from Node in Direction (0 along the axis, 1 square to it). */
    double GlowPhase(FIntPoint Node, int32 Direction);
    /**
     * Where a glow LengthCm long lies on an edge EdgeCm long, Run (0 to 1) of the way through its pass: X its tail and Y
     * its head, both in cm from the edge's high end and within [0, EdgeCm]. Its head enters at the high end as Run leaves
     * 0 and its tail leaves the low end as Run reaches 1, so it slides in and out with no length at either end, never
     * popping. The pass covers EdgeCm + LengthCm.
     */
    FVector2D GlowSpan(double Run, double EdgeCm = GreenGridLook::SpacingCm, double LengthCm = GreenGridLook::GlowLengthCm);
    /**
     * How much longer to draw a glow along Along, seen along ToGlow (from the camera to the glow), so it looks as long on
     * screen as one seen side-on at that distance: 1 / sin of the angle between them, 1 side-on, at most MaxStretch end-on.
     */
    double GlowStretch(const FVector& Along, const FVector& ToGlow, double MaxStretch = GreenGridLook::GlowMaxStretch);
    /**
     * The grid over the green under Params.Cup: empty when the cup is not on the green. The grid fills the green from the
     * cup's node outwards across neighbouring grid points that are on it, within MaxReachCm; lines reach the green's edge,
     * one square at most beyond those points. At most MaxGlows glows, the nearest the cup.
     */
    FLayout Build(const FParams& Params, FIsGreen IsGreen, FHeight HeightCm);
} // namespace GreenGrid
