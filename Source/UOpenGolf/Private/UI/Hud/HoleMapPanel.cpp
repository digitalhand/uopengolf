// SPDX-License-Identifier: MIT
#include "UI/Hud/HoleMapPanel.h"
#include "Engine/World.h"
#include "HoleMap/HoleMapLabels.h"
#include "OpenFairwayBall.h"
#include "UI/Common/HudStatusGlyph.h"
#include "UI/Common/HudToolTip.h"
#include "UI/Hud/HoleMinimap.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SToolTip.h"
#include "Widgets/Text/STextBlock.h"

namespace HoleMapPanelDetail
{
    constexpr float HeaderHeight = 28.0f;
    constexpr float FooterHeight = 30.0f;
    /** Between the lie and its speed penalty. */
    constexpr float LieCutGap = 6.0f;
    /** Map tools: their size, their inset from the map's top left corner and the gap between them. */
    constexpr float MapToolSize = 24.0f;
    constexpr float MapToolInset = 6.0f;
    constexpr float MapToolGap = 4.0f;
    /** The corner of the map the two tools take up. */
    const FVector2f MapTools(MapToolInset + MapToolSize, MapToolInset + 2 * MapToolSize + MapToolGap);

    void SetIfChanged(FText& Text, const FString& Value)
    {
        if (!Text.ToString().Equals(Value, ESearchCase::CaseSensitive))
            Text = FText::FromString(Value);
    }
} // namespace HoleMapPanelDetail

void SHoleMapPanel::Construct(const FArguments& Args)
{
    Controller = Args._Controller;
    SetTag(TEXT("HoleMapPanel"));
    SetVisibility(TAttribute<EVisibility>::CreateSP(this, &SHoleMapPanel::GetPanelVisibility));
    Map = SNew(SHoleMinimap).Controller(Controller).Tools(HoleMapPanelDetail::MapTools);
    ResizeStyle = HudStyle::ToolbarButton().SetNormal(FSlateRoundedBoxBrush(HudStyle::MapPanelColor(), HudStyle::TileRadius));
    // Faint over the picture until hovered, so the tools never compete with the map.
    MapToolStyle = HudStyle::ToolbarButton()
        .SetNormal(FSlateRoundedBoxBrush(HudStyle::MapToolColor(), HudStyle::TileRadius))
        .SetHovered(FSlateRoundedBoxBrush(HudStyle::MapPanelColor(), HudStyle::TileRadius));
    Refresh();

    // clang-format off
    ChildSlot
    [
        // A soft band under the panel lifts it off the game view.
        SNew(SBorder).BorderImage(&ShadowBrush).Padding(FMargin(0, 0, 0, 2))
        [
            SNew(SBorder).BorderImage(&PanelBrush).Padding(1)
            [
                SNew(SBox).WidthOverride_Lambda([this] { return FOptionalSize(SHoleMinimap::Width * GetMapScale()); })
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()[ MakeHeader() ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBox).HeightOverride_Lambda([this] { return FOptionalSize(SHoleMinimap::Height * GetMapScale()); })
                        [
                            SNew(SOverlay)
                            + SOverlay::Slot()[ Map.ToSharedRef() ]
                            + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(HoleMapPanelDetail::MapToolInset)
                            [ MakeMapTools() ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight()[ MakeFooter() ]
                ]
            ]
        ]
    ];
    // clang-format on
}

TSharedRef<SWidget> SHoleMapPanel::MakeBar(FName WidgetTag, float Height, const TSharedRef<SWidget>& Left, const TSharedRef<SWidget>& Right)
{
    // clang-format off
    return SNew(SBox).Tag(WidgetTag).HeightOverride(Height).Padding(FMargin(9, 0))
        [
            SNew(SHorizontalBox).Visibility(EVisibility::HitTestInvisible)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[ Left ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[ Right ]
        ];
    // clang-format on
}

TSharedRef<SWidget> SHoleMapPanel::MakeHeader()
{
    // The hole and par are in the course heading; the header is the lie, its speed penalty beside it ("Rough −8%") and
    // its spin penalty on the right, both blank where the lie costs nothing.
    // clang-format off
    const TSharedRef<SWidget> LieAndCut = SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [
            SNew(STextBlock).Tag(TEXT("HoleMapLie")).Font(HudStyle::Font("Bold", 11)).ColorAndOpacity(HudStyle::TextColor()).Text_Lambda([this] { return Lie; })
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(HoleMapPanelDetail::LieCutGap, 0, 0, 0)
        [
            SNew(STextBlock).Tag(TEXT("HoleMapLieCut")).Font(HudStyle::Font("Bold", 11)).ColorAndOpacity(HudStyle::TextColor()).Text_Lambda([this] { return LieCut; })
        ];
    // clang-format on
    return MakeBar(TEXT("HoleMapHeader"), HoleMapPanelDetail::HeaderHeight, LieAndCut,
        SNew(STextBlock).Tag(TEXT("HoleMapSpinCut")).Font(HudStyle::Font("Regular", 9)).ColorAndOpacity(HudStyle::LabelColor()).Text_Lambda([this] { return SpinCut; }));
}

TSharedRef<SWidget> SHoleMapPanel::MakeFooter()
{
    // clang-format off
    return SNew(SBox).Tag(TEXT("HoleMapFooter")).HeightOverride(HoleMapPanelDetail::FooterHeight)
        [
            SNew(SHorizontalBox).Visibility(EVisibility::SelfHitTestInvisible)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2, 0, 0, 0)[ MakeResizeButton() ]
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(4, 0)
            [
                SNew(STextBlock).Font(HudStyle::Font("Regular", 9)).ColorAndOpacity(HudStyle::LabelColor())
                .Text(FText::FromString(TEXT("Elevation to pin"))).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 9, 0)
            [
                SNew(STextBlock).Font(HudStyle::Font("Bold", 12)).ColorAndOpacity(HudStyle::TextColor()).Text_Lambda([this] { return Elevation; })
            ]
        ];
    // clang-format on
}

TSharedRef<SWidget> SHoleMapPanel::MakeResizeButton()
{
    const TAttribute<FText> ResizeAction = TAttribute<FText>::CreateSP(this, &SHoleMapPanel::GetResizeAction);
    // clang-format off
    return SNew(SButton).Tag(TEXT("HoleMapResize")).ButtonStyle(&ResizeStyle).ContentPadding(FMargin(6)).IsFocusable(false)
        .ToolTip(HudToolTip::Make(ResizeAction))
#if WITH_ACCESSIBILITY
        .AccessibleText(ResizeAction)
#endif
        .OnClicked_Lambda([this]
        {
            bExpanded = !bExpanded;
            Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Prepass);
            return FReply::Handled();
        })
        [
            SNew(SHudStatusGlyph).Visibility(EVisibility::HitTestInvisible)
            .Kind_Lambda([this] { return bExpanded ? SHudStatusGlyph::EKind::Shrink : SHudStatusGlyph::EKind::Expand; })
        ];
    // clang-format on
}

TSharedRef<SWidget> SHoleMapPanel::MakeMapTools()
{
    // clang-format off
    return SNew(SVerticalBox).Tag(TEXT("HoleMapTools")).Visibility(EVisibility::SelfHitTestInvisible)
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, HoleMapPanelDetail::MapToolGap)
        [
            MakeMapTool(TEXT("HoleMapGreenGrid"), SHudStatusGlyph::EKind::GreenGrid,
                TAttribute<bool>::CreateSP(this, &SHoleMapPanel::IsGreenGridShown),
                TAttribute<FText>::CreateSP(this, &SHoleMapPanel::GetGreenGridAction),
                FSimpleDelegate::CreateSP(this, &SHoleMapPanel::ToggleGreenGrid))
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, HoleMapPanelDetail::MapToolGap)
        [
            MakeMapTool(TEXT("HoleMapHeatMap"), SHudStatusGlyph::EKind::HeatMap,
                TAttribute<bool>::CreateSP(this, &SHoleMapPanel::IsHeatMapShown),
                TAttribute<FText>::CreateSP(this, &SHoleMapPanel::GetHeatMapAction),
                FSimpleDelegate::CreateSP(this, &SHoleMapPanel::ToggleHeatMap))
        ];
    // clang-format on
}

TSharedRef<SWidget> SHoleMapPanel::MakeMapTool(FName WidgetTag, SHudStatusGlyph::EKind Kind, const TAttribute<bool>& IsOn,
    const TAttribute<FText>& Action, FSimpleDelegate OnClicked)
{
    // clang-format off
    return SNew(SBox).WidthOverride(HoleMapPanelDetail::MapToolSize).HeightOverride(HoleMapPanelDetail::MapToolSize)
        [
            SNew(SButton).Tag(WidgetTag).ButtonStyle(&MapToolStyle).ContentPadding(FMargin(0)).IsFocusable(false)
            .HAlign(HAlign_Center).VAlign(VAlign_Center)
            .ToolTip(HudToolTip::Make(Action))
#if WITH_ACCESSIBILITY
            .AccessibleText(Action)
#endif
            .OnClicked_Lambda([OnClicked]
            {
                OnClicked.ExecuteIfBound();
                return FReply::Handled();
            })
            [
                SNew(SHudStatusGlyph).Visibility(EVisibility::HitTestInvisible).Kind(Kind)
                .Color_Lambda([IsOn] { return IsOn.Get(false) ? HudStyle::AccentColor() : HudStyle::LabelColor().CopyWithNewOpacity(0.7f); })
            ]
        ];
    // clang-format on
}

AUOpenGolfGameMode* SHoleMapPanel::GetMode() const
{
    const UWorld* World = Controller.IsValid() ? Controller->GetWorld() : nullptr;
    return World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
}

bool SHoleMapPanel::IsGreenGridShown() const
{
    const AUOpenGolfGameMode* Mode = GetMode();
    return Mode && Mode->IsGreenGridShown();
}

FText SHoleMapPanel::GetGreenGridAction() const
{
    return IsGreenGridShown() ? NSLOCTEXT("HoleMap", "HideGreenGrid", "Hide green grid")
        : NSLOCTEXT("HoleMap", "ShowGreenGrid", "Show green grid");
}

void SHoleMapPanel::ToggleGreenGrid()
{
    if (AUOpenGolfGameMode* Mode = GetMode())
        Mode->SetGreenGridShown(!Mode->IsGreenGridShown());
}

bool SHoleMapPanel::IsHeatMapShown() const
{
    return Map.IsValid() && Map->IsHeatMapShown();
}

FText SHoleMapPanel::GetHeatMapAction() const
{
    return IsHeatMapShown() ? NSLOCTEXT("HoleMap", "HideHeatMap", "Hide green heat map")
        : NSLOCTEXT("HoleMap", "ShowHeatMap", "Show green heat map");
}

void SHoleMapPanel::ToggleHeatMap()
{
    if (Map.IsValid())
        Map->SetHeatMapShown(!Map->IsHeatMapShown());
}

FText SHoleMapPanel::GetResizeAction() const
{
    return bExpanded ? NSLOCTEXT("HoleMap", "RestoreSize", "Restore minimap size")
        : NSLOCTEXT("HoleMap", "Expand", "Enlarge minimap");
}

EVisibility SHoleMapPanel::GetPanelVisibility() const
{
    // The Test shots panel opens in this corner, so the map steps aside until it closes. Hidden, not Collapsed, as for the map.
    if (Controller.IsValid() && Controller->IsReplayPanelOpen())
        return EVisibility::Hidden;
    return Map.IsValid() ? Map->GetMapVisibility() : EVisibility::Hidden;
}

void SHoleMapPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
    SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
    Refresh();
}

FReply SHoleMapPanel::OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event)
{
    // The map handles its own clicks; a left click on the header or footer stops here rather than placing the ball.
    return Event.GetEffectingButton() == EKeys::LeftMouseButton ? FReply::Handled() : FReply::Unhandled();
}

FReply SHoleMapPanel::OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
    // The second click of a double-click comes here, not to OnMouseButtonDown; the game would read it as a press.
    return OnMouseButtonDown(Geometry, Event);
}

void SHoleMapPanel::Refresh()
{
    using namespace HoleMapPanelDetail;
    const AUOpenGolfGameMode* Mode = GetMode();
    const AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Range || !Ball)
        return;

    const FVector Location = Ball->GetActorLocation();
    // In the air the header keeps the lie and penalties the shot was hit with; it reads the ground again once the ball
    // is down. A club change at rest shows at once: the putter clears the penalty.
    if (Ball->GetBallState() != EOpenFairwayBallState::Flight)
    {
        SetIfChanged(Lie, HoleMapLabels::LieText(Ball->IsHoled(), Mode->IsBallOnTee(), Ball->GetResult().Surface));
        const FOpenGolfLieCut Cut = Mode->GetLieCut();
        SetIfChanged(LieCut, OpenGolfPlay::LieCutLabel(Cut));
        SetIfChanged(SpinCut, OpenGolfPlay::SpinCutLabel(Cut));
    }

    // Measured on the sampled ground at both ends, so a flat green reads level rather than a stray inch.
    const FHoleMapField& Heights = Range->GetHoleMapHeights();
    const double DeltaM = (Heights.At(FVector2D(Mode->GetCupLocation())) - Heights.At(FVector2D(Location))) / 100.0;
    SetIfChanged(Elevation, Ball->IsMoving() || Ball->IsHoled() || !Heights.IsValid() || !Mode->HasCupInPlay() ? FString(TEXT("—"))
        : HoleMapLabels::ElevationText(DeltaM, HoleMapLabels::MetricHeights()));
}
