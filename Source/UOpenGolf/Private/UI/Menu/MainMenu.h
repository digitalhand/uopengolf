// SPDX-License-Identifier: MIT
#pragma once
#include "Widgets/SCompoundWidget.h"
#include "OpenGolfSettings.h"
#include "OpenGolfGameUserSettings.h"
#include "UI/Menu/DisplayOptions.h"
#include "UI/Common/MenuStyle.h"
#include "Styling/SlateTypes.h"
#include "OpenGolfAccountStyle.h"
class AUOpenGolfPlayerController;
class UGolfCourseDefinition;
class SOpenGolfAccountPanel;
struct FOpenGolfDisplayNameEdit;
class UOpenGolfOnlineSubsystem;
class UGameUpdateSubsystem;
class UCourseDownloads;
class SVerticalBox;
class SBox;
class SButton;
class SOverlay;
class SRoundSetup;

class SMainMenu : public SCompoundWidget
{
public:
    // Pointer arguments need a default: SLATE_ARGUMENT leaves them uninitialized when a caller omits them.
    SLATE_BEGIN_ARGS(SMainMenu) : _Controller(nullptr), _Online(nullptr), _CourseLibrary(nullptr) {}
    SLATE_ARGUMENT(AUOpenGolfPlayerController*, Controller)
    /** The online service; by default the game instance's. Tests pass a stubbed one. */
    SLATE_ARGUMENT(UOpenGolfOnlineSubsystem*, Online)
    /** The downloaded-course library; by default the game instance's. Tests pass one on a sandbox profile. */
    SLATE_ARGUMENT(UCourseDownloads*, CourseLibrary)
    SLATE_END_ARGS()
    void Construct(const FArguments& Args);
    virtual ~SMainMenu() override;
    void Open();
    /** Opens the main menu with the Courses browser shown: the way back from a course round. */
    void OpenCourses();
    /** Closes the menu at the start of a course round, as choosing Training does. */
    void EnterSession() { Resume(); }
    void NavigateBack() { Back(); }
    /** Opens the menu, if closed, at Settings › Player. Opened from Training, leaving Settings returns straight there. */
    void OpenGeneralSettings();
    bool IsOpen() const { return bOpen; }
    /** True once Training has been entered: the home screen is then the pause menu. */
    bool IsPauseMenu() const { return bStarted; }
    virtual bool SupportsKeyboardFocus() const override { return true; }
    virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent&) override;
    virtual void Tick(const FGeometry&, double, float) override;
private:
    struct FVideo
    {
        FIntPoint Resolution;
        int32 Mode = 1, VSync = 0, FPS = 60, Scale = 100;
        int32 Quality[10] = {};
        FOpenGolfVideoFeatures Features;
        EOpenGolfUpscaling ActiveUpscaling = EOpenGolfUpscaling::TSR;
        bool bHDR = false;
        bool bSeparateHDRUI = false;
        int32 HDRPeakNits = 0, HDRSceneNits = 203, HDRUINits = 203;
        bool HasSameHDR(const FVideo& Other) const;
        bool operator==(const FVideo& Other) const;
        bool operator!=(const FVideo& Other) const { return !(*this == Other); }
    };
    static FVideo ReadVideo();
    /** The display as the engine and Slate report it: exclusive modes, desktop and work area. */
    static DisplayOptions::FFacts Facts();
    enum class ERoute : uint8 { Home, Pause, Settings, Shots };
    bool InSettings() const { return Route == ERoute::Settings || Route == ERoute::Shots; }
    bool InShots() const { return Route == ERoute::Shots; }
    void Rebuild();
    void RefreshSettings();
    void FocusPage();
    /**
     * On every page: the title, the account icon (sign in while signed out, sign out while signed in) and the cog, the
     * only way into Settings.
     */
    TSharedRef<SWidget> BuildTopBar();
    /** Display confirmation, Reset All, Exit game or Exit training (back to the main menu) and exit to desktop. */
    void BuildDialog(TSharedRef<SVerticalBox> Body);
    /** Settings › Player › Shot history: club averages, then one club's shots, under this menu's page header. */
    void BuildShots(TSharedRef<SVerticalBox> Body);
    /** The home page's Training, Courses and Exit buttons, with icons; the highlighted one shows what is open. */
    void BuildLaunchButtons(TSharedRef<SVerticalBox> Body);
    /** The primary style for the highlighted launch button, the plain one otherwise. */
    const FButtonStyle* LaunchStyle(bool bHighlighted) const;
    /** Shows or hides the Courses browser beside the launch buttons and moves the highlight to match. */
    void SetCoursesVisible(bool bVisible);
    /** The Courses browser keeps its search and selection while the lobby is open. */
    TSharedRef<SWidget> BuildCourseBrowser();
    /** Opens the full-width lobby for the selected course. */
    void OpenRoundSetup(const UGolfCourseDefinition& Course);
    /** Back to the browser from the Round setup page. */
    void CloseRoundSetup();
    bool IsRoundSetupOpen() const { return SetupCourse.IsValid(); }
    /**
     * Escape first puts back a golfer name being typed (Settings › Player, or a Club House card), so leaving does not
     * save it as the field loses focus. False when no name is being typed.
     */
    bool CancelNameEdit();
    TSharedPtr<SBox> RoundSetupHost;
    TWeakPtr<SRoundSetup> RoundSetupPage;
    TWeakPtr<SWidget> BrowserFocus;
    TWeakObjectPtr<const UGolfCourseDefinition> SetupCourse;
    /** After a course round: the course, strokes against par, Play again and Courses. */
    bool bCoursesVisible = false;
    TWeakPtr<SButton> TrainingButton, CoursesButton;
    /** The home page (launch buttons, Courses and the QR sign-in), or the pause menu once a session has started. */
    void BuildHome(TSharedRef<SVerticalBox> Body);
    void BuildEnvironment(TSharedRef<SVerticalBox> Rows);
    void BuildSettings(TSharedRef<SVerticalBox> Body);
    void BuildVideoFeatures(TSharedRef<SVerticalBox> Rows);
    void AddChoice(TSharedRef<SVerticalBox> Rows, const FString& Label, const FString& Help,
        TArray<FString> Labels, TArray<int32> Values, TFunction<int32()> Get, TFunction<void(int32)> Set, bool Enabled = true);
    void AddPreference(TSharedRef<SVerticalBox> Rows, const TCHAR* Label, const TCHAR* Help,
        int32 GolfSettings::FPreferences::*Member, TArray<FString> Labels, TArray<int32> Values);
    void Disabled(TSharedRef<SVerticalBox> Rows, const TCHAR* Label, const TCHAR* Reason);
    /** Adds a settings row (label and help on the left, Control on the right, ControlWidth wide) and returns it. */
    TSharedRef<SWidget> AddRow(TSharedRef<SVerticalBox> Rows, const FString& Label, const FString& Help, TSharedRef<SWidget> Control, bool Enabled = true,
        float ControlWidth = MenuStyle::ControlWidth);
    /** A folder row: the folder in use, Browse (the system's chooser, where supported) and Default. Never typed. */
    UCourseDownloads* CourseDownloads() const;
    void AddCourseFolderRow(TSharedRef<SVerticalBox> Rows);
    void AddFolderRow(TSharedRef<SVerticalBox> Rows, const TCHAR* Label, FString GolfSettings::FPreferences::*Member, bool bDiagnostic);
    /** Whether a row is shown under the current search. */
    bool Matches(const FString& Label, const FString& Help) const;
    /** Settings → Player: the account (sign in, or the profile and Shot history), handedness and units. */
    void BuildPlayer(TSharedRef<SVerticalBox> Rows);
    /** Settings → Game (MainMenuGame.cpp): the round's starting choices, fairway speed, Training's wind and the play assists. */
    void BuildGame(TSharedRef<SVerticalBox> Rows);
    /** Settings → Launch Monitor: the live connection, the provider choice and the Open Connect connector. */
    void BuildLaunchMonitor(TSharedRef<SVerticalBox> Rows);
    /** Settings → Data & system: Check for updates, and the update's status. */
    void BuildUpdates(TSharedRef<SVerticalBox> Rows);
    FString LiveStatus() const;
    /** Saves and applies one change with its own Error message, shown if it cannot be saved (the launch-monitor rows). */
    void CommitNow(TFunction<void(GolfSettings::FPreferences&)> Change, const TCHAR* Error);
    TSharedRef<SWidget> Button(const FString& Label, TFunction<void()> Action, bool Primary = false, int32 Size = 18);
    /** A settings category; the selected one is highlighted. */
    TSharedRef<SWidget> NavButton(const FString& Label, TFunction<void()> Action, bool Selected);
    /** One of the stacked, equal-width buttons on the home, pause and confirmation pages. */
    void AddMenuButton(TSharedRef<SVerticalBox> Body, const FString& Label, TFunction<void()> Action, bool Primary = false);
    UOpenGolfOnlineSubsystem* OnlineService() const;
    /** Signed in with the profile loaded: the profile and Shot history are shown in Settings › Player. */
    bool HasProfile() const;
    TSharedRef<SWidget> Text(const FString& Value, int32 Size = 18, bool Muted = false);
    /** One line in the text color with its Accent part in the accent color, such as UOPEN GOLF. */
    TSharedRef<SWidget> AccentText(const FString& Lead, const FString& Accent, const FString& Tail, int32 Size);
    /** Settings opened at a category, showing the saved preferences. From a top-bar click, defer the rebuild. */
    void OpenSettings(int32 InCategory, bool bDeferRebuild = false);
    /** The cog: opens Settings at Player, or leaves Shot history for Player; nothing while Settings is already open. */
    void OnSettingsIcon();
    /** The sign-in icon: Settings › Player, where the sign-in choices are. */
    void OnSignInIcon();
    class UOpenLaunchMonitorSubsystem* Monitor() const;
    /** The game instance's updater; null without a controller. */
    UGameUpdateSubsystem* Updater() const;
    /** The update screen, over the current page. */
    void OpenUpdate();
    /** The update's installer has started: quit so it can replace the game's files. */
    void QuitForUpdate();
    static const TCHAR* const UpdateDialog;
    static constexpr const TCHAR* ExitDialog = TEXT("Exit to desktop?");
    static constexpr const TCHAR* ResetDialog = TEXT("Reset all settings?");
    FDelegateHandle RestartHandle;
    static constexpr int32 PlayerCategory = 0;
    void Back();
    /**
     * Saves the page's preferences and video the moment one changes. A new window mode or size applies first and waits
     * for Keep (Commit) or Revert, which goes back by itself after 15 s.
     */
    void SaveNow();
    /** Validates the folders, applies video, saves the preferences and refreshes the page; on failure shows what is saved. */
    void Commit();
    /** Reset All, once confirmed: every preference and video setting to its default except the launch-monitor connection. */
    void ResetAll();
    void RevertDisplay();
    void Resume();
    TWeakObjectPtr<AUOpenGolfPlayerController> Controller;
    TSharedPtr<SBox> Content, ModalContent;
    /**
     * Built pages, reused when the route returns to them, by key: "home", "pause", "shots" and
     * "settings:<category>:<search>". Cleared on entering Settings from outside it, by RefreshSettings (an applied or
     * discarded change) and by Shot history's View, so that page always opens on fresh club averages.
     */
    TMap<FString, TSharedPtr<SVerticalBox>> Pages;
    /** The widget that had keyboard focus when each page was left, restored on return. */
    TMap<FString, TWeakPtr<SWidget>> PageFocus;
    FString PageKey;
    ERoute Route = ERoute::Home;
    ERoute SettingsParent = ERoute::Home;
    bool bReturnToTraining = false, bFocusPending = false;
    double TransitionStart = -1;
    /** Shared with the account widgets; buttons point at its styles, so it lives as long as the menu. */
    FOpenGolfAccountStyle Style;
    FButtonStyle NavStyle;
    /** Rebuilt with the Settings page so its font follows the Text size preference. */
    FSearchBoxStyle SearchStyle;
    /** Set only when a host passes Online. */
    TWeakObjectPtr<UOpenGolfOnlineSubsystem> OnlineOverride;
    TWeakObjectPtr<UCourseDownloads> CourseLibraryOverride;
    /** The Shot history panel while that page is shown; it handles Back inside one club's shots. */
    TSharedPtr<SOpenGolfAccountPanel> ShotsPanel;
    TSharedPtr<FOpenGolfDisplayNameEdit> DisplayNameEdit;
    /** The preferences the page shows; each change saves at once, and a failed save puts back GolfSettings::Get(). */
    GolfSettings::FPreferences Prefs;
    /** The video settings shown, and the ones applied (SavedVideo differs only while Keep/Revert waits). */
    FVideo Video, SavedVideo;
    /**
     * bStarted: Training has been entered, so the home page is the pause menu.
     * bWasSignedIn: the session as last seen; signing out leaves Shot history.
     */
    bool bOpen = false, bConfirmDisplay = false, bStarted = false, bWasSignedIn = false;
    /** Rebuild on the next tick: set from callbacks that run inside widgets the rebuild would replace. */
    bool bRebuildPending = false;
    double ConfirmDeadline = 0;
    FString Dialog, Search, SaveError;
    int32 Category = 0;
};
