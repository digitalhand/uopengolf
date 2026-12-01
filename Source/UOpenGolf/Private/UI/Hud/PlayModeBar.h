// SPDX-License-Identifier: MIT
#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Play/OpenGolfRoundSetup.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/HudIconButton.h"
#include "Widgets/SCompoundWidget.h"

class AUOpenGolfPlayerController;
class UOpenGolfOnlineSubsystem;

/**
 * Top-left club selector (with the golfer whose turn it is beside it on the course), Training recording and placement
 * controls, or course stroke and putt tiles.
 * The hole-out banner remains visible until the final scorecard opens.
 */
class SPlayModeBar : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SPlayModeBar) {}
    SLATE_ARGUMENT(TWeakObjectPtr<AUOpenGolfPlayerController>, Controller)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
    void Refresh();
    EVisibility GetBarVisibility() const;
    TSharedRef<SWidget> MakeRecordButton();
    TSharedRef<SWidget> MakeTile(TAttribute<FText> Value, const TCHAR* Label);
    /** Where recorded shots go, the saved and unsaved counts, and the save error while retrying. */
    FText GetRecordTip() const;

    TWeakObjectPtr<AUOpenGolfPlayerController> Controller;
    TWeakObjectPtr<UOpenGolfOnlineSubsystem> Online;
    bool bHoleMode = false;
    TSharedPtr<class STrainingPicker> TrainingPicker;
    TSharedPtr<class SBox> DrillSettings;
    TWeakObjectPtr<class UTrainingDrill> DisplayedDrill;
    bool bCanPlace = false;
    bool bPlacing = false;
    bool bRangeMode = false;
    bool bRecording = false;
    bool bSignedIn = false;
    /** A course round with more than one golfer: the badge always shows, naming whose turn it is. */
    bool bGroupRound = false;
    /** The golfer whose turn it is in a course round; unset in Training, where the badge shows the account. */
    TOptional<OpenGolfPlay::FOpenGolfRoundPlayer> ActiveGolfer;
    int32 RecordedCount = 0;
    int32 FailedCount = 0;
    FText StrokeText;
    FText ToPinText;
    FText PuttsText;
    /** One status line under the tiles: a ball over the cup, or why the last shot is replayed. */
    FText StatusText;
    FText BannerTitle;
    FText BannerDetail;
    float BannerOpacity = 0.0f;

    FButtonStyle RecordStyle;
    FSlateRoundedBoxBrush TileBrush{HudStyle::TileColor(), HudStyle::TileRadius};
    FSlateRoundedBoxBrush BannerBrush{HudStyle::LaunchTileColor(), 8.0f};
};
