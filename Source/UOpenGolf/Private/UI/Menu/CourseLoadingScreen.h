// SPDX-License-Identifier: MIT
#pragma once

#include "Course/CourseLoadProgress.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SCompoundWidget.h"

/**
 * The full-screen course loading screen, in the main menu's look: the course on the left with a bar and what is
 * loading, its card on the right, and the launch monitor at the foot.
 *
 * Two copies show during one load: one in the game viewport, and one the movie player draws on its own thread while
 * the game thread is blocked loading the level. So after Construct, which resolves every font, color and text on the
 * game thread, it reads only State and Slate time, never UObjects or settings.
 */
class SCourseLoadingScreen : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SCourseLoadingScreen) {}
    SLATE_ARGUMENT(FCourseLoadInfo, Info)
    /** Null shows the first stage, fully opaque. */
    SLATE_ARGUMENT(TSharedPtr<FCourseLoadState>, State)
    SLATE_END_ARGS()

    /** Widget tag of the screen's root, for tests. */
    static const FName WidgetTag;
    static constexpr float CardWidth = 480.0f;
    static constexpr float CardHeight = 288.0f;

    void Construct(const FArguments& Args);
    virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
    /** Takes focus while it shows, so keys do not reach the menu underneath. */
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override { return FReply::Handled(); }

    /** The bar: unset (a moving marquee) while the level itself loads, then a fill that eases to each stage's share. */
    TOptional<float> GetPercent() const;
    float GetSweepPosition() const { return SweepPosition; }
    FText GetStatus() const;
    FText GetStep() const;
    FText GetMonitor() const;

private:
    /** Rebuilds PreparingStatus when the stage or what the engine is preparing has changed. */
    void UpdatePreparingStatus();

    TSharedPtr<FCourseLoadState> State;
    FCourseLoadSnapshot Shown;
    int32 FirstHole = 1;
    /** The status line naming what the engine is preparing, and the stage and list it was built for. */
    FText PreparingStatus;
    ECourseLoadStage PreparingStage = ECourseLoadStage::Done;
    FText PreparingFor;
    float Fill = 0.0f;
    float SweepPosition = 0.0f;
    int32 ElapsedSeconds = 0;
    FText TimedStep;
    bool bReducedMotion = false;
    FSlateBrush PreviewBrush;
    FSlateBrush CardEdge;
    FSlateBrush Dot;
    FProgressBarStyle BarStyle;
    /** By stage, Done included. */
    TArray<FText> StatusTexts;
    TArray<FText> StepTexts;
    /** By ELaunchMonitorConnectionState. */
    TArray<FText> MonitorTexts;
    TArray<FLinearColor> MonitorColors;
};
