// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

class AActor;
class AOpenGolfTerrainArea;
class AStaticMeshActor;
class UOpenFairwayPhysicalMaterial;
class UOpenGolfSurfacePreset;
class UStaticMesh;

/** A prepared elevation grid (OGE1): heights in metres from the course datum, rows running +Y in terrain metres. */
struct FOpenGolfElevationGrid
{
    FIntPoint Size = FIntPoint::ZeroValue;
    FVector2D OriginM = FVector2D::ZeroVector;
    double SpacingM = 1.0;
    TArray<float> HeightsM;

    /** Bilinear height at PointM, clamped to the grid's edge. */
    double HeightAt(FVector2D PointM) const;
    /** The first and last samples' centres. */
    FBox2D BoundsM() const;
    float Sample(int32 Col, int32 Row) const { return HeightsM[Row * Size.X + Col]; }
};

/** Helpers the terrain builder's files share (OpenGolfTerrainBuilder.cpp). */
namespace OpenGolfTerrainBuild
{
    bool SaveAsset(UObject* Asset);
    /** The preset's OpenFairway surface by name, such as "Rough". */
    FString SurfaceName(const UOpenGolfSurfacePreset* Surface);
    UOpenFairwayPhysicalMaterial* Physical(const UOpenGolfSurfacePreset* Surface);
    /** Owns, tags, labels and files a generated actor (Docs/ContentNaming.md#actors). */
    void OwnActor(AActor* Actor, AOpenGolfTerrainArea* Area, const FString& Label, const FString& Folder);
    /** Destroys the area's generated actors tagged Tag, which a rebuild replaces, and forgets any already gone. */
    void RemoveTagged(AOpenGolfTerrainArea* Area, FName Tag);
    /** A ground actor showing Mesh, labelled with the mesh's name and keyed for rebuilds by Tag. */
    AStaticMeshActor* SpawnGround(AOpenGolfTerrainArea* Area, UStaticMesh* Mesh, UOpenGolfSurfacePreset* Preset, FName Tag,
        bool bCollision, const FString& Folder);
    /** Reads an OGE1 grid of at most MaxBytes. */
    bool ReadElevationGrid(const FString& Filename, int64 MaxBytes, FOpenGolfElevationGrid& Out, FString& Error);
}
