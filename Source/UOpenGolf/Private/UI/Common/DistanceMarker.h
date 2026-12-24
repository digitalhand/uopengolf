// SPDX-License-Identifier: MIT
#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "CoreMinimal.h"

class FSlateWindowElementList;
struct FGeometry;

/**
 * A callout over a point in the view: the distance in bold, a line, the elevation under it, and a pointer down to the
 * point. For any widget that paints itself; it knows nothing of what it marks.
 */
namespace DistanceMarker
{
    struct FLabel
    {
        FString Distance;
        /** Under the line, such as 11'. Empty leaves out the line too. */
        FString Elevation;
        /** The chevron before Elevation: up when positive, down when negative, none at zero. */
        int32 Direction = 0;
    };

    /** A label's measured text and the whole callout, pointer included, in local units at the HUD's text size. */
    struct FLayout
    {
        FVector2f Size = FVector2f::ZeroVector;
        FVector2f DistanceSize = FVector2f::ZeroVector;
        FVector2f ElevationSize = FVector2f::ZeroVector;
    };

    /** The callout's box in the HUD's colours. The caller keeps it: Slate draws from it after the paint. */
    FSlateRoundedBoxBrush MakeBrush();

    FLayout LayOut(const FLabel& Label);

    /** Draws Label, laid out as Layout, centred over Tip with its pointer touching it. Uses Layer and Layer + 1. */
    void Draw(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, const FSlateBrush& Brush, FVector2f Tip, const FLabel& Label,
        const FLayout& Layout);
} // namespace DistanceMarker
