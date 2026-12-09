// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "OpenGolfTerrain.h"

namespace GreenGrid
{
    /** A world XY position in the terrain actor's own frame, in metres: how the terrain definition is laid out. */
    inline FVector2D ToTerrainM(const FTransform& Terrain, FVector2D World)
    {
        return FVector2D(Terrain.InverseTransformPosition(FVector(World, Terrain.GetLocation().Z))) / 100.0;
    }

    /**
     * The analytic ground a green's mesh is built from, read from a terrain definition (usually a window cut around the
     * cup) placed by ToWorld. Reads the definition only, so it runs on a worker while its owner keeps the definition alive.
     * The green grid and the hole map's heat map both sample greens through it.
     */
    struct FTerrainGround
    {
        const UOpenGolfTerrainDefinition* Ground = nullptr;
        FTransform ToWorld = FTransform::Identity;

        bool IsGreen(FVector2D World) const
        {
            const UOpenGolfSurfacePreset* Surface = Ground->SurfaceAt(ToTerrainM(ToWorld, World));
            return Surface && Surface->Surface == EOpenFairwaySurface::Green;
        }

        /** World height (cm) at a world XY, as the hole map samples it. */
        double HeightCm(FVector2D World) const
        {
            const FVector2D Local = ToTerrainM(ToWorld, World);
            return ToWorld.TransformPosition(FVector(Local * 100.0, Ground->HeightAt(Local) * 100.0)).Z;
        }
    };
} // namespace GreenGrid
