// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

/**
 * Names the course tools give generated assets, actors and folders (Docs/ContentNaming.md). The Python generators
 * use the same rules from Plugins/OpenGolfCourse/Scripts/asset_naming.py. Plugins/OpenGolfCourse/Scripts/naming_cases.json
 * lists the names both must give, which UOpenGolf.Course.AssetNames and test_asset_naming.py check.
 *
 * Assets follow [Prefix]_[AssetName]_[Descriptor]_[Variant] with two-digit variants. A placed actor that shows one
 * asset carries that asset's name; any other actor is labelled <Kind>_<Descriptor>, such as Landscape_West.
 */
namespace OpenGolfAssetNames
{
    /** Folder under a course's content folder that holds everything the builder makes. */
    inline const TCHAR* GeneratedFolder = TEXT("Generated");

    /** Two-digit variant: 1 -> "01". */
    inline FString Variant(int32 Number)
    {
        return FString::Printf(TEXT("%02d"), Number);
    }

    /** An ASCII letter or digit: the characters a name keeps (asset_naming.py drops every other one too). */
    inline bool IsNameChar(TCHAR Char)
    {
        return (Char >= TEXT('A') && Char <= TEXT('Z')) || (Char >= TEXT('a') && Char <= TEXT('z')) || (Char >= TEXT('0') && Char <= TEXT('9'));
    }

    /** PascalCase segments from free text, keeping underscores: "turf fairway 0.5m" -> "TurfFairway05m", "SavannaTree_Near_00" stays. */
    inline FString Segment(const FString& Text)
    {
        FString Result;
        bool bWordStart = true;
        for (const TCHAR Char : Text)
        {
            if (Char == TEXT('_'))
            {
                if (!Result.IsEmpty() && !Result.EndsWith(TEXT("_")))
                    Result.AppendChar(Char);
                bWordStart = true;
                continue;
            }
            if (!IsNameChar(Char))
            {
                bWordStart = true;
                continue;
            }
            Result.AppendChar(bWordStart ? FChar::ToUpper(Char) : Char);
            bWordStart = false;
        }
        Result.RemoveFromEnd(TEXT("_"));
        return Result;
    }

    /**
     * Name without its type prefix, one to four ASCII capitals and an underscore: DA_SavannaTreeNear00 -> SavannaTreeNear00.
     * A name with nothing after its prefix is returned as is.
     */
    inline FString WithoutPrefix(const FString& Name)
    {
        int32 Underscore = INDEX_NONE;
        if (!Name.FindChar(TEXT('_'), Underscore) || Underscore < 1 || Underscore > 4 || Underscore == Name.Len() - 1)
            return Name;
        for (int32 I = 0; I < Underscore; ++I)
            if (Name[I] < TEXT('A') || Name[I] > TEXT('Z'))
                return Name;
        return Name.RightChop(Underscore + 1);
    }

    /** Actor tag that keys a course ground square's rebuild. */
    inline FString TileTag(FIntPoint Tile)
    {
        return FString::Printf(TEXT("Tile_%d_%d"), Tile.X, Tile.Y);
    }

    /**
     * The folder of a ground square's meshes: Tile_<x>_<y>_<Key>, Key being the square's 32-digit content key
     * (UOpenGolfTerrainBuilder::CourseTileKey). A changed square goes to a new folder, which keeps the previous meshes
     * intact; an unchanged one finds its meshes where its last build saved them.
     */
    inline FString TileFolder(FIntPoint Tile, const FString& Key)
    {
        return TileTag(Tile) + TEXT("_") + Key;
    }

    /** A ground square's mesh for one surface, and the label of the actor showing it: SM_Rough_Tile_0_-10. */
    inline FString TileMesh(const FString& Surface, FIntPoint Tile)
    {
        return FString::Printf(TEXT("SM_%s_Tile_%d_%d"), *Surface, Tile.X, Tile.Y);
    }

    /** Whole-area ground mesh number Index of a terrain build: SM_Surface_00. */
    inline FString SurfaceMesh(int32 Index)
    {
        return TEXT("SM_Surface_") + Variant(Index);
    }

    /** A boundary kind as one PascalCase segment: first_cut -> FirstCut. */
    inline FString BoundaryKind(FName Kind)
    {
        return Segment(Kind.ToString().Replace(TEXT("_"), TEXT(" ")));
    }
    /** Ground mesh of one boundary kind, and the label of the actor showing it: SM_Boundary_FirstCut. */
    inline FString BoundaryMesh(FName Kind)
    {
        return TEXT("SM_Boundary_") + BoundaryKind(Kind);
    }
    /** Label of a whole-area ground actor for a surface: SM_Fairway_Ground. */
    inline FString GroundLabel(const FString& Surface)
    {
        return FString::Printf(TEXT("SM_%s_Ground"), *Surface);
    }

    /** Outliner folder for the ground of one surface: Terrain/Rough. */
    inline FString SurfaceFolder(const FString& Surface)
    {
        return TEXT("Terrain/") + Surface;
    }

    /** Label of an actor with no asset of its own: <Kind>_<Descriptor>, or <Kind> alone. */
    inline FString KindLabel(const TCHAR* Kind, const FString& Descriptor = FString())
    {
        const FString Clean = Segment(Descriptor);
        return Clean.IsEmpty() ? FString(Kind) : FString::Printf(TEXT("%s_%s"), Kind, *Clean);
    }

    /** Outliner folder of a level's water bodies. */
    inline const TCHAR* WaterBodyFolder = TEXT("Water");

    /** Label of a water body (AOpenGolfWaterBody): "training pond" -> Water_TrainingPond. */
    inline FString WaterBodyLabel(const FString& Descriptor)
    {
        return KindLabel(TEXT("Water"), Descriptor);
    }
}
