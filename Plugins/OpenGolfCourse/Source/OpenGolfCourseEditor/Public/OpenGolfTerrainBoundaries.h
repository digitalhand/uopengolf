// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "IndexTypes.h"

class FOpenGolfBoundaryIndex;
class UOpenGolfTerrainDefinition;

/**
 * Ground and blade edges drawn by boundary faces (UOpenGolfTerrainDefinition::BoundaryFaces), as Training's spline
 * boundaries make them. The ground is one constrained triangulation of every face edge, so each kind's mesh ends
 * exactly on its boundary and meets its neighbours vertex for vertex. Blade tiles get the boundary as lines in their
 * per-instance custom data, and the blade material folds every blade whose root lies past them.
 */
namespace OpenGolfTerrainBoundaries
{
    /** Spacing of the vertices along a long straight face edge. The detailed area's border uses the Landscape's. */
    constexpr double EdgeSpacingM = 0.5;
    /** Interior points closer than this to a face edge are left out. */
    constexpr double EdgeClearanceM = 0.05;
    /**
     * Round water with a cut at its edge (FOpenGolfWaterBed::LipWidthM) or a natural bank's face the ground is finer:
     * rows of points along the cut's middle and foot, or across the face every FaceRowSpacingM, this far apart, and a
     * grid this fine over the bank from ShoreBandOutsideM outside the outline (or the face's reach, when wider) to
     * ShoreBandInsideM past the cut's foot, or past the face's down to the bed (BankWidthM, when wider).
     */
    constexpr double ShoreRowSpacingM = 0.1;
    constexpr double FaceRowSpacingM = 0.04;
    constexpr double ShoreGridM = 0.25;
    constexpr double ShoreBandOutsideM = 1.0;
    constexpr double ShoreBandInsideM = 1.5;

    struct FGround
    {
        TArray<FVector2D> Points;
        TArray<UE::Geometry::FIndex3i> Triangles;
        /** Face of each triangle (an index into BoundaryFaces). */
        TArray<int32> Faces;
    };

    /**
     * The cut a kind's ground mesh draws, as its custom primitive data 0 (the turf ground material's FixedCut,
     * turf_field.FIXED_CUTS): rough 1, first_cut 2, fairway 3, collar 4, green 5, teebox 6; 0 for any other kind, whose ground
     * material draws itself.
     */
    OPENGOLFCOURSEEDITOR_API float GroundCut(FName Kind);

    /**
     * Checks the faces (named kinds with a surface and material, one preset per kind, closed loops inside the detailed
     * area) and triangulates the detailed area with every face edge as a constrained edge. Every triangle lies in one
     * face; a gap between faces is an error.
     */
    OPENGOLFCOURSEEDITOR_API bool Triangulate(const UOpenGolfTerrainDefinition& Definition, FGround& Out, FString& Error);

    /**
     * Per-instance custom data of a blade tile: the boundary of its kind as up to two lines in terrain-local metres.
     *   0  mode: 0 none (the material's own field path), 1 inside both lines, 2 inside either line, 3 well inside (no fold)
     *   1-3 line A: outward normal x, y and offset; a root at P is outside when dot(normal, P) > offset
     *   4-6 line B, the same; equal to A for a straight edge
     *   7  rise: 1 when the rough rises from line A, +2 from line B (not beside sand or open ground)
     */
    constexpr int32 EdgeDataFloats = 8;
    enum class EEdgeMode : uint8
    {
        None = 0,
        Both = 1,
        Either = 2,
        Inside = 3
    };
    /** Lines turn this much before a tile gets a second one, at a corner or a tight bend. */
    constexpr double CornerDeg = 10.0;

    /** The farthest a tile's blades root from its pivot, in plan: the mesh bounds' half diagonal about the pivot, plus 1 cm. */
    OPENGOLFCOURSEEDITOR_API double PivotReachM(const FBox& MeshBoundsCm);

    /**
     * The edge data of a tile of Kind centred at CenterM: lines from the kind's edges within ReachM (the tile's grown half
     * diagonal) plus RiseM, or Inside when none is that near. False when the tile's reach misses the kind altogether.
     */
    OPENGOLFCOURSEEDITOR_API bool TileEdgeData(const FOpenGolfBoundaryIndex& Index, FName Kind, FVector2D CenterM, double ReachM,
        double RiseM, TArray<float>& Out);
}
