// SPDX-License-Identifier: MIT
#include "UI/Menu/CourseScorecard.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "OpenGolfSettings.h"
#include "Play/OpenGolfRoundSetup.h"
#include "UI/Common/ChoiceChips.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/MenuStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

using namespace OpenGolfPlay;

const FName SCourseScorecard::TabTag(TEXT("ScorecardTab"));
const FName SCourseScorecard::NineTag(TEXT("ScorecardNine"));
const FName SCourseScorecard::BodyTag(TEXT("ScorecardBody"));
const FName SCourseScorecard::TableTag(TEXT("ScorecardTable"));

namespace ScorecardDetail
{
    /** Summary columns, beside hole numbers. */
    enum : int32
    {
        OutColumn = -1,
        InColumn = -2,
        TotalColumn = -3
    };
    /** The course rows above the golfers, beside roster indices. */
    enum : int32
    {
        HoleRow = -3,
        ParRow = -2,
        DistanceRow = -1
    };
    constexpr float MaxPanelWidth = 1440.f;
    constexpr float PanelPadding = 20.f;
    /** Below this width (at 100% text) the actions wrap and one nine shows at a time. */
    constexpr float CompactWidth = 1350.f;
    constexpr int32 CourseSize = 26;
    /** Row heights before the text size: the HOLE, PAR and YARDS rows and the Stats headings, and a golfer's row. */
    constexpr float CourseRowHeight = 33.f;
    constexpr float GolferRowHeight = 58.f;
    constexpr int32 CourseRows = 3;
    /** The tables' padding above and below, and room for their sideways scroll bar. */
    constexpr float CardPadding = 12.f;
    constexpr float ScrollBarRoom = 16.f;
    constexpr float MinBodyHeight = 140.f;
    /** The strip left of the names that marks the golfer whose turn it is. */
    constexpr float AccentWidth = 4.f;
    /** A Stats column shrinks to this width (before the text size); below it the columns scroll sideways. */
    constexpr float MinStatColumnWidth = 136.f;

    FLinearColor White(float Alpha) { return FLinearColor(1.f, 1.f, 1.f, Alpha); }
    const FSlateBrush* Fill() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }
    /** The name column of the card and of Stats, after the text size. */
    float NameColumnWidth(bool bCompact, float Scale) { return (bCompact ? 140.f : 168.f) * Scale; }
    /** A golfer's row, every other one lightly tinted. */
    FLinearColor GolferTint(int32 Row) { return Row % 2 ? White(0.025f) : FLinearColor::Transparent; }

    TSharedRef<SWidget> Type(const FString& Text, int32 Size, const FLinearColor& Color, bool bBold = false)
    {
        return SNew(STextBlock).Font(HudStyle::Font(bBold ? "Bold" : "Regular", Size)).ColorAndOpacity(Color)
            .Text(FText::FromString(Text)).OverflowPolicy(ETextOverflowPolicy::Ellipsis);
    }
    TSharedRef<SWidget> Line() { return SNew(SSeparator).Thickness(1.f).ColorAndOpacity(HudStyle::MapEdgeColor()); }
    TSharedRef<SWidget> Tinted(const FLinearColor& Color, const TSharedRef<SWidget>& Content)
    {
        return SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Color).Padding(0)[Content];
    }
    /** A table cell of a fixed size on its row's tint: centred, or left-aligned with a margin for a name. */
    TSharedRef<SWidget> CellBox(const TSharedRef<SWidget>& Child, float Width, float Height, const FLinearColor& Color, bool bLeft)
    {
        return SNew(SBox).WidthOverride(Width).HeightOverride(Height)
            [SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(Color).Padding(FMargin(bLeft ? 10.f : 0.f, 0.f))
                .HAlign(bLeft ? HAlign_Left : HAlign_Center).VAlign(VAlign_Center)[Child]];
    }

    enum class EFigure
    {
        Standings,
        Drive,
        Average,
        Fairways,
        Putt,
        Putts
    };
    struct FCategory
    {
        EFigure Kind;
        const TCHAR* Name;
        bool bAscending;
    };
    constexpr FCategory Categories[] = {
        {EFigure::Standings, TEXT("Final standings"), true}, {EFigure::Drive, TEXT("Longest drive"), false},
        {EFigure::Average, TEXT("Average drive"), false}, {EFigure::Fairways, TEXT("Fairways hit"), false},
        {EFigure::Putt, TEXT("Longest made putt"), false}, {EFigure::Putts, TEXT("Fewest putts"), true}};
    /** Stats' columns, left to right. The score has none: the card's Total gives it. */
    struct FStatColumn
    {
        EFigure Kind;
        const TCHAR* Heading;
    };
    constexpr FStatColumn StatColumns[] = {
        {EFigure::Drive, TEXT("Longest drive")}, {EFigure::Average, TEXT("Average drive")}, {EFigure::Fairways, TEXT("Fairways hit")},
        {EFigure::Putt, TEXT("Longest made putt")}, {EFigure::Putts, TEXT("Putts")}};
    struct FEntry
    {
        TOptional<double> Value;
        /** The figure, and what qualifies it (the drives counted, the fairway rate, the score to par); Detail may be empty. */
        FString Main, Detail;
        /** On one line, as Round rankings shows it. */
        FString Text() const { return Detail.IsEmpty() ? Main : Main + TEXT(" · ") + Detail; }
    };
    FEntry Entry(EFigure Kind, const FRoundFigures& F)
    {
        TOptional<double> Distance;
        FString Unit, Detail;
        switch (Kind)
        {
        case EFigure::Standings:
            return {double(F.Strokes), FString::Printf(TEXT("%d strokes"), F.Strokes), FOpenGolfHoleRound::ScoreToPar(F.Strokes, F.Par)};
        case EFigure::Putts:
            return {double(F.Putts), FString::FromInt(F.Putts), FString()};
        case EFigure::Fairways:
            if (F.Opportunities)
            {
                const double Rate = 100.0 * F.Fairways / F.Opportunities;
                return {Rate, FString::Printf(TEXT("%d/%d"), F.Fairways, F.Opportunities), FString::Printf(TEXT("%.0f%%"), Rate)};
            }
            break;
        case EFigure::Average:
            Distance = F.AverageDrive();
            Unit = TEXT("yd");
            Detail = FString::Printf(TEXT("%d %s"), F.Drives, F.Drives == 1 ? TEXT("drive") : TEXT("drives"));
            break;
        case EFigure::Drive:
            Distance = F.LongDrive;
            Unit = TEXT("yd");
            break;
        case EFigure::Putt:
            Distance = F.LongPutt;
            Unit = TEXT("ft");
            break;
        }
        if (!Distance)
            return {{}, TEXT("—"), FString()};
        // The figure alone, without the hole it came from.
        const double Rounded = FMath::RoundToDouble(*Distance * 10) / 10;
        return {Rounded, FString::Printf(TEXT("%.1f %s"), Rounded, *Unit), Detail};
    }

    /** A Stats cell, as the card's totals: the figure, and under it what qualifies it; a dash when there is none. */
    TSharedRef<SWidget> FigureCell(const FEntry& Figure, const FOpenGolfAccountStyle& Style)
    {
        if (!Figure.Value)
            return Type(Figure.Main, 16, Style.LabelColor);
        const TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
        Stack->AddSlot().AutoHeight().HAlign(HAlign_Center)[Type(Figure.Main, 17, Style.TextColor, true)];
        if (!Figure.Detail.IsEmpty())
            Stack->AddSlot().AutoHeight().HAlign(HAlign_Center)[Type(Figure.Detail, 12, Style.LabelColor)];
        return Stack;
    }

    struct FRanked
    {
        /** 0 when the golfer has no figure in this category. */
        int32 Rank = 0;
        FString Name;
        FEntry Figure;
    };
    /** Golfers best first. Equal figures share a rank; golfers without the figure come last, unranked. */
    TArray<FRanked> Rank(const FCategory& Category, const TArray<FPlayerCard>& Players)
    {
        TArray<FRanked> Rows;
        for (const FPlayerCard& Player : Players)
            Rows.Add({0, Player.Name, Entry(Category.Kind, FCourseCard::Figures(Player))});
        Rows.StableSort([&Category](const FRanked& A, const FRanked& B)
        {
            if (!A.Figure.Value || !B.Figure.Value)
                return A.Figure.Value.IsSet() && !B.Figure.Value;
            return Category.bAscending ? *A.Figure.Value < *B.Figure.Value : *A.Figure.Value > *B.Figure.Value;
        });
        for (int32 Index = 0; Index < Rows.Num(); ++Index)
        {
            if (Rows[Index].Figure.Value)
                Rows[Index].Rank = Index > 0 && Rows[Index].Figure.Value == Rows[Index - 1].Figure.Value ? Rows[Index - 1].Rank : Index + 1;
        }
        return Rows;
    }

    /** One board's columns: holes (with OUT and IN in place on a wide window) scroll sideways; the totals stay pinned. */
    struct FColumns
    {
        TArray<int32> Scrolled, Pinned;
    };
    FColumns Columns(const TArray<int32>& Holes, int32 First, int32 Last, bool bCompact, bool bHasFront, bool bHasBack)
    {
        FColumns Result;
        for (const int32 Number : Holes)
        {
            if (Number < First || Number > Last)
                continue;
            // A wide window reads like a paper card: OUT after the front nine, IN after the back.
            const TArray<int32>& Shown = Result.Scrolled;
            if (!bCompact && Number > HolesPerNine && Shown.Num() && Shown.Last() > 0 && Shown.Last() <= HolesPerNine)
                Result.Scrolled.Add(OutColumn);
            Result.Scrolled.Add(Number);
        }
        if (bCompact)
        {
            // One nine's holes, then the totals of each nine the round has, so OUT, IN and Total stay in view.
            if (bHasFront)
                Result.Pinned.Add(OutColumn);
            if (bHasBack)
                Result.Pinned.Add(InColumn);
        }
        else if (Result.Scrolled.Num())
            Result.Scrolled.Add(Result.Scrolled.Last() > HolesPerNine ? InColumn : OutColumn);
        Result.Pinned.Add(TotalColumn);
        return Result;
    }
} // namespace ScorecardDetail

void SCourseScorecard::Construct(const FArguments& Args, const FCourseCard& InCard, const TMap<int32, int32>& InPars, int32 InHole, bool bFinished)
{
    Info = Args._Presentation;
    Card = InCard;
    Pars = InPars;
    CurrentHole = InHole;
    bFinal = bFinished;
    bBack = InHole > HolesPerNine;
    for (const TPair<int32, int32>& Pair : Pars)
    {
        bHasFront |= Pair.Key <= HolesPerNine;
        bHasBack |= Pair.Key > HolesPerNine;
    }
    Style = MenuStyle::Make();
    // As in the Club House: the picked tab and the main action are outlined in the accent rather than filled.
    const FLinearColor Accent = Style.AccentColor;
    Style.PrimaryButton.SetNormal(FSlateRoundedBoxBrush(Accent.CopyWithNewOpacity(0.08f), MenuStyle::ControlRadius, Accent, 1.5f))
        .SetHovered(FSlateRoundedBoxBrush(Accent.CopyWithNewOpacity(0.18f), MenuStyle::ControlRadius, Accent, 1.5f))
        .SetPressed(FSlateRoundedBoxBrush(Accent.CopyWithNewOpacity(0.26f), MenuStyle::ControlRadius, Accent, 1.5f));
    Style.PrimaryLabelColor = Style.TextColor;
    PanelBrush = FSlateRoundedBoxBrush(HudStyle::MapPanelColor(), MenuStyle::ControlRadius, HudStyle::MapEdgeColor(), 1.f);
    // Scorecard marks (ScoreMark): a circle under par, a square over par, doubled at two or more.
    UnderParMark = FSlateRoundedBoxBrush(FLinearColor::Transparent, Accent, 1.5f);
    OverParMark = FSlateRoundedBoxBrush(FLinearColor::Transparent, 2.f, Style.LabelColor, 1.5f);
    Rebuild();
}

void SCourseScorecard::UpdateScores(const FCourseCard& Updated, int32 InHole)
{
    Card = Updated;
    if (InHole != CurrentHole)
    {
        // A new hole: a narrow window turns to its nine.
        CurrentHole = InHole;
        bBack = InHole > HolesPerNine;
    }
    RefreshBody();
}

FReply SCourseScorecard::OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Event)
{
    const FKey Key = Event.GetKey();
    if ((Event.IsControlDown() && Key == EKeys::T) || Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
    {
        if (!Event.IsRepeat())
            Info.Close.ExecuteIfBound();
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

float SCourseScorecard::TextScale() const
{
    return GolfSettings::Get().TextPercent / 100.f;
}

void SCourseScorecard::Tick(const FGeometry& Geometry, double Time, float DeltaTime)
{
    using namespace ScorecardDetail;
    SCompoundWidget::Tick(Geometry, Time, DeltaTime);
    const FVector2D Size = Geometry.GetLocalSize();
    if (Size.X <= 0 || Size.Y <= 0)
        return;
    if (!FMath::IsNearlyEqual(AvailableWidth, Size.X, 1.f) || !FMath::IsNearlyEqual(AvailableHeight, Size.Y, 1.f))
    {
        AvailableWidth = Size.X;
        AvailableHeight = Size.Y;
        bCompact = Size.X < CompactWidth * TextScale();
        Rebuild();
    }
}

void SCourseScorecard::Rebuild()
{
    using namespace ScorecardDetail;
    const float Margin = bCompact ? 12.f : 40.f;
    PanelWidth = FMath::Clamp(AvailableWidth - 2 * Margin, 320.f, MaxPanelWidth);
    Body = SNew(SBox);
    RefreshBody();
    // One panel: header, tabs and the view, divided by lines. The view's box has one height on every tab.
    const TSharedRef<SVerticalBox> Panel = SNew(SVerticalBox);
    Panel->AddSlot().AutoHeight().Padding(PanelPadding, 16)[BuildHeader()];
    Panel->AddSlot().AutoHeight()[Line()];
    Panel->AddSlot().AutoHeight().Padding(PanelPadding, 12)[BuildTabs()];
    Panel->AddSlot().AutoHeight()[Line()];
    Panel->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(BodyHeight())[SNew(SScrollBox).Tag(BodyTag) + SScrollBox::Slot()[Body.ToSharedRef()]]];
    // clang-format off
    ChildSlot
    [
        SNew(SBorder).BorderImage(Fill()).BorderBackgroundColor(HudStyle::MapShadowColor()).Padding(FMargin(Margin, 16))
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(SBox).WidthOverride(PanelWidth)
            [ SNew(SBorder).BorderImage(&PanelBrush).Padding(0)[Panel] ]
        ]
    ];
    // clang-format on
}

float SCourseScorecard::BodyHeight() const
{
    using namespace ScorecardDetail;
    // Tall enough for the card, within the window. Stats has the same golfer rows under one heading row instead of the
    // card's three course rows, so it fits wherever the card does; Rankings scrolls inside it.
    const float Scale = TextScale();
    const float CardHeight = (CourseRows * CourseRowHeight + Card.Players.Num() * GolferRowHeight) * Scale + 2 * CardPadding + ScrollBarRoom;
    const float Limit = FMath::Max(MinBodyHeight, AvailableHeight * (bCompact ? .50f : .59f));
    return FMath::Clamp(CardHeight, MinBodyHeight, Limit);
}

void SCourseScorecard::RefreshBody()
{
    if (Body)
        Body->SetContent(BuildBody());
}

TSharedRef<SWidget> SCourseScorecard::Action(const FString& Label, FSimpleDelegate Click, bool bPrimary) const
{
    using namespace ScorecardDetail;
    return SNew(SButton).ButtonStyle(bPrimary ? &Style.PrimaryButton : &Style.Button).HAlign(HAlign_Center).VAlign(VAlign_Center)
        .OnClicked_Lambda([Click] { Click.ExecuteIfBound(); return FReply::Handled(); })
        [Type(Label, MenuStyle::NavSize, Style.TextColor, true)];
}

TSharedRef<SWidget> SCourseScorecard::BuildHeader()
{
    using namespace ScorecardDetail;
    const TSharedRef<SVerticalBox> Title = SNew(SVerticalBox);
    Title->AddSlot().AutoHeight()[Type(Info.Course, CourseSize, Style.TextColor, true)];
    if (!Info.Designer.IsEmpty())
        Title->AddSlot().AutoHeight().Padding(0, 2, 0, 0)[Type(TEXT("Designed by ") + Info.Designer, MenuStyle::SmallSize, Style.LabelColor)];
    TArray<TSharedRef<SWidget>> Actions;
    if (Info.Replay.IsBound())
        Actions.Add(Action(TEXT("Play again"), Info.Replay, true));
    if (Info.Courses.IsBound())
        Actions.Add(Action(TEXT("Courses"), Info.Courses, false));
    const TSharedRef<SHorizontalBox> Top = SNew(SHorizontalBox);
    Top->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Title];
    if (!bCompact)
    {
        for (const TSharedRef<SWidget>& Button : Actions)
            Top->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(MenuStyle::ButtonGap, 0, 0, 0)[Button];
    }
    Top->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(MenuStyle::ButtonGap, 0, 0, 0)[Action(TEXT("×"), Info.Close, false)];
    if (!bCompact || Actions.IsEmpty())
        return Top;
    // On a narrow window the actions get their own line under the course.
    const TSharedRef<SWrapBox> Wrapped = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(MenuStyle::ButtonGap, MenuStyle::ButtonGap));
    for (const TSharedRef<SWidget>& Button : Actions)
        Wrapped->AddSlot()[Button];
    return SNew(SVerticalBox) + SVerticalBox::Slot().AutoHeight()[Top] + SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)[Wrapped];
}

TSharedRef<SWidget> SCourseScorecard::BuildTabs()
{
    TArray<FText> Views = {FText::FromString(TEXT("Scorecard")), FText::FromString(TEXT("Stats"))};
    if (bFinal)
        Views.Add(FText::FromString(TEXT("Round rankings")));
    // Only the view below the tabs is rebuilt on a pick, so the tabs keep keyboard and gamepad focus.
    const TSharedRef<SVerticalBox> Tabs = SNew(SVerticalBox);
    // clang-format off
    Tabs->AddSlot().AutoHeight()
    [
        SNew(SChoiceChips).Style(&Style).ChipTag(TabTag).Labels(Views)
        .Selected_Lambda([this] { return static_cast<int32>(View); })
        .OnSelected_Lambda([this](int32 Index) { View = static_cast<EView>(Index); RefreshBody(); })
    ];
    if (bCompact && bHasFront && bHasBack)
    {
        // The nine picker keeps its room on the other views (hidden, not collapsed), so the panel does not change height.
        Tabs->AddSlot().AutoHeight().Padding(0, 10, 0, 0)
        [
            SNew(SChoiceChips).Style(&Style).ChipTag(NineTag)
            .Labels({FText::FromString(TEXT("Front 9")), FText::FromString(TEXT("Back 9"))})
            .Visibility_Lambda([this] { return View == EView::Card ? EVisibility::Visible : EVisibility::Hidden; })
            .Selected_Lambda([this] { return bBack ? 1 : 0; })
            .OnSelected_Lambda([this](int32 Index) { bBack = Index == 1; RefreshBody(); })
        ];
    }
    // clang-format on
    return Tabs;
}

TSharedRef<SWidget> SCourseScorecard::BuildBody()
{
    using namespace ScorecardDetail;
    if (View == EView::Stats)
        return SNew(SBox).Padding(FMargin(PanelPadding, CardPadding))[BuildStats()];
    if (View == EView::Rankings)
        return SNew(SBox).Padding(FMargin(PanelPadding, 4, PanelPadding, 16))[BuildRankings()];
    // A narrow window shows one nine at a time.
    const bool bOnlyBack = bCompact && bHasBack && (bBack || !bHasFront);
    const bool bOnlyFront = bCompact && bHasFront && !bBack;
    return SNew(SBox).Padding(FMargin(PanelPadding, CardPadding))[BuildNine(bOnlyBack ? HolesPerNine + 1 : 1, bOnlyFront ? HolesPerNine : MAX_int32)];
}

TSharedRef<SWidget> SCourseScorecard::BuildNine(int32 First, int32 Last)
{
    using namespace ScorecardDetail;
    TArray<int32> Holes;
    Pars.GetKeys(Holes);
    Holes.Sort();
    const FColumns Shown = Columns(Holes, First, Last, bCompact, bHasFront, bHasBack);
    const float Scale = TextScale();
    const float TotalWidth = 64.f * Scale;
    const float Room = PanelWidth - 2 * PanelPadding - AccentWidth - NameColumnWidth(bCompact, Scale) - Shown.Pinned.Num() * TotalWidth;
    const float Width = FMath::Clamp(Room / FMath::Max(1, Shown.Scrolled.Num()), 44.f * Scale, 140.f * Scale);
    const TSharedRef<SVerticalBox> Names = SNew(SVerticalBox), Grid = SNew(SVerticalBox), Totals = SNew(SVerticalBox);
    for (int32 Row = HoleRow; Row < Card.Players.Num(); ++Row)
    {
        const float Height = (Row < 0 ? CourseRowHeight : GolferRowHeight) * Scale;
        const FLinearColor Base = Row == HoleRow ? White(0.07f) : Row < 0 ? White(0.03f) : GolferTint(Row);
        const FLinearColor Summary = Style.AccentColor.CopyWithNewOpacity(Row == HoleRow ? 0.16f : 0.08f);
        const FString Name = Row == HoleRow ? TEXT("HOLE") : Row == ParRow ? TEXT("PAR") : Row == DistanceRow ? TEXT("YARDS") : Card.Players[Row].Name;
        Names->AddSlot().AutoHeight()[NameCell(Row, Name, Height, Base)];
        const TSharedRef<SHorizontalBox> Cells = SNew(SHorizontalBox), Pinned = SNew(SHorizontalBox);
        for (const int32 Column : Shown.Scrolled)
            Cells->AddSlot().AutoWidth()[CellBox(Cell(Row, Column, Holes), Width, Height, Column < 0 ? Summary : Base, false)];
        for (const int32 Column : Shown.Pinned)
            Pinned->AddSlot().AutoWidth()[CellBox(Cell(Row, Column, Holes), TotalWidth, Height, Summary, false)];
        Grid->AddSlot().AutoHeight()[Cells];
        Totals->AddSlot().AutoHeight()[Pinned];
    }
    // The holes scroll sideways when they do not fit; otherwise the totals sit right after them.
    const TSharedRef<SWidget> Holed = SNew(SScrollBox).Orientation(Orient_Horizontal) + SScrollBox::Slot()[Grid];
    const TSharedRef<SHorizontalBox> Board = SNew(SHorizontalBox).Tag(TableTag);
    Board->AddSlot().AutoWidth()[Names];
    if (Shown.Scrolled.Num() * Width <= Room)
        Board->AddSlot().AutoWidth()[Holed];
    else
        Board->AddSlot().FillWidth(1)[Holed];
    Board->AddSlot().AutoWidth()[Totals];
    return Board;
}

TSharedRef<SWidget> SCourseScorecard::NameCell(int32 Row, const FString& Name, float Height, const FLinearColor& Base) const
{
    using namespace ScorecardDetail;
    const bool bPlayer = Row >= 0;
    // Mid-round, the accent marks the golfer whose turn it is.
    const bool bTurn = !bFinal && bPlayer && Row == Card.Active;
    const TSharedRef<SWidget> Label = Type(Name, bPlayer ? 15 : 13, bPlayer ? Style.TextColor : Style.LabelColor, true);
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(AccentWidth)[Tinted(bTurn ? Style.AccentColor : Base, SNullWidget::NullWidget)]]
        + SHorizontalBox::Slot().AutoWidth()[CellBox(Label, NameColumnWidth(bCompact, TextScale()), Height, Base, true)];
}

TSharedRef<SWidget> SCourseScorecard::Cell(int32 Row, int32 Column, const TArray<int32>& Holes) const
{
    using namespace ScorecardDetail;
    const int32 From = Column == InColumn ? HolesPerNine + 1 : Column > 0 ? Column : 1;
    const int32 To = Column == OutColumn ? HolesPerNine : Column > 0 ? Column : MAX_int32;
    if (Row == HoleRow)
    {
        const FString Label = Column == TotalColumn ? TEXT("Total") : Column == OutColumn ? TEXT("OUT") : Column == InColumn ? TEXT("IN") : FString::FromInt(Column);
        const bool bNow = !bFinal && Column == CurrentHole;
        return Type(Label, 14, bNow ? Style.AccentColor : Style.TextColor, true);
    }
    if (Row < 0)
    {
        int32 Sum = 0;
        for (const int32 Number : Holes)
        {
            if (Number >= From && Number <= To)
                Sum += Row == ParRow ? Pars.FindChecked(Number) : Info.Yards.FindRef(Number);
        }
        return Type(Sum ? FString::FromInt(Sum) : FString(TEXT("—")), 14, Style.LabelColor, Column < 0);
    }
    const FRoundFigures Figures = FCourseCard::Figures(Card.Players[Row], From, To);
    if (!Figures.Finished)
        return Type(TEXT("—"), 16, Style.LabelColor);
    // A hole is its strokes inside the standard mark; OUT, IN and Total add the score to par underneath.
    if (Column > 0)
        return Mark(Figures.Strokes, ScoreMark(Figures.Strokes, Figures.Par));
    const TSharedRef<SVerticalBox> Stack = SNew(SVerticalBox);
    Stack->AddSlot().AutoHeight().HAlign(HAlign_Center)[Type(FString::FromInt(Figures.Strokes), 18, Style.TextColor, true)];
    Stack->AddSlot().AutoHeight().HAlign(HAlign_Center)[Type(FOpenGolfHoleRound::ScoreToPar(Figures.Strokes, Figures.Par), 12, Style.LabelColor)];
    return Stack;
}

TSharedRef<SWidget> SCourseScorecard::Mark(int32 Strokes, EScoreMark Kind) const
{
    using namespace ScorecardDetail;
    TSharedRef<SWidget> Content = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[Type(FString::FromInt(Strokes), 17, Style.TextColor, true)];
    if (Kind != EScoreMark::None)
    {
        const bool bUnder = Kind == EScoreMark::Circle || Kind == EScoreMark::DoubleCircle;
        const FSlateBrush* Ring = bUnder ? &UnderParMark : &OverParMark;
        Content = SNew(SBorder).BorderImage(Ring).Padding(0)[Content];
        if (Kind == EScoreMark::DoubleCircle || Kind == EScoreMark::DoubleSquare)
            Content = SNew(SBorder).BorderImage(Ring).Padding(3)[Content];
    }
    const float Size = 32.f * TextScale();
    return SNew(SBox).WidthOverride(Size).HeightOverride(Size)[Content];
}

TSharedRef<SWidget> SCourseScorecard::BuildStats() const
{
    using namespace ScorecardDetail;
    // Laid out as the card: the same name column and golfer rows under one heading row, and a column per figure sharing
    // the rest of the card's width. Below the narrowest column the figures scroll sideways, as the card's holes do.
    const float Scale = TextScale();
    // Qualified: the menu's own names share this unity build.
    const int32 Count = static_cast<int32>(UE_ARRAY_COUNT(ScorecardDetail::StatColumns));
    const float Room = PanelWidth - 2 * PanelPadding - AccentWidth - NameColumnWidth(bCompact, Scale);
    const bool bFits = Room / Count >= MinStatColumnWidth * Scale;
    const float Width = bFits ? Room / Count : MinStatColumnWidth * Scale;
    const TSharedRef<SVerticalBox> Names = SNew(SVerticalBox), Grid = SNew(SVerticalBox);
    for (int32 Row = -1; Row < Card.Players.Num(); ++Row)
    {
        const bool bHeading = Row < 0;
        const float Height = (bHeading ? CourseRowHeight : GolferRowHeight) * Scale;
        const FLinearColor Base = bHeading ? White(0.07f) : GolferTint(Row);
        Names->AddSlot().AutoHeight()[NameCell(Row, bHeading ? FString() : Card.Players[Row].Name, Height, Base)];
        const FRoundFigures Figures = bHeading ? FRoundFigures() : FCourseCard::Figures(Card.Players[Row]);
        const TSharedRef<SHorizontalBox> Cells = SNew(SHorizontalBox);
        for (const FStatColumn& Column : ScorecardDetail::StatColumns)
        {
            const TSharedRef<SWidget> Content = bHeading ? Type(Column.Heading, 14, Style.TextColor, true) : FigureCell(Entry(Column.Kind, Figures), Style);
            Cells->AddSlot().AutoWidth()[CellBox(Content, Width, Height, Base, false)];
        }
        Grid->AddSlot().AutoHeight()[Cells];
    }
    const TSharedRef<SWidget> Figured = SNew(SScrollBox).Orientation(Orient_Horizontal) + SScrollBox::Slot()[Grid];
    const TSharedRef<SHorizontalBox> Table = SNew(SHorizontalBox).Tag(TableTag);
    Table->AddSlot().AutoWidth()[Names];
    if (bFits)
        Table->AddSlot().AutoWidth()[Figured];
    else
        Table->AddSlot().FillWidth(1)[Figured];
    return Table;
}

TSharedRef<SWidget> SCourseScorecard::BuildRankings() const
{
    using namespace ScorecardDetail;
    const float Scale = TextScale();
    const float BlockWidth = FMath::Min(PanelWidth - 2 * PanelPadding, 400.f * Scale);
    // Each category is a small table; they sit side by side where the panel is wide enough.
    const TSharedRef<SWrapBox> Blocks = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(32.f, 8.f));
    for (const FCategory& Category : ScorecardDetail::Categories)
    {
        const TSharedRef<SVerticalBox> Block = SNew(SVerticalBox);
        Block->AddSlot().AutoHeight().Padding(0, 10, 0, 6)[Type(Category.Name, MenuStyle::BodySize, Style.TextColor, true)];
        for (const FRanked& Row : Rank(Category, Card.Players))
        {
            const FString Place = Row.Rank ? FString::FromInt(Row.Rank) : FString(TEXT("—"));
            Block->AddSlot().AutoHeight()[Line()];
            // clang-format off
            Block->AddSlot().AutoHeight().Padding(0, 6)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [ SNew(SBox).WidthOverride(32.f * Scale)[Type(Place, MenuStyle::NavSize, Row.Rank == 1 ? Style.AccentColor : Style.LabelColor, true)] ]
                + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, 12, 0)[Type(Row.Name, MenuStyle::NavSize, Style.TextColor)]
                + SHorizontalBox::Slot().AutoWidth()[Type(Row.Figure.Text(), MenuStyle::NavSize, Style.TextColor, true)]
            ];
            // clang-format on
        }
        Blocks->AddSlot()[SNew(SBox).WidthOverride(BlockWidth)[Block]];
    }
    return Blocks;
}
