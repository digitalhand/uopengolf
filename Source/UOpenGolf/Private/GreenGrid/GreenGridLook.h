// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

/** How the green grid looks and moves: its spacing, slope colours and flowing glows, kept together like HoleMapLook. */
namespace GreenGridLook
{
    /** Side of a grid square (cm). */
    constexpr double SpacingCm = 100;
    /** Lines and glow paths follow the ground through samples this far apart (cm). */
    constexpr double SampleCm = 25;
    /** Grades and normals are central differences over this distance each side (cm), which smooths 1 m elevation grids. */
    constexpr double GradeStepCm = 50;
    /** Height of lines and glows above the ground (cm): clear of it, under any blade. Greens carry no blades. */
    constexpr double LiftCm = 1.0;
    /** The grid fills the green from the cup out to this far (cm), and at most MaxNodes grid points. */
    constexpr double MaxReachCm = 4000;
    constexpr int32 MaxNodes = 4000;
    /** Edges flatter than this grade along them carry no glow, and lines where the ground is flatter are white. */
    constexpr double FlatGrade = 0.003;
    /** At most this many glows; the edges nearest the cup keep theirs. */
    constexpr int32 MaxGlows = 1500;
    /** A line's end is found to within SampleCm / 2^EdgeRefineSteps of the green's edge. */
    constexpr int32 EdgeRefineSteps = 5;

    /**
     * Line colours are a height map of the green, the same from any view: red on its lowest ground, yellow halfway up and
     * blue on its highest, blended smoothly between (in sRGB). The range is the green's own, from the lowest to the
     * highest point the lines cross. A bright blue, so high lines stand out on the turf.
     */
    constexpr FColor LowColor(215, 30, 30);
    constexpr FColor MidColor(255, 225, 60);
    constexpr FColor HighColor(40, 130, 255);
    /**
     * Flat ground is white: below FlatGrade the line is all white, and it takes on its height colour fully by
     * FullColourGrade. Greens rarely pass 3 %.
     */
    constexpr FColor FlatColor(255, 255, 255);
    constexpr double FullColourGrade = 0.0075;
    /** A green that rises less than this (cm) from its lowest to its highest point is coloured as halfway up. */
    constexpr double MinReliefCm = 1.0;

    /** Line width on the ground (cm); M_TargetRingLine keeps it at least MinPixels wide on screen. */
    constexpr float LineWidthCm = 2.0f;
    /**
     * The lines sit softly on the turf: see-through, and each height colour blended this share of the way to white (in
     * sRGB). The hole map's heat map keeps the full colours.
     */
    constexpr float LineOpacity = 0.5f;
    constexpr float LinePaleness = 0.4f;

    /**
     * The grid is drawn at full strength while the camera, or the ball waiting at address, is within ShowWithinCm
     * (100 ft) of the cup. Beyond that it fades out over ShowFadeCm (10 ft), so it never pops in.
     */
    constexpr double ShowWithinCm = 100 * 30.48;
    constexpr double ShowFadeCm = 10 * 30.48;

    /**
     * A glow is a short bright stretch of line that slides down its edge, GlowLengthCm long. It is brightest in its
     * middle and fades into the line all round: along its length through GlowRows rows whose alpha is a sin² bell, and
     * across it through the material's Softness. It is as wide as a line, on the ground and on screen, so it stays
     * inside it.
     */
    constexpr double GlowLengthCm = 10;
    constexpr float GlowWidthCm = LineWidthCm;
    /** The lines' MinPixels: M_TargetRingLine's default, which they keep. */
    constexpr float GlowMinPixels = 2.0f;
    /**
     * A glow on a line running away from the camera is foreshortened to a dot. It is lengthened by up to this factor
     * (GreenGrid::GlowStretch), so it looks about as long as one on a line across the view.
     */
    constexpr double GlowMaxStretch = 5.0;
    constexpr int32 GlowRows = 9;
    constexpr float GlowSoftness = 1.0f;
    inline FLinearColor GlowColor() { return FLinearColor::White; }
    constexpr float GlowOpacity = 0.95f;
    /**
     * A glow's speed (cm/s) follows the grade along its edge: still at FlatGrade, rising along a curve of power
     * GlowSpeedCurve to GlowMaxSpeedCm at GlowFullSpeedGrade and steeper. Near-level ground barely moves; steep ground runs.
     */
    constexpr double GlowFullSpeedGrade = 0.04;
    constexpr double GlowSpeedCurve = 2.0;
    constexpr double GlowMaxSpeedCm = 120;

    /**
     * The hole map's heat map of the green: the same height colours as the lines, filling the green on the minimap only.
     * It switches itself on as the ball comes to rest within HeatMapShowWithinCm (150 yd) of the cup and off beyond it.
     */
    constexpr double HeatMapShowWithinCm = 150 * 91.44;
    /** Side of one heat map cell (cm). */
    constexpr double HeatMapCellCm = 25;
    /** How strongly the heat map covers the picture of the green, whose contours still show through. */
    constexpr float HeatMapOpacity = 0.7f;
} // namespace GreenGridLook
