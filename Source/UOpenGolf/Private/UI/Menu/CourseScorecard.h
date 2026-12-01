// SPDX-License-Identifier: MIT
#pragma once
#include "OpenGolfAccountStyle.h"
#include "Play/OpenGolfScorecard.h"
#include "Styling/SlateBrush.h"
#include "Widgets/SCompoundWidget.h"

class SBox;

/** What the scorecard shows around the scores: the course and the actions open at this moment. */
struct FScorecardPresentation
{
    FString Course, Designer;
    TMap<int32, int32> Yards;
    /** Replay and Courses show only when bound. */
    FSimpleDelegate Close, Replay, Courses;
};

/**
 * The course round's scorecard in the menu's colours: one panel with the course, view tabs (Scorecard, Stats and,
 * after the last hole, Round rankings) and the selected view. Stats is laid out like the card, a row per golfer. The
 * panel keeps one height on every tab.
 */
class SCourseScorecard : public SCompoundWidget
{
public:
    enum class EView : uint8
    {
        Card,
        Stats,
        Rankings
    };

    SLATE_BEGIN_ARGS(SCourseScorecard) {}
    SLATE_ARGUMENT(FScorecardPresentation, Presentation)
    SLATE_END_ARGS()
    void Construct(const FArguments&, const OpenGolfPlay::FCourseCard& Card, const TMap<int32, int32>& Pars,
        int32 CurrentHole, bool bFinal);

    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent&) override;
    virtual void Tick(const FGeometry&, double, float) override;
    /** The card after a stroke or a new hole; CurrentHole is the hole being played. */
    void UpdateScores(const OpenGolfPlay::FCourseCard& Updated, int32 CurrentHole);
    EView GetView() const { return View; }

    // Tags for tests and tools: chips are SChoiceChips::ChipName(<tag>, index).
    /** The view tabs, in EView order; Round rankings is offered after the last hole only. */
    static const FName TabTag;
    /** Front 9 and Back 9 on the Scorecard view, on a narrow window when the round has both. */
    static const FName NineTag;
    /** The scroll box that holds the selected view, below the tabs. */
    static const FName BodyTag;
    /** The table of the Scorecard and Stats views: the names and the columns beside them. */
    static const FName TableTag;

private:
    void Rebuild();
    void RefreshBody();
    float BodyHeight() const;
    TSharedRef<SWidget> BuildHeader();
    TSharedRef<SWidget> BuildTabs();
    TSharedRef<SWidget> BuildBody();
    TSharedRef<SWidget> BuildNine(int32 First, int32 Last);
    TSharedRef<SWidget> Cell(int32 Row, int32 Column, const TArray<int32>& Holes) const;
    /** A row's name in the card's name column: a golfer's (Row from 0, accented on their turn) or a heading. */
    TSharedRef<SWidget> NameCell(int32 Row, const FString& Name, float Height, const FLinearColor& Base) const;
    TSharedRef<SWidget> Mark(int32 Strokes, OpenGolfPlay::EScoreMark Kind) const;
    TSharedRef<SWidget> BuildStats() const;
    TSharedRef<SWidget> BuildRankings() const;
    TSharedRef<SWidget> Action(const FString& Label, FSimpleDelegate Click, bool bPrimary) const;
    float TextScale() const;

    FScorecardPresentation Info;
    /** The menu's style; the chips keep a pointer to it. */
    FOpenGolfAccountStyle Style;
    FSlateBrush PanelBrush;
    FSlateBrush UnderParMark;
    FSlateBrush OverParMark;
    TSharedPtr<SBox> Body;
    OpenGolfPlay::FCourseCard Card;
    TMap<int32, int32> Pars;
    EView View = EView::Card;
    int32 CurrentHole = 0;
    float AvailableWidth = 1440.f;
    float AvailableHeight = 900.f;
    /** The panel's width at the last rebuild: the window less its margins, at most 1440. */
    float PanelWidth = 1360.f;
    bool bFinal = false;
    bool bCompact = false;
    bool bBack = false;
    bool bHasFront = false;
    bool bHasBack = false;
};
