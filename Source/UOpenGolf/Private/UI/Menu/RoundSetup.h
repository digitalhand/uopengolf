// SPDX-License-Identifier: MIT
#pragma once

#include "Play/OpenGolfRoundSetup.h"
#include "OpenGolfAccountStyle.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboBox.h"

class SVerticalBox;
class SScrollBox;
class SUniformWrapPanel;
class UGolfCourseDefinition;
class UOpenGolfOnlineSubsystem;

/** The Club House opens between course selection and the first tee. */
class SRoundSetup : public SCompoundWidget
{
public:
    DECLARE_DELEGATE_OneParam(FOnStart, const OpenGolfPlay::FOpenGolfRoundSetup&);

    enum class ETab : uint8
    {
        Players,
        Match,
        Course
    };

    // Pointer arguments need a default: SLATE_ARGUMENT leaves them uninitialized when a caller omits them.
    SLATE_BEGIN_ARGS(SRoundSetup) : _Style(nullptr), _Course(nullptr) {}
    /** The menu's button and text style; it must outlive the page. */
    SLATE_ARGUMENT(const FOpenGolfAccountStyle*, Style)
    SLATE_ARGUMENT(const UGolfCourseDefinition*, Course)
    /** The choices the page opens with, including the round's rolled wind. */
    SLATE_ARGUMENT(OpenGolfPlay::FOpenGolfRoundSetup, Setup)
    /** What Reset restores (RoundConditions::Defaults); give it the same wind as Setup to keep the weather. */
    SLATE_ARGUMENT(OpenGolfPlay::FOpenGolfRoundSetup, Defaults)
    /** The account service: Players shows its signed-in player. Players can also start a round signed out. */
    SLATE_ARGUMENT(TWeakObjectPtr<UOpenGolfOnlineSubsystem>, Online)
    /** Start round, with the setup the round plays. */
    SLATE_EVENT(FOnStart, OnStart)
    SLATE_EVENT(FSimpleDelegate, OnBack)
    SLATE_END_ARGS()

    void Construct(const FArguments& Args);
    /** Stops a QR seat join that is still waiting. */
    virtual ~SRoundSetup() override;

    /** The choices as they stand; Holes may be empty while no hole is ticked. */
    const OpenGolfPlay::FOpenGolfRoundSetup& GetSetup() const { return Setup; }
    /** A hole is ticked, or the course is a single hole. */
    bool CanStart() const;
    ETab GetTab() const { return Tab; }
    /** Where keyboard and gamepad focus goes when the page opens: Start round, so the defaults are one press away. */
    TSharedPtr<SWidget> GetPreferredFocus() const { return StartButton; }
    /**
     * Puts back the saved name of a golfer whose name is being typed (the menu's Escape). False when no name is being
     * typed or it is saving.
     */
    bool CancelNameEdit();

    // Tags for tests and tools: chips are SChoiceChips::ChipName(<tag>, index).
    /** The tab chips, in ETab order. */
    static const FName TabTag;
    /** The active player's card on Players, and its avatar. */
    static const FName PlayerTag;
    static const FName PlayerAvatarTag;
    static const FName HoleSetTag;
    static const FName GimmieTag;
    static const FName GimmieSwitchTag;
    /** The player's tee selector. */
    static const FName TeesTag;
    static const FName GreenSpeedTag;
    static const FName FairwaySpeedTag;
    static const FName StartTag;
    static const FName ResetTag;
    /** The checkbox of hole Number. */
    static FName HoleTag(int32 Number);
    /** The name field on the card of seat Seat (from 0) for a signed-in or QR golfer. */
    static FName ProfileNameTag(int32 Seat);

private:
    static constexpr int32 MaxPlayers = 4;
    static constexpr int32 MaxNameLength = 40;
    TSharedRef<SWidget> MakeHeader(const UGolfCourseDefinition& Picked);
    TSharedRef<SWidget> MakeFooter();
    void AddRow(const TSharedRef<SVerticalBox>& Rows, const FString& Label, const FString& Help, const TSharedRef<SWidget>& Control);
    void AddHeading(const TSharedRef<SVerticalBox>& Rows, const FString& Heading);
    TSharedRef<SWidget> MakeTabs();
    TSharedRef<SWidget> MakePlayers();
    /** Rebuilds the golfer cards and the open seat after the roster changes. */
    void RefreshPlayers();
    TSharedRef<SWidget> MakePlayerCard(int32 Seat);
    TSharedRef<SWidget> MakeOpenSeat();
    void AddLocalPlayer();
    void RemovePlayer(int32 Seat);
    void JoinByQr(const FString& ExpectedId = {});
    TSharedRef<SWidget> MakeJoinControls();
    /** A signed-in or QR golfer's name: typing into it edits their profile name, and Enter or clicking away saves it. */
    TSharedRef<SWidget> MakeProfileName(int32 Seat);
    void SyncGuestPlayers();
    void SyncHostProfile();
    void SaveProfileName();
    TSharedRef<SWidget> MakeMatch();
    TSharedRef<SWidget> MakeCourse();
    TSharedRef<SWidget> MakeTees();
    TSharedRef<SWidget> MakeSpeedSlider(bool bFairway);
    TSharedRef<SWidget> MakeGimmieSwitch();
    TSharedRef<SWidget> MakeGimmieRadius();
    TSharedRef<SWidget> MakeHoles();
    TSharedRef<SWidget> MakeSidebar();
    /** "9 holes · Par 36 · 3,180 yd" for the ticked holes from the picked tees. */
    FText HoleSummary() const;
    FName TeeSet() const;
    void ToggleHole(int32 Number);
    int32 HoleSetIndex() const;

    FOpenGolfAccountStyle Style;
    TWeakObjectPtr<const UGolfCourseDefinition> Course;
    TWeakObjectPtr<UOpenGolfOnlineSubsystem> Online;
    OpenGolfPlay::FOpenGolfRoundSetup Setup;
    OpenGolfPlay::FOpenGolfRoundSetup Defaults;
    FOnStart OnStart;
    FSimpleDelegate OnBack;
    FSlateBrush PreviewBrush;
    FSlateBrush PlayerBorder;
    FSlateBrush SeatBorder;
    FSliderStyle SliderStyle;
    TArray<FName> TeeOptions;
    TSharedPtr<SComboBox<FName>> TeePicker;
    TSharedPtr<SScrollBox> Scroll;
    TSharedPtr<SWidget> StartButton;
    TSharedPtr<SUniformWrapPanel> Roster;
    bool bJoiningSeat = false;
    FString RejoiningId;
    FString EditingProfileId;
    FString ProfileNameInput;
    FString ProfileNameError;
    bool bSavingProfileName = false;
    ETab Tab = ETab::Players;
    int32 HoleCount = 0;
    int32 TeeCount = 0;
};
