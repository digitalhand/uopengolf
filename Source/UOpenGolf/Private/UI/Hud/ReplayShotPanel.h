// SPDX-License-Identifier: MIT
#pragma once

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/SlateTypes.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/MenuStyle.h"
#include "Widgets/SCompoundWidget.h"

class AUOpenGolfPlayerController;
class SEditableTextBox;
template <typename OptionType>
class SComboBox;

/**
 * Local range controls; presets and the custom shot still enter through the launch-monitor boundary. A HUD tile at the
 * bottom left opens the Test shots panel in its place, in the HUD panels' look. Custom shows five values (speed in the
 * player's units, launch, direction, spin, axis), each with a slider for quick changes and a box for an exact number;
 * they start from the selected preset, and Straight shot puts in a basic straight one.
 */
class SReplayShotPanel : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SReplayShotPanel) {}
    SLATE_ARGUMENT(TWeakObjectPtr<AUOpenGolfPlayerController>, Controller)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
    virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
    virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;

    /** The custom shot's fields: 0 speed, 1 launch angle, 2 direction, 3 total spin, 4 spin axis. */
    static constexpr int32 CustomFieldCount = 5;
    /** The Slate tag of a custom field's text box. */
    static FName CustomFieldTag(int32 Field);
    /** The Slate tag of a custom field's slider. */
    static FName CustomSliderTag(int32 Field);

    static constexpr float PanelWidth = 340.0f;
    /** The panel slides up, and back down, over this long, as the wind panel does. */
    static constexpr float SlideSeconds = 0.15f;

private:
    TSharedRef<SWidget> MakePanel();
    TSharedRef<SWidget> MakeFieldRow(int32 Field);
    FText SelectedName() const;
    bool IsLaunchMonitorConnected() const;
    bool IsCustom() const;
    /** True while a custom field holds keyboard focus. */
    bool IsEditingField() const;
    FReply HitShot();
    /** The stored custom value of Field as it is shown: speed in the player's units, angles in degrees, spin in rpm. */
    FText FieldText(int32 Field) const;
    /** Stores Text in Field if it is a number (limited to what the launch monitor accepts), then shows the stored value. */
    void CommitField(int32 Field, const FText& Text);
    /** The stored custom value of Field: speed in m/s, angles in degrees, spin in rpm. */
    float GetStoredValue(int32 Field) const;
    /** Stores Value (in GetStoredValue's units) in Field; SetCustomShot applies the launch-monitor limits. */
    void SetStoredValue(int32 Field, double Value);

    TWeakObjectPtr<AUOpenGolfPlayerController> Controller;
    TArray<TSharedPtr<FString>> Options;
    TSharedPtr<SComboBox<TSharedPtr<FString>>> ShotList;
    TSharedPtr<SEditableTextBox> Fields[CustomFieldCount];
    /** How far the panel is out, from 0 (closed) to 1. */
    float Openness = 0.0f;

    // Styles and brushes outlive the widgets that draw them.
    FButtonStyle TileButton;
    FButtonStyle IconButton;
    FButtonStyle CompactButton;
    FButtonStyle HitButton;
    FEditableTextBoxStyle FieldStyle;
    FLinearColor HitLabelColor;
    FSlateRoundedBoxBrush PanelBrush{HudStyle::MapPanelColor(), HudStyle::TileRadius + 2.0f, HudStyle::MapEdgeColor(), 1.0f};
    FSlateRoundedBoxBrush ShadowBrush{HudStyle::MapShadowColor(), HudStyle::TileRadius + 3.0f};
    /** Over the Custom button while the custom shot is selected. */
    FSlateRoundedBoxBrush ActiveOutline{FLinearColor::Transparent, MenuStyle::ControlRadius, HudStyle::AccentColor(), 1.0f};
};
