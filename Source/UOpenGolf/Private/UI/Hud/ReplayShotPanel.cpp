// SPDX-License-Identifier: MIT
#include "UI/Hud/ReplayShotPanel.h"
#include "OpenFairway/Units.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "InputCoreTypes.h"
#include "OpenGolfSettings.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Styling/StyleDefaults.h"
#include "UI/Common/HeldText.h"
#include "UI/Common/HudScale.h"
#include "UI/Common/HudSlider.h"
#include "UI/Common/HudStatusGlyph.h"
#include "UI/Common/HudToolTip.h"
#include "UOpenGolfPlayerController.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace ReplayShotPanelDetail
{
    const TCHAR* const CustomLabel = TEXT("Custom shot");
    const TCHAR* const FieldLabels[SReplayShotPanel::CustomFieldCount] = {
        TEXT("Ball speed"), TEXT("Launch angle"), TEXT("Direction"), TEXT("Total spin"), TEXT("Spin axis")};

    constexpr float PanelPadding = 12.0f;
    constexpr float LabelWidth = 78.0f;
    constexpr float FieldWidth = 64.0f;
    constexpr float UnitWidth = 30.0f;
    constexpr float RowGap = 6.0f;
    /** The panel starts this far down, over the closed button, as it slides out. */
    constexpr float SlideDistance = 10.0f;
    const FMargin CompactPadding(10, 5);

    /**
     * A slider's span in the stored units (speed in m/s), covering everyday shots; a typed value can still go up to the
     * launch-monitor limits, with the thumb resting at the end. Signed values fill from 0, so left and right read apart.
     */
    struct FSliderSpan
    {
        float Min;
        float Max;
        float Step;
        bool bSigned;
    };
    constexpr FSliderSpan SliderSpans[SReplayShotPanel::CustomFieldCount] = {
        {0.0f, 90.0f, 0.0f, false},     // About 200 mph; the slider rounds to a whole speed unit itself.
        {0.0f, 60.0f, 0.5f, false},
        {-20.0f, 20.0f, 0.5f, true},
        {0.0f, 12000.0f, 50.0f, false},
        {-45.0f, 45.0f, 0.5f, true}};

    /** Up to two decimals, without trailing zeros, so a typed value reads back as typed. */
    FString Number(double Value)
    {
        return FString::SanitizeFloat(FMath::RoundToDouble(Value * 100.0) / 100.0, 0);
    }

    TSharedRef<STextBlock> Label(const FString& Text)
    {
        return SNew(STextBlock).Font(HudStyle::Font("Regular", 9)).ColorAndOpacity(HudStyle::LabelColor()).Text(FText::FromString(Text));
    }
} // namespace ReplayShotPanelDetail

FName SReplayShotPanel::CustomFieldTag(int32 Field)
{
    static const TCHAR* const Tags[CustomFieldCount] = {
        TEXT("CustomShotSpeed"), TEXT("CustomShotLaunch"), TEXT("CustomShotDirection"), TEXT("CustomShotSpin"), TEXT("CustomShotAxis")};
    return Field >= 0 && Field < CustomFieldCount ? FName(Tags[Field]) : NAME_None;
}

FName SReplayShotPanel::CustomSliderTag(int32 Field)
{
    static const TCHAR* const Tags[CustomFieldCount] = {TEXT("CustomShotSpeedSlider"), TEXT("CustomShotLaunchSlider"),
        TEXT("CustomShotDirectionSlider"), TEXT("CustomShotSpinSlider"), TEXT("CustomShotAxisSlider")};
    return Field >= 0 && Field < CustomFieldCount ? FName(Tags[Field]) : NAME_None;
}

void SReplayShotPanel::Construct(const FArguments& Args)
{
    using namespace ReplayShotPanelDetail;
    Controller = Args._Controller;
    SetTag(TEXT("TestShotControls"));
    // The panel spans the viewport over the play controls: only its button and open panel take clicks.
    SetVisibility(TAttribute<EVisibility>::CreateLambda([this]{return Controller.IsValid() && Controller->IsMainMenuOpen() ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible;}));
    for (const FString& Name : UOpenLaunchMonitorSubsystem::GetReplayShotNames())
    {
        Options.Add(MakeShared<FString>(Name));
    }

    // The closed button is a HUD tile; the icon button has no background until hovered, like the toolbar's.
    TileButton = HudStyle::ToolbarButton().SetNormal(FSlateRoundedBoxBrush(HudStyle::TileColor(), HudStyle::TileRadius));
    IconButton = HudStyle::ToolbarButton();
    const FOpenGolfAccountStyle Menu = MenuStyle::Make();
    CompactButton = Menu.Button;
    CompactButton.SetNormalPadding(CompactPadding).SetPressedPadding(CompactPadding);
    HitButton = Menu.PrimaryButton;
    HitButton.SetNormalPadding(CompactPadding).SetPressedPadding(CompactPadding);
    HitLabelColor = Menu.PrimaryLabelColor;
    FieldStyle = MenuStyle::TextField();
    FieldStyle.SetPadding(FMargin(6, 3)).SetFont(HudStyle::Font("Bold", 10));

    auto CanShow = [this] { return Controller.IsValid() && Controller->CanUseManualShots(); };
    // clang-format off
    ChildSlot
    [
        SNew(SDPIScaler).DPIScale_Lambda([this] { return HudScale::Readable(Controller.IsValid() ? Controller->GetWorld() : nullptr); })
        [
            SNew(SOverlay)
            + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(HudStyle::Edge, 0, HudStyle::Edge, HudScale::BottomPanelGap)
            [
                SNew(SButton).ButtonStyle(&TileButton).ContentPadding(FMargin(12, 8)).IsFocusable(true)
                // Test shots are for playing without a launch monitor; the button returns once the panel has slid away.
                .Visibility_Lambda([this, CanShow] { return CanShow() && !Controller->IsReplayPanelOpen() && Openness <= 0.0f && !IsLaunchMonitorConnected() ? EVisibility::Visible : EVisibility::Collapsed; })
                .OnClicked_Lambda([this] { if (Controller.IsValid()) Controller->SetReplayPanelOpen(true); return FReply::Handled(); })
                [
                    SNew(STextBlock).Font(HudStyle::Font("Regular", 10)).ColorAndOpacity(HudStyle::TextColor())
                    .ShadowOffset(FVector2D(1, 1)).ShadowColorAndOpacity(HudStyle::ShadowColor)
                    .Text(FText::FromString(TEXT("Test shots [P]   |   Hit [H]")))
                ]
            ]
            + SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(HudStyle::Edge, 0, HudStyle::Edge, HudScale::BottomPanelGap)
            [
                SNew(SBox).WidthOverride(PanelWidth)
                .Visibility_Lambda([this, CanShow] { return CanShow() && Openness > 0.0f ? EVisibility::Visible : EVisibility::Collapsed; })
                .IsEnabled_Lambda([this, CanShow] { return CanShow() && Controller->IsReplayPanelOpen(); })
                .RenderTransform_Lambda([this]
                {
                    return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FVector2f(0.0f, SlideDistance * (1.0f - FMath::Sin(Openness * UE_HALF_PI)))));
                })
                [
                    // A soft band under the panel lifts it off the game view, as under the hole map.
                    SNew(SBorder).BorderImage(&ShadowBrush).Padding(FMargin(0, 0, 0, 2))
                    .ColorAndOpacity_Lambda([this] { return FLinearColor(1, 1, 1, Openness); })
                    .BorderBackgroundColor_Lambda([this] { return FSlateColor(FLinearColor(1, 1, 1, Openness)); })
                    // The panel takes its own clicks, so none fall through to the ground under it.
                    .OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })
                    [
                        SNew(SBorder).BorderImage(&PanelBrush).Padding(FMargin(PanelPadding, 8, PanelPadding, PanelPadding))
                        .BorderBackgroundColor_Lambda([this] { return FSlateColor(FLinearColor(1, 1, 1, Openness)); })
                        [ MakePanel() ]
                    ]
                ]
            ]
        ]
    ];
    // clang-format on
}

TSharedRef<SWidget> SReplayShotPanel::MakePanel()
{
    using namespace ReplayShotPanelDetail;
    const FSlateFontInfo ButtonFont = HudStyle::Font("Regular", 10);
    const TAttribute<FText> CloseAction = FText::FromString(TEXT("Close [P]"));
    TSharedRef<SVerticalBox> CustomRows = SNew(SVerticalBox);
    for (int32 Field = 0; Field < CustomFieldCount; ++Field)
        CustomRows->AddSlot().AutoHeight().Padding(0, 0, 0, RowGap)[MakeFieldRow(Field)];
    // clang-format off
    CustomRows->AddSlot().AutoHeight().Padding(0, 2, 0, 0)
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0, 0, MenuStyle::ButtonGap, 0)
        [
            SNew(STextBlock).Font(HudStyle::Font("Regular", 9)).ColorAndOpacity(HudStyle::LabelColor()).AutoWrapText(true)
            .Text(FText::FromString(TEXT("Negative direction or axis is left, positive is right.")))
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [
            SNew(SButton).ButtonStyle(&CompactButton).IsFocusable(true)
            .OnClicked_Lambda([this] { if (Controller.IsValid()) Controller->ResetCustomShot(); return FReply::Handled(); })
            [ SNew(STextBlock).Font(ButtonFont).ColorAndOpacity(HudStyle::TextColor()).Text(FText::FromString(TEXT("Straight shot"))) ]
        ]
    ];

    return SNew(SVerticalBox)
        // Header: the title and a close icon, as the HUD panels have.
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
            [
                SNew(STextBlock).Font(HudStyle::Font("Bold", 11)).ColorAndOpacity(HudStyle::TextColor())
                .ShadowOffset(FVector2D(1, 1)).ShadowColorAndOpacity(HudStyle::ShadowColor).Text(FText::FromString(TEXT("Test shots")))
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SButton).ButtonStyle(&IconButton).ContentPadding(FMargin(6)).IsFocusable(true)
                .ToolTip(HudToolTip::Make(CloseAction))
#if WITH_ACCESSIBILITY
                .AccessibleText(CloseAction)
#endif
                .OnClicked_Lambda([this] { if (Controller.IsValid()) Controller->SetReplayPanelOpen(false); return FReply::Handled(); })
                [ SNew(SHudStatusGlyph).Kind(SHudStatusGlyph::EKind::Close).Visibility(EVisibility::HitTestInvisible) ]
            ]
        ]
        // The preset list, and Custom beside it, outlined in the accent while it is the shot H hits.
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).Padding(0, 0, MenuStyle::ButtonGap, 0)
            [
                SAssignNew(ShotList, SComboBox<TSharedPtr<FString>>)
                .OptionsSource(&Options).MaxListHeight(210).ButtonStyle(&CompactButton).ForegroundColor(HudStyle::TextColor())
                .OnComboBoxOpening_Lambda([this]
                {
                    if (!Controller.IsValid())
                        return;
                    // The custom shot has no entry in the list, so any preset picked there is a change.
                    if (Controller->IsCustomShotSelected())
                        ShotList->ClearSelection();
                    else if (Options.IsValidIndex(Controller->GetSelectedReplayShot()))
                        ShotList->SetSelectedItem(Options[Controller->GetSelectedReplayShot()]);
                })
                .OnGenerateWidget_Lambda([ButtonFont](TSharedPtr<FString> Item) { return SNew(STextBlock).Font(ButtonFont).Text(FText::FromString(*Item)); })
                // A cleared selection passes no item, which selects nothing.
                .OnSelectionChanged_Lambda([this](TSharedPtr<FString> Item, ESelectInfo::Type) { if (Controller.IsValid()) Controller->SelectReplayShot(Options.IndexOfByKey(Item)); })
                [
                    SNew(STextBlock).Font(ButtonFont).ColorAndOpacity(HudStyle::TextColor()).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                    .Text(this, &SReplayShotPanel::SelectedName)
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(SOverlay)
                + SOverlay::Slot()
                [
                    SNew(SButton).ButtonStyle(&CompactButton).IsFocusable(true).VAlign(VAlign_Center)
                    .OnClicked_Lambda([this] { if (Controller.IsValid()) Controller->SelectCustomShot(); return FReply::Handled(); })
                    [
                        SNew(STextBlock).Font(ButtonFont).Text(FText::FromString(TEXT("Custom")))
                        .ColorAndOpacity_Lambda([this] { return FSlateColor(IsCustom() ? HudStyle::AccentColor() : HudStyle::TextColor()); })
                    ]
                ]
                + SOverlay::Slot()
                [
                    SNew(SBorder).Visibility(EVisibility::HitTestInvisible).Padding(0)
                    .BorderImage_Lambda([this] { return IsCustom() ? static_cast<const FSlateBrush*>(&ActiveOutline) : FStyleDefaults::GetNoBrush(); })
                ]
            ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
        [
            SNew(STextBlock).Font(ButtonFont).ColorAndOpacity(HudStyle::LabelColor()).AutoWrapText(true)
            .Visibility_Lambda([this] { return IsCustom() ? EVisibility::Collapsed : EVisibility::Visible; })
            .Text_Lambda([this, Held = FHeldText()]() mutable { FString Description = Controller.IsValid() ? UOpenLaunchMonitorSubsystem::GetReplayShotDescription(Controller->GetSelectedReplayShot()) : FString();
                int32 SpeedEnd; if (Description.FindChar(TCHAR('|'), SpeedEnd))
                    Description = GolfSettings::Speed(FCString::Atof(*Description) * OpenFairway::MpsPerMph) + TEXT("   ") + Description.Mid(SpeedEnd);
                return Held.Get(Description); })
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
        [
            SNew(SBox).Visibility_Lambda([this] { return IsCustom() ? EVisibility::Visible : EVisibility::Collapsed; })
            [ CustomRows ]
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
        [
            SNew(SButton).ButtonStyle(&HitButton).IsFocusable(true).OnClicked(this, &SReplayShotPanel::HitShot)
            [
                SNew(STextBlock).Font(HudStyle::Font("Bold", 10)).ColorAndOpacity(HitLabelColor)
                .Text_Lambda([this]
                {
                    static const FText Custom = FText::FromString(TEXT("Hit custom shot [H]")), Selected = FText::FromString(TEXT("Hit selected shot [H]"));
                    return IsCustom() ? Custom : Selected;
                })
            ]
        ];
    // clang-format on
}

TSharedRef<SWidget> SReplayShotPanel::MakeFieldRow(int32 Field)
{
    using namespace ReplayShotPanelDetail;
    const FSliderSpan& Span = SliderSpans[Field];
    // clang-format off
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [ SNew(SBox).WidthOverride(LabelWidth)[ Label(FieldLabels[Field]) ] ]
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
        [
            SNew(SHudSlider).Tag(CustomSliderTag(Field)).MinValue(Span.Min).MaxValue(Span.Max).Step(Span.Step)
            .Origin(Span.bSigned ? TOptional<float>(0.0f) : TOptional<float>())
            .Value(TAttribute<float>::CreateSP(this, &SReplayShotPanel::GetStoredValue, Field))
            .OnValueChanged_Lambda([this, Field](float Value)
            {
                // Speed slides in m/s but lands on a whole number of the player's units, at least 1.
                if (Field == 0)
                {
                    const double Factor = GolfSettings::SpeedFactor();
                    SetStoredValue(Field, FMath::Max(1.0, FMath::RoundToDouble(Value * Factor)) / Factor);
                }
                else
                    SetStoredValue(Field, Value);
            })
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8, 0, 0, 0)
        [
            SNew(SBox).WidthOverride(FieldWidth)
            [
                SAssignNew(Fields[Field], SEditableTextBox).Style(&FieldStyle).Font(HudStyle::Font("Bold", 10)).Tag(CustomFieldTag(Field))
                .Justification(ETextJustify::Right).SelectAllTextWhenFocused(true).ClearKeyboardFocusOnCommit(false)
                .Text(this, &SReplayShotPanel::FieldText, Field)
                // Tab goes field to field, past the sliders between them; the text box would otherwise navigate to the
                // next focusable widget before the panel saw the key.
                .OnKeyDownHandler_Lambda([this, Field](const FGeometry&, const FKeyEvent& Event)
                {
                    if (Event.GetKey() != EKeys::Tab)
                        return FReply::Unhandled();
                    const int32 Next = (Field + (Event.IsShiftDown() ? CustomFieldCount - 1 : 1)) % CustomFieldCount;
                    if (Fields[Next].IsValid())
                        FSlateApplication::Get().SetKeyboardFocus(Fields[Next], EFocusCause::Navigation);
                    return FReply::Handled();
                })
                .OnTextCommitted_Lambda([this, Field](const FText& Text, ETextCommit::Type Commit)
                {
                    CommitField(Field, Text);
                    // Enter hands the keys back to play, so H hits the new value at once.
                    if (Commit == ETextCommit::OnEnter && FSlateApplication::IsInitialized())
                        FSlateApplication::Get().SetAllUserFocusToGameViewport();
                })
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6, 0, 0, 0)
        [
            SNew(SBox).WidthOverride(UnitWidth)
            [
                SNew(STextBlock).Font(HudStyle::Font("Regular", 9)).ColorAndOpacity(HudStyle::LabelColor())
                .Text_Lambda([Field, Unit = FHeldText()]() mutable { return Unit.Get(Field == 0 ? GolfSettings::SpeedUnit() : Field == 3 ? FString(TEXT("rpm")) : FString(TEXT("°"))); })
            ]
        ];
    // clang-format on
}

FText SReplayShotPanel::FieldText(int32 Field) const
{
    using ReplayShotPanelDetail::Number;
    switch (Field)
    {
    case 0:
        return FText::FromString(Number(GetStoredValue(Field) * GolfSettings::SpeedFactor()));
    case 3:
        return FText::FromString(FString::FromInt(FMath::RoundToInt(GetStoredValue(Field))));
    default:
        return FText::FromString(Number(GetStoredValue(Field)));
    }
}

float SReplayShotPanel::GetStoredValue(int32 Field) const
{
    const FOpenGolfCustomShot Shot = Controller.IsValid() ? Controller->GetCustomShot() : FOpenGolfCustomShot();
    switch (Field)
    {
    case 0:
        return Shot.BallSpeedMps;
    case 1:
        return Shot.VerticalLaunchDeg;
    case 2:
        return Shot.HorizontalLaunchDeg;
    case 3:
        return static_cast<float>(Shot.TotalSpinRpm);
    default:
        return Shot.SpinAxisDeg;
    }
}

void SReplayShotPanel::SetStoredValue(int32 Field, double Value)
{
    if (!Controller.IsValid() || Field < 0 || Field >= CustomFieldCount)
        return;
    FOpenGolfCustomShot Shot = Controller->GetCustomShot();
    switch (Field)
    {
    case 0:
        Shot.BallSpeedMps = static_cast<float>(Value);
        break;
    case 1:
        Shot.VerticalLaunchDeg = static_cast<float>(Value);
        break;
    case 2:
        Shot.HorizontalLaunchDeg = static_cast<float>(Value);
        break;
    case 3:
        Shot.TotalSpinRpm = static_cast<int32>(FMath::RoundToDouble(Value));
        break;
    default:
        Shot.SpinAxisDeg = static_cast<float>(Value);
        break;
    }
    Controller->SetCustomShot(Shot);
}

void SReplayShotPanel::CommitField(int32 Field, const FText& Text)
{
    if (!Controller.IsValid() || Field < 0 || Field >= CustomFieldCount)
        return;
    const FString Entry = Text.ToString().TrimStartAndEnd();
    double Value = 0.0;
    if (Entry.IsNumeric() && LexTryParseString(Value, *Entry))
    {
        // Far past any limit already, and keeps the conversions finite; SetCustomShot applies the real limits.
        Value = FMath::Clamp(Value, -1.0e6, 1.0e6);
        SetStoredValue(Field, Field == 0 ? Value / GolfSettings::SpeedFactor() : Value);
    }
    // Shows what was stored: the value as limited, or the previous one when the text was not a number.
    if (Fields[Field].IsValid())
        Fields[Field]->SetText(TAttribute<FText>::CreateSP(this, &SReplayShotPanel::FieldText, Field));
}

FText SReplayShotPanel::SelectedName() const
{
    if (IsCustom())
        return FText::FromString(ReplayShotPanelDetail::CustomLabel);
    const int32 Index = Controller.IsValid() ? Controller->GetSelectedReplayShot() : INDEX_NONE;
    return FText::FromString(Options.IsValidIndex(Index) ? *Options[Index] : FString());
}

bool SReplayShotPanel::IsCustom() const
{
    return Controller.IsValid() && Controller->IsCustomShotSelected();
}

bool SReplayShotPanel::IsEditingField() const
{
    for (const TSharedPtr<SEditableTextBox>& Field : Fields)
        if (Field.IsValid() && Field->HasKeyboardFocus())
            return true;
    return false;
}

bool SReplayShotPanel::IsLaunchMonitorConnected() const
{
    const UGameInstance* GameInstance = Controller.IsValid() ? Controller->GetGameInstance() : nullptr;
    const UOpenLaunchMonitorSubsystem* LaunchMonitor = GameInstance ? GameInstance->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
    return LaunchMonitor && LaunchMonitor->GetConnectionState() != ELaunchMonitorConnectionState::Disconnected;
}

void SReplayShotPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
    SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
    const bool bOpen = Controller.IsValid() && Controller->CanUseManualShots() && Controller->IsReplayPanelOpen();
    const float Target = bOpen ? 1.0f : 0.0f;
    Openness = GolfSettings::Get().ReducedMotion ? Target : FMath::FInterpConstantTo(Openness, Target, InDeltaTime, 1.0f / SlideSeconds);
}

FReply SReplayShotPanel::HitShot()
{
    // A value still being typed counts, as if Enter had been pressed.
    for (int32 Field = 0; Field < CustomFieldCount; ++Field)
        if (Fields[Field].IsValid() && Fields[Field]->HasKeyboardFocus())
            CommitField(Field, Fields[Field]->GetText());
    if (Controller.IsValid())
        Controller->InjectReplayShot();
    return FReply::Handled();
}

FReply SReplayShotPanel::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
    // Typing a value never presses a play key (H would hit, Tab change club); each field moves Tab on itself.
    if (IsEditingField())
        return FReply::Handled();
    // The panel can hold keyboard focus, so it hands every play key to the controller's input, as the viewport would.
    if (!Event.IsRepeat() && Controller.IsValid() && Controller->ForwardUIKey(Event.GetKey(), true))
        return FReply::Handled();
    return SCompoundWidget::OnKeyDown(Geometry, Event);
}

FReply SReplayShotPanel::OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
    // The release ends a held A/D or Shift, even one pressed before a field took focus.
    if (Controller.IsValid() && Controller->ForwardUIKey(Event.GetKey(), false))
        return FReply::Handled();
    return SCompoundWidget::OnKeyUp(Geometry, Event);
}
