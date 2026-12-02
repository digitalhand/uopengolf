// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "OpenFairwayTypes.h"

struct FOpenGolfBoundaryFace;

/**
 * Point and edge queries over a terrain's boundary faces (UOpenGolfTerrainDefinition::BoundaryFaces), in terrain-local
 * metres: which face holds a point, and which face edges lie near it. Every edge keeps its face on its left, so a
 * line through it has a known inside. An edge two faces share is stored once for each of them.
 */
class OPENGOLFCOURSE_API FOpenGolfBoundaryIndex
{
public:
    struct FEdge
    {
        FVector2D A = FVector2D::ZeroVector;
        FVector2D B = FVector2D::ZeroVector;
        int32 Face = INDEX_NONE;
    };

    explicit FOpenGolfBoundaryIndex(const TArray<FOpenGolfBoundaryFace>& Faces, double CellM = 1.0);

    bool IsEmpty() const { return Edges.IsEmpty(); }
    /** The face holding Point, or INDEX_NONE outside every face. A point on a shared edge goes to one of its faces. */
    int32 FaceAt(FVector2D Point) const;
    /** The kind of the face holding Point, or NAME_None. */
    FName KindAt(FVector2D Point) const;
    /** Calls Visit with every edge that may lie within Radius of Point; an edge may come more than once. */
    void ForEachEdgeNear(FVector2D Point, double Radius, TFunctionRef<void(int32 Edge)> Visit) const;
    /** Distance from Point to the nearest edge of a Kind face, or Limit when none is nearer. */
    double DistanceToKindEdge(FVector2D Point, FName Kind, double Limit) const;
    /** Whether any edge of a Kind face crosses or touches the box. */
    bool KindEdgeHitsBox(const FBox2D& Box, FName Kind) const;
    /** The face across an edge, just right of its middle, or INDEX_NONE outside every face. Cached after the first ask. */
    int32 FaceAcross(int32 Edge) const;
    /** Unit normal pointing out of the edge's face. */
    FVector2D Outward(int32 Edge) const;

    static FVector2D ClosestPoint(const FEdge& Edge, FVector2D Point);
    static bool SegmentHitsBox(FVector2D A, FVector2D B, const FBox2D& Box);

    TArray<FEdge> Edges;
    TArray<FName> FaceKinds;
    /** Each face's physical surface; Rough without a preset. */
    TArray<EOpenFairwaySurface> FaceSurfaces;

private:
    double CellM = 1;
    FVector2D Origin = FVector2D::ZeroVector;
    FIntPoint Cells = FIntPoint::ZeroValue;
    /** Edges per cell, row-major, for nearby-edge queries. */
    TArray<TArray<int32>> Grid;
    /** Edges per row of cells, for the even-odd test. */
    TArray<TArray<int32>> Rows;
    mutable TArray<int32> Across;
    FIntPoint CellOf(FVector2D Point) const;
};
