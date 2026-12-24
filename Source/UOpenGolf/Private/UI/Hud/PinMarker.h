// SPDX-License-Identifier: MIT
#pragma once

#include "UI/Common/DistanceMarker.h"
#include "Widgets/SLeafWidget.h"

class AUOpenGolfGameMode;
class AUOpenGolfPlayerController;

namespace PinMarker
{
    /**
     * What the marker over the flag says: the distance to the cup and the cup's height above the ball or, while a ball is
     * being placed, from the spot under the pointer. Unset when no cup is in play from there.
     */
    TOptional<DistanceMarker::FLabel> Read(const AUOpenGolfGameMode& Mode, const AUOpenGolfPlayerController& Player);
} // namespace PinMarker

/** The distance marker over the flag, following every camera move. Fills its parent; tagged PinMarker. */
class SPinMarker : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SPinMarker) {}
    SLATE_ARGUMENT(TWeakObjectPtr<AUOpenGolfPlayerController>, Controller)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);

    virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
        FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
    virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

private:
    TWeakObjectPtr<AUOpenGolfPlayerController> Controller;
    FSlateRoundedBoxBrush Brush = DistanceMarker::MakeBrush();
};
