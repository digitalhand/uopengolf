// SPDX-License-Identifier: MIT
#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "UI/Common/HudStatusGlyph.h"
#include "UI/Common/HudStyle.h"
#include "Widgets/SCompoundWidget.h"

class AUOpenGolfGameMode;
class AUOpenGolfPlayerController;
class SHoleMinimap;

/**
 * The HUD's hole map, bottom left: a header naming the lie with, in a course round, what it takes off the shot ("Rough
 * −8%" and "Spin −25%"), the map (SHoleMinimap), and a footer with the pin's elevation above or below the ball in feet
 * and inches. Left clicks and double-clicks on the header and footer are absorbed so
 * they never place the ball in the world behind them; other buttons pass through, as on the map. A corner button
 * in the footer toggles the map's size. Map tools sit in a column down the map's left edge, top first: small toggles
 * that dim when off (the green grid, then the green heat map). Hidden with the map until the range has a picture, and
 * while the Test shots panel is open in the same corner.
 */
class SHoleMapPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SHoleMapPanel) {}
    SLATE_ARGUMENT(TWeakObjectPtr<AUOpenGolfPlayerController>, Controller)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
    virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
    virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

private:
    EVisibility GetPanelVisibility() const;
    /** A fixed-height row of the panel, tagged for tests: Left fills, Right takes its own width. */
    static TSharedRef<SWidget> MakeBar(FName WidgetTag, float Height, const TSharedRef<SWidget>& Left, const TSharedRef<SWidget>& Right);
    TSharedRef<SWidget> MakeHeader();
    TSharedRef<SWidget> MakeFooter();
    TSharedRef<SWidget> MakeResizeButton();
    /** The column of map tools on the map's left edge; clicks between and below them reach the map. */
    TSharedRef<SWidget> MakeMapTools();
    /** One map tool: a small button with Kind's icon, in the accent colour while IsOn; Action names what a click does. */
    TSharedRef<SWidget> MakeMapTool(FName WidgetTag, SHudStatusGlyph::EKind Kind, const TAttribute<bool>& IsOn,
        const TAttribute<FText>& Action, FSimpleDelegate OnClicked);
    float GetMapScale() const { return bExpanded ? 1.5f : 1.0f; }
    FText GetResizeAction() const;
    AUOpenGolfGameMode* GetMode() const;
    bool IsGreenGridShown() const;
    FText GetGreenGridAction() const;
    void ToggleGreenGrid();
    bool IsHeatMapShown() const;
    FText GetHeatMapAction() const;
    void ToggleHeatMap();
    /** Rebuilds the header and footer text when what it shows has changed. */
    void Refresh();

    TWeakObjectPtr<AUOpenGolfPlayerController> Controller;
    TSharedPtr<SHoleMinimap> Map;
    FSlateRoundedBoxBrush PanelBrush{HudStyle::MapPanelColor(), HudStyle::TileRadius + 2.0f, HudStyle::MapEdgeColor(), 1.0f};
    FSlateRoundedBoxBrush ShadowBrush{HudStyle::MapShadowColor(), HudStyle::TileRadius + 3.0f};
    FButtonStyle ResizeStyle;
    FButtonStyle MapToolStyle;
    bool bExpanded = false;

    FText Lie, LieCut, SpinCut, Elevation;
};
