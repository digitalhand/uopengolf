// SPDX-License-Identifier: MIT
#include "UI/Menu/CourseLoadingScreen.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/Texture2D.h"
#include "OpenGolfSettings.h"
#include "Styling/CoreStyle.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/MenuStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

const FName SCourseLoadingScreen::WidgetTag(TEXT("CourseLoading"));

namespace
{
    /** The course name, as large as the home page's headline. */
    constexpr int32 NameSize = 54;
    constexpr float BarHeight = 6.0f;
    constexpr float DotSize = 8.0f;
    /** How fast the bar catches up with a finished stage (1/s). */
    constexpr float FillSpeed = 6.0f;
    constexpr int32 MonitorStates = static_cast<int32>(ELaunchMonitorConnectionState::Ready) + 1;
} // namespace

void SCourseLoadingScreen::Construct(const FArguments& Args)
{
    State = Args._State;
    if (State)
        Shown = State->Get();
    bReducedMotion = GolfSettings::Get().ReducedMotion != 0;
    const FCourseLoadInfo& Info = Args._Info;
    FirstHole = Info.FirstHole;
    UpdatePreparingStatus();
    for (int32 Index = 0; Index <= CourseLoad::StageCount; ++Index)
    {
        StatusTexts.Add(CourseLoad::StatusText(static_cast<ECourseLoadStage>(Index), Info.FirstHole));
        StepTexts.Add(CourseLoad::StepText(static_cast<ECourseLoadStage>(Index)));
    }
    for (int32 Index = 0; Index < MonitorStates; ++Index)
    {
        MonitorTexts.Add(CourseLoad::MonitorText(static_cast<ELaunchMonitorConnectionState>(Index)));
        MonitorColors.Add(HudStyle::StateColor(static_cast<ELaunchMonitorConnectionState>(Index)));
    }

    // The card is drawn as a rounded box, which rounds the picture's corners too.
    if (Info.Preview)
    {
        PreviewBrush.SetResourceObject(Info.Preview);
        PreviewBrush.ImageSize = FVector2D(CardWidth, CardHeight);
        PreviewBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
        PreviewBrush.OutlineSettings = FSlateBrushOutlineSettings(MenuStyle::ControlRadius);
    }
    CardEdge = FSlateRoundedBoxBrush(FLinearColor::Transparent, MenuStyle::ControlRadius, FLinearColor(1, 1, 1, 0.12f), MenuStyle::OutlineWidth);
    Dot = FSlateRoundedBoxBrush(FLinearColor::White, DotSize * 0.5f);
    BarStyle = FCoreStyle::Get().GetWidgetStyle<FProgressBarStyle>("ProgressBar");
    BarStyle.SetBackgroundImage(FSlateRoundedBoxBrush(FLinearColor(1, 1, 1, 0.06f), BarHeight * 0.5f));
    BarStyle.SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White, BarHeight * 0.5f));
    const FLinearColor Accent = HudStyle::AccentColor();

    const FLinearColor TextColor = HudStyle::TextColor();
    const FLinearColor LabelColor = HudStyle::LabelColor();
    FSlateFontInfo KickerFont = HudStyle::Font("Bold", MenuStyle::HelpSize);
    KickerFont.LetterSpacing = 160;
    SetTag(WidgetTag);
    SetRenderOpacity(Shown.Opacity);
    // clang-format off
    ChildSlot
    [
        SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(HudStyle::LaunchTileColor()).Padding(32)
        [
            SNew(SOverlay)
            + SOverlay::Slot().VAlign(VAlign_Center).Padding(48, 0)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, 48, 0)
                [
                    SNew(SBox).MaxDesiredWidth(640)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock).Font(KickerFont).ColorAndOpacity(HudStyle::AccentColor())
                            .Text(NSLOCTEXT("CourseLoading", "Kicker", "COURSE ROUND"))
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
                        [
                            SNew(STextBlock).Font(HudStyle::Font("Bold", NameSize)).ColorAndOpacity(TextColor).Text(Info.Name)
                            .AutoWrapText(true).Tag(TEXT("CourseLoadingName"))
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 40)
                        [
                            SNew(STextBlock).Font(HudStyle::Font("Regular", MenuStyle::BodySize)).ColorAndOpacity(LabelColor).Text(Info.Detail)
                            .Tag(TEXT("CourseLoadingDetail"))
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(SBox).HeightOverride(BarHeight)
                            [
                                SNew(SOverlay)
                                + SOverlay::Slot()
                                [
                                    SNew(SProgressBar).Style(&BarStyle).FillColorAndOpacity(Accent)
                                    .Percent_Lambda([this]() { return TOptional<float>(Fill); })
                                ]
                                + SOverlay::Slot()
                                [
                                    // A quarter-width segment travels between two flexible spacers.
                                    SNew(SHorizontalBox)
                                    .Visibility_Lambda([this]() { return GetPercent().IsSet() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
                                    + SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([this]() { return 3.0f * SweepPosition; }))
                                    [ SNew(SSpacer) ]
                                    + SHorizontalBox::Slot().FillWidth(1)
                                    [ SNew(SImage).Image(&BarStyle.FillImage).ColorAndOpacity(Accent) ]
                                    + SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([this]() { return 3.0f * (1.0f - SweepPosition); }))
                                    [ SNew(SSpacer) ]
                                ]
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0, 12, 0, 0)
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1)
                            [
                                SNew(STextBlock).Font(HudStyle::Font("Regular", MenuStyle::NavSize)).ColorAndOpacity(TextColor)
                                .Text(this, &SCourseLoadingScreen::GetStatus).Tag(TEXT("CourseLoadingStatus"))
                            ]
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                            [
                                SNew(STextBlock).Font(HudStyle::Font("Regular", MenuStyle::SmallSize)).ColorAndOpacity(LabelColor)
                                .Text(this, &SCourseLoadingScreen::GetStep)
                            ]
                        ]
                    ]
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(SBox).WidthOverride(CardWidth).HeightOverride(CardHeight).Tag(TEXT("CourseLoadingCard"))
                    .Visibility(Info.Preview ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
                    [
                        SNew(SOverlay)
                        + SOverlay::Slot()[SNew(SImage).Image(&PreviewBrush)]
                        + SOverlay::Slot()[SNew(SImage).Image(&CardEdge)]
                    ]
                ]
            ]
            + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(48, 0, 0, 8)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
                [
                    SNew(SBox).WidthOverride(DotSize).HeightOverride(DotSize)
                    [
                        SNew(SImage).Image(&Dot).ColorAndOpacity_Lambda([this]
                        {
                            return FSlateColor(MonitorColors[FMath::Clamp(static_cast<int32>(Shown.Monitor), 0, MonitorStates - 1)]);
                        })
                    ]
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock).Font(HudStyle::Font("Regular", MenuStyle::SmallSize)).ColorAndOpacity(LabelColor)
                    .Text(this, &SCourseLoadingScreen::GetMonitor).Tag(TEXT("CourseLoadingMonitor"))
                ]
            ]
        ]
    ];
    // clang-format on
}

void SCourseLoadingScreen::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
    SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
    if (State)
        Shown = State->Get();
    UpdatePreparingStatus();
    if (Shown.Stage == ECourseLoadStage::Map)
    {
        // MoviePlayer advances Slate time even while game frames are blocked in LoadMap.
        const double Elapsed = Shown.MapStart > 0.0 ? FMath::Max(0.0, InCurrentTime - Shown.MapStart) : 0.0;
        if (!bReducedMotion)
            SweepPosition = 0.5f - 0.5f * FMath::Cos(UE_DOUBLE_PI * Elapsed);
        const int32 Seconds = FMath::FloorToInt(Elapsed);
        if (Seconds != ElapsedSeconds)
        {
            ElapsedSeconds = Seconds;
            if (Seconds >= 3)
                TimedStep = FText::Format(INVTEXT("{0} · {1}s"), StepTexts[0], Seconds);
        }
    }
    // The level's share fills at once when it has loaded (the marquee stood for it); later stages ease in.
    const float Target = CourseLoad::FractionBefore(Shown.Stage);
    const float Loaded = Shown.Stage == ECourseLoadStage::Map ? 0.0f : CourseLoad::FractionBefore(ECourseLoadStage::Hole);
    Fill = bReducedMotion ? Target : FMath::Max(Loaded, FMath::FInterpTo(Fill, Target, InDeltaTime, FillSpeed));
    SetRenderOpacity(Shown.Opacity);
}

TOptional<float> SCourseLoadingScreen::GetPercent() const
{
    // Nothing reports progress while the level loads, so the bar moves without claiming any; still under Reduced motion.
    if (Shown.Stage == ECourseLoadStage::Map)
        return bReducedMotion ? TOptional<float>(0.0f) : TOptional<float>();
    return Fill;
}

void SCourseLoadingScreen::UpdatePreparingStatus()
{
    // The subsystem replaces the list only when it changes, so an identity check is enough.
    if (Shown.Preparing.IsEmpty() || (Shown.Stage == PreparingStage && Shown.Preparing.IdenticalTo(PreparingFor)))
        return;
    PreparingStage = Shown.Stage;
    PreparingFor = Shown.Preparing;
    PreparingStatus = CourseLoad::StatusText(Shown.Stage, FirstHole, Shown.Preparing);
}

FText SCourseLoadingScreen::GetStatus() const
{
    if (Shown.Stage == ECourseLoadStage::Map && !Shown.MapStatus.IsEmpty())
        return Shown.MapStatus;
    if (!Shown.Preparing.IsEmpty())
        return PreparingStatus;
    return StatusTexts[FMath::Clamp(static_cast<int32>(Shown.Stage), 0, CourseLoad::StageCount)];
}

FText SCourseLoadingScreen::GetStep() const
{
    if (Shown.Stage == ECourseLoadStage::Map && ElapsedSeconds >= 3)
        return TimedStep;
    return StepTexts[FMath::Clamp(static_cast<int32>(Shown.Stage), 0, CourseLoad::StageCount)];
}

FText SCourseLoadingScreen::GetMonitor() const
{
    return MonitorTexts[FMath::Clamp(static_cast<int32>(Shown.Monitor), 0, MonitorStates - 1)];
}
