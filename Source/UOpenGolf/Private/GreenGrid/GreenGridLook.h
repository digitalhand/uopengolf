// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

/** How the green grid looks and moves: its spacing, slope colours and flowing dots, kept together like HoleMapLook. */
namespace GreenGridLook
{
    /** Side of a grid square (cm). */
    constexpr double SpacingCm = 100;
    /** Lines and dot paths follow the ground through samples this far apart (cm). */
    constexpr double SampleCm = 25;
    /** Grades and normals are central differences over this distance each side (cm), which smooths 1 m elevation grids. */
    constexpr double GradeStepCm = 50;
    /** Height of lines and dots above the ground (cm): clear of it, under any blade. Greens carry no blades. */
    constexpr double LiftCm = 1.0;
    /** The grid fills the green from the cup out to this far (cm), and at most MaxNodes grid points. */
    constexpr double MaxReachCm = 4000;
    constexpr int32 MaxNodes = 4000;
    /** Edges flatter than this grade along them carry no dot, and lines where the ground is flatter are white. */
    constexpr double FlatGrade = 0.003;
    /** At most this many dots; the edges nearest the cup keep theirs. */
    constexpr int32 MaxDots = 1500;
    /** A line's end is found to within SampleCm / 2^EdgeRefineSteps of the green's edge. */
    constexpr int32 EdgeRefineSteps = 5;

    /**
     * Line colours are a height map of the green, the same from any view: red on its lowest ground, yellow halfway up and
     * green on its highest, blended smoothly between (in sRGB). The range is the green's own, from the lowest to the
     * highest point the lines cross. Bright greens, so high lines still stand out on the turf.
     */
    constexpr FColor LowColor(215, 30, 30);
    constexpr FColor MidColor(255, 225, 60);
    constexpr FColor HighColor(90, 225, 110);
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
    constexpr float LineOpacity = 0.85f;

    /**
     * The grid is drawn at full strength while the camera, or the ball waiting at address, is within ShowWithinCm
     * (100 ft) of the cup. Beyond that it fades out over ShowFadeCm (10 ft), so it never pops in.
     */
    constexpr double ShowWithinCm = 100 * 30.48;
    constexpr double ShowFadeCm = 10 * 30.48;

    constexpr float DotRadiusCm = 1.68f;
    /** Far dots grow to keep at least this radius on screen (pixels). */
    constexpr float DotMinRadiusPx = 1.26f;
    inline FLinearColor DotColor() { return FLinearColor::White; }
    constexpr float DotOpacity = 0.95f;
    constexpr int32 DotSegments = 8;
    /**
     * A dot's speed (cm/s) follows the grade along its edge: still at FlatGrade, rising along a curve of power
     * DotSpeedCurve to DotMaxSpeedCm at DotFullSpeedGrade and steeper. Near-level ground barely moves; steep ground runs.
     */
    constexpr double DotFullSpeedGrade = 0.04;
    constexpr double DotSpeedCurve = 2.0;
    constexpr double DotMaxSpeedCm = 120;
    /** Share of an edge over which a dot grows in at its top and shrinks out at its bottom, so it never pops. */
    constexpr double DotWrapFade = 0.12;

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
