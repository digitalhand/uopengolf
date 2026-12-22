// SPDX-License-Identifier: MIT
#include "UI/Menu/MainMenu.h"
#include "Course/CourseDownloads.h"
#include "UOpenGolfGameMode.h"
#include "OpenGolfOnlineSubsystem.h"
#include "SOpenGolfAccountPanel.h"
#include "SOpenGolfAccountButton.h"
#include "SOpenGolfQrSignIn.h"
#include "UI/Common/HudStyle.h"
#include "UI/Menu/DesktopMode.h"
#include "UI/Menu/MainMenuInternal.h"
#include "UI/Menu/RoundSetup.h"
#include "UI/Menu/SUpdatePanel.h"
#include "GameUpdateSubsystem.h"
#include "UI/Common/MenuStyle.h"
#include "UI/Common/PageHeader.h"
#include "UI/Hud/ShotDisplay.h"
#include "OpenGolfGameUserSettings.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfHUD.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

using namespace MainMenuDetail;
namespace
{
    /** Null when the project settings class is not configured; render resolutions are then not offered. */
    UOpenGolfGameUserSettings* RenderSettings() { return Cast<UOpenGolfGameUserSettings>(EngineSettings()); }
    // Confirmation dialogs, identified by their titles. Leaving a round or Training goes back to the main menu.
    const TCHAR* ExitGameDialog = TEXT("Exit game?");
    const TCHAR* ExitTrainingDialog = TEXT("Exit training?");
    /** The size exclusive Fullscreen really runs at; unset in any other mode. */
    TOptional<FIntPoint> ExclusiveSize()
    {
        const FViewport* Viewport = GEngine && GEngine->GameViewport ? GEngine->GameViewport->Viewport : nullptr;
        return Viewport && Viewport->IsExclusiveFullscreen() ? Viewport->GetSizeXY() : TOptional<FIntPoint>();
    }
}
const TCHAR* const SMainMenu::UpdateDialog = TEXT("Update");
bool SMainMenu::FVideo::HasSameHDR(const FVideo& Other) const
{
    return bHDR == Other.bHDR && bSeparateHDRUI == Other.bSeparateHDRUI &&
        HDRPeakNits == Other.HDRPeakNits && HDRSceneNits == Other.HDRSceneNits && HDRUINits == Other.HDRUINits;
}

bool SMainMenu::FVideo::operator==(const FVideo& Other) const
{
    if (Resolution != Other.Resolution || Mode != Other.Mode || VSync != Other.VSync || FPS != Other.FPS || Scale != Other.Scale) return false;
    if (Features != Other.Features || !HasSameHDR(Other)) return false;
    for (int32 I=0; I<10; ++I) if (Quality[I] != Other.Quality[I]) return false;
    return true;
}
DisplayOptions::FFacts SMainMenu::Facts()
{
    DisplayOptions::FFacts F;
    F.bBorderlessIsFullscreen=BorderlessIsFullscreen;
    UKismetSystemLibrary::GetSupportedFullscreenResolutions(F.RhiModes);
    if(const auto* S=EngineSettings()) F.Desktop=S->GetDesktopResolution();
    if(FSlateApplication::IsInitialized())
    {
        FDisplayMetrics Metrics; FSlateApplication::Get().GetCachedDisplayMetrics(Metrics);
        const FPlatformRect& Work=Metrics.PrimaryDisplayWorkAreaRect;
        F.WorkArea=FIntPoint(Work.Right-Work.Left,Work.Bottom-Work.Top);
    }
    // Exclusive Fullscreen at a lower mode would otherwise pass for a smaller desktop, and the next mode would keep that size.
    if (const TOptional<FIntPoint> Own=DesktopMode::OwnSize(GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWindow() : nullptr))
        DisplayOptions::SetDesktop(F,*Own);
    // Without the project settings class a render resolution cannot be stored, so desktop-sized modes offer the desktop only.
    F.bRenderResolution=RenderSettings()!=nullptr;
    return F;
}
SMainMenu::FVideo SMainMenu::ReadVideo()
{
    FVideo V;
    if (auto* S = EngineSettings())
    {
        const DisplayOptions::FFacts F=Facts();
        V.Mode=DisplayOptions::ShownMode(int32(S->GetFullscreenMode()),BorderlessIsFullscreen);
        auto* R=RenderSettings();
        const FIntPoint Stored=R?R->GetRenderResolution():S->GetScreenResolution();
        V.Resolution=DisplayOptions::Choose(DisplayOptions::Resolutions(V.Mode,F,Stored),Stored,F.Desktop);
        V.VSync=S->IsVSyncEnabled(); V.FPS=FMath::RoundToInt(S->GetFrameRateLimit());
        // A zero resolution quality is the engine's "project default", which renders at full size.
        float Normalized, Current, Min, Max; S->GetResolutionScaleInformationEx(Normalized, Current, Min, Max); V.Scale=Current>0?FMath::RoundToInt(Current):100;
        const int32 Q[] = {S->GetViewDistanceQuality(),S->GetAntiAliasingQuality(),S->GetShadowQuality(),S->GetGlobalIlluminationQuality(),S->GetReflectionQuality(),S->GetPostProcessingQuality(),S->GetTextureQuality(),S->GetVisualEffectQuality(),S->GetFoliageQuality(),S->GetShadingQuality()};
        for(int32 I=0;I<10;++I)V.Quality[I]=Q[I];
        if (R)
        {
            V.Features = R->GetVideoFeatures();
            V.ActiveUpscaling = R->GetActiveUpscaling();
            V.bHDR = R->IsHDREnabled();
            V.bSeparateHDRUI = R->IsHDRUILuminanceSeparate();
            V.HDRPeakNits = R->IsHDRCalibrationUsed() ? R->GetMaximumHDRDisplayNits() : 0;
            V.HDRSceneNits = FMath::RoundToInt(R->GetHDRPaperWhiteNits());
            V.HDRUINits = FMath::RoundToInt(R->GetHDRUILuminanceNits());
        }
    }
    return V;
}
void SMainMenu::Construct(const FArguments& Args)
{
    Controller=Args._Controller;
    OnlineOverride=Args._Online;
    CourseLibraryOverride=Args._CourseLibrary;
    DisplayNameEdit=MakeShared<FOpenGolfDisplayNameEdit>();
    DisplayNameEdit->Synchronize(OnlineService());
    Style=MenuStyle::Make();
    NavStyle=MenuStyle::NavButton();
    SetVisibility(EVisibility::Collapsed);
    ChildSlot[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(HudStyle::LaunchTileColor()).Padding(32)
        [SNew(SOverlay)
            +SOverlay::Slot()[SNew(SVerticalBox)
                .Visibility_Lambda([this]{return IsRoundSetupOpen() && Route == ERoute::Home ? EVisibility::Collapsed : EVisibility::Visible;})
                +SVerticalBox::Slot().AutoHeight().Padding(0,0,0,20)
                    [SNew(SBox).IsEnabled_Lambda([this]{return !bConfirmDisplay && Dialog.IsEmpty();})[BuildTopBar()]]
                +SVerticalBox::Slot().FillHeight(1)[SAssignNew(Content,SBox).Tag(TEXT("MenuPageHost"))
                    .IsEnabled_Lambda([this]{return !bConfirmDisplay && Dialog.IsEmpty();})]
                +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0,8,0,0)
                    [SNew(STextBlock).Font_Lambda([]{return HudStyle::Font("Regular",MenuStyle::HelpSize);}).ColorAndOpacity(HudStyle::LabelColor())
                        .Text_Lambda([this]{
                            FString Label=ShotDisplay::VersionLabel(ShotDisplay::ProjectVersion());
                            if(const UGameUpdateSubsystem* U=Updater(); U&&U->IsUpdateAvailable())Label+=FString::Printf(TEXT("  ·  v%s available"),*U->GetLatest().Version);
                            return FText::FromString(Label);})]]
            +SOverlay::Slot()[SAssignNew(RoundSetupHost,SBox)
                .Visibility_Lambda([this]{return IsRoundSetupOpen() && Route == ERoute::Home ? EVisibility::Visible : EVisibility::Collapsed;})
                .IsEnabled_Lambda([this]{return !bConfirmDisplay && Dialog.IsEmpty();})]
            +SOverlay::Slot()[SAssignNew(ModalContent,SBox)
                .Visibility_Lambda([this]{return bConfirmDisplay || !Dialog.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;})]]];
    const UOpenGolfOnlineSubsystem* Online=OnlineService();
    bWasSignedIn=Online&&Online->HasSession();
    if(UGameUpdateSubsystem* U=Updater())
    {
        // The installer is running and replaces the game's files once it has closed.
        RestartHandle=U->OnReadyToRestart.AddSP(this,&SMainMenu::QuitForUpdate);
        // Packaged games look for an update once per run; the editor and automation never do.
        if(!GIsEditor && !GolfSettings::BypassStartupMenu() && U->GetState()==EGameUpdateState::Idle)U->Check();
    }
}
SMainMenu::~SMainMenu()
{
    RevertDisplay();
    if(UGameUpdateSubsystem* U=Updater())U->OnReadyToRestart.Remove(RestartHandle);
}
UGameUpdateSubsystem* SMainMenu::Updater() const
{
    const UGameInstance* Instance=Controller.IsValid()?Controller->GetGameInstance():nullptr;
    return Instance?Instance->GetSubsystem<UGameUpdateSubsystem>():nullptr;
}
void SMainMenu::OpenUpdate()
{
    if(bConfirmDisplay||!Dialog.IsEmpty())return;
    Dialog=UpdateDialog;Rebuild();
}
void SMainMenu::QuitForUpdate()
{
    if(Controller.IsValid())Controller->QuitGame();
}
TSharedRef<SWidget> SMainMenu::Text(const FString& Value,int32 Size,bool Muted)
{
    return MakeText(FText::FromString(Value),Size,Muted);
}
TSharedRef<SWidget> SMainMenu::AccentText(const FString& Lead,const FString& Accent,const FString& Tail,int32 Size)
{
    auto Run=[Size](const FString& Value,const FLinearColor& Color)
    {
        return SNew(STextBlock).Text(FText::FromString(Value)).Font_Lambda([Size]{return HudStyle::Font("Regular",Size);}).ColorAndOpacity(Color);
    };
    return SNew(SHorizontalBox)
        +SHorizontalBox::Slot().AutoWidth()[Run(Lead,HudStyle::TextColor())]
        +SHorizontalBox::Slot().AutoWidth()[Run(Accent,HudStyle::AccentColor())]
        +SHorizontalBox::Slot().AutoWidth()[Run(Tail,HudStyle::TextColor())];
}
TSharedRef<SWidget> SMainMenu::Button(const FString& Label,TFunction<void()> Action,bool Primary,int32 Size)
{
    return MakeButton(Style,FText::FromString(Label),MoveTemp(Action),Primary,Size);
}
TSharedRef<SWidget> SMainMenu::NavButton(const FString& Label,TFunction<void()> Action,bool Selected)
{
    return SNew(SButton).ButtonStyle(Selected?&Style.PrimaryButton:&NavStyle).OnClicked_Lambda([Action]{Action();return FReply::Handled();})
        [SNew(STextBlock).Text(FText::FromString(Label)).Font(HudStyle::Font("Regular",MenuStyle::NavSize)).ColorAndOpacity(Selected?Style.PrimaryLabelColor:Style.TextColor)];
}
void SMainMenu::AddMenuButton(TSharedRef<SVerticalBox> Body,const FString& Label,TFunction<void()> Action,bool Primary)
{
    Body->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0,0,0,MenuStyle::ButtonGap)[SNew(SBox).WidthOverride(MenuStyle::MenuButtonWidth)[Button(Label,MoveTemp(Action),Primary)]];
}
UOpenGolfOnlineSubsystem* SMainMenu::OnlineService() const
{
    if(OnlineOverride.IsValid())return OnlineOverride.Get();
    const UGameInstance* Instance=Controller.IsValid()?Controller->GetGameInstance():nullptr;
    return Instance?Instance->GetSubsystem<UOpenGolfOnlineSubsystem>():nullptr;
}
bool SMainMenu::HasProfile() const
{
    const UOpenGolfOnlineSubsystem* Online=OnlineService();
    return Online&&Online->HasSession()&&Online->GetProfile().IsValid();
}
void SMainMenu::Open()
{
    bOpen=true; Route=bStarted?ERoute::Pause:ERoute::Home; bReturnToTraining=false; Dialog.Empty(); Search.Empty(); SetVisibility(EVisibility::Visible);
    SetCoursesVisible(false);
    if(Controller.IsValid()) Controller->SetMainMenuOpen(true);
    Rebuild();
    if(FSlateApplication::IsInitialized())FSlateApplication::Get().SetKeyboardFocus(SharedThis(this));
}
void SMainMenu::OpenCourses()
{
    Open();
    SetCoursesVisible(true);
}

void SMainMenu::OpenGeneralSettings()
{
    const bool bFromTraining=!bOpen;
    if(!bOpen) Open();
    bReturnToTraining=bFromTraining;
    OpenSettings(PlayerCategory);
}
UOpenLaunchMonitorSubsystem* SMainMenu::Monitor() const
{
    const UGameInstance* Instance=Controller.IsValid()?Controller->GetGameInstance():nullptr;
    return Instance?Instance->GetSubsystem<UOpenLaunchMonitorSubsystem>():nullptr;
}
void SMainMenu::OpenSettings(int32 InCategory,bool bDeferRebuild)
{
    if(bConfirmDisplay || !Dialog.IsEmpty()) return;
    if(!InSettings()) { SettingsParent=Route; Prefs=GolfSettings::Get(); SavedVideo=Video=ReadVideo(); SaveError.Empty(); DisplayNameEdit->Cancel(OnlineService()); Pages.Empty(); }
    Route=ERoute::Settings;Category=InCategory;Search.Empty();Dialog.Empty();
    if(bDeferRebuild)bRebuildPending=true;else Rebuild();
}
void SMainMenu::OnSettingsIcon()
{
    if(bConfirmDisplay||!Dialog.IsEmpty())return;
    if(InShots()){Route=ERoute::Settings;bRebuildPending=true;return;}
    if(!InSettings())OpenSettings(PlayerCategory,true);
}
void SMainMenu::OnSignInIcon()
{
    if(bConfirmDisplay||!Dialog.IsEmpty())return;
    if(!InSettings()){OpenSettings(PlayerCategory,true);return;}
    Route=ERoute::Settings;Category=PlayerCategory;Search.Empty();bRebuildPending=true;
}
void SMainMenu::Resume()
{
    FSlateApplication::Get().DismissAllMenus();
    RevertDisplay(); bOpen=false; bStarted=true; SetVisibility(EVisibility::Collapsed);
    if(Controller.IsValid()) Controller->SetMainMenuOpen(false);
}
void SMainMenu::Back()
{
    if(bConfirmDisplay){RevertDisplay();Rebuild();return;}
    if(Dialog==UpdateDialog)
    {
        // Leaving the update screen stops a download, so the game never quits for an update the player isn't watching.
        UGameUpdateSubsystem* U=Updater();
        if(U&&U->GetState()==EGameUpdateState::Installing)return;
        if(U&&U->IsBusy())U->Cancel();
    }
    if(!Dialog.IsEmpty()){Dialog.Empty();Rebuild();return;}
    // Shot history's back leaves one club's shots first, then returns to Settings › Player.
    if(InShots()){if(ShotsPanel.IsValid()&&ShotsPanel->HandleBack())return;Route=ERoute::Settings;Rebuild();return;}
    if(InSettings())
    {
        // Everything is already saved, so Settings closes at once.
        if(bReturnToTraining){Resume();return;}
        Route=SettingsParent;
        Rebuild();
    }
    else if (Route == ERoute::Home && bCoursesVisible && IsRoundSetupOpen())
    {
        CloseRoundSetup();
    }
    else if (Route == ERoute::Home && bCoursesVisible)
    {
        SetCoursesVisible(false);
        if (const auto Button = CoursesButton.Pin())
            FSlateApplication::Get().SetKeyboardFocus(Button, EFocusCause::Navigation);
    }
    else Resume();
}
FReply SMainMenu::OnPreviewKeyDown(const FGeometry&,const FKeyEvent& Event)
{
    if(Event.GetKey()==EKeys::Escape || Event.GetKey()==EKeys::Gamepad_FaceButton_Right)
    {
        if(FSlateApplication::Get().AnyMenusVisible()) FSlateApplication::Get().DismissAllMenus();
        else if(!CancelNameEdit()) Back();
        return FReply::Handled();
    }
    if(InSettings() && !InShots() && Dialog.IsEmpty() && !bConfirmDisplay && (Event.GetKey()==EKeys::Gamepad_LeftShoulder || Event.GetKey()==EKeys::Gamepad_RightShoulder))
    {Category=(Category+(Event.GetKey()==EKeys::Gamepad_LeftShoulder?CategoryCount-1:1))%CategoryCount;Search.Empty();Rebuild();return FReply::Handled();}
    return FReply::Unhandled();
}
bool SMainMenu::CancelNameEdit()
{
    TSharedPtr<SWidget> Focus=SharedThis(this);
    if(DisplayNameEdit->bEditing && !DisplayNameEdit->bSaving) DisplayNameEdit->Cancel(OnlineService());
    else if(const TSharedPtr<SRoundSetup> Page=RoundSetupPage.Pin(); Page && Route==ERoute::Home && IsRoundSetupOpen() && Page->CancelNameEdit())
    {
        // Start round, where the Club House opens; the name no longer holds it.
        if(Page->GetPreferredFocus().IsValid()) Focus=Page->GetPreferredFocus();
    }
    else return false;
    // A focused field keeps showing what was typed; moving focus off it shows the saved name again.
    if(FSlateApplication::IsInitialized()) FSlateApplication::Get().SetKeyboardFocus(Focus,EFocusCause::Cleared);
    return true;
}
void SMainMenu::Tick(const FGeometry& G,double T,float D)
{
    SCompoundWidget::Tick(G,T,D);
    DisplayNameEdit->Synchronize(OnlineService());
    // Account widgets update locally; only leaving private history changes the route.
    const UOpenGolfOnlineSubsystem* Online=OnlineService();
    const bool bSignedIn=Online&&Online->HasSession();
    if(bSignedIn!=bWasSignedIn)
    {
        bWasSignedIn=bSignedIn;
        if(!bSignedIn && InShots()){Route=ERoute::Settings;bRebuildPending=true;}
    }
    if(bConfirmDisplay && FPlatformTime::Seconds()>=ConfirmDeadline){RevertDisplay();Rebuild();}
    else if(bRebuildPending){bRebuildPending=false;Rebuild();}
    if (InSettings() && !bConfirmDisplay)
    {
        if (const auto* R = RenderSettings(); R && Video.ActiveUpscaling != R->GetActiveUpscaling())
        {
            SavedVideo.ActiveUpscaling = Video.ActiveUpscaling = R->GetActiveUpscaling();
            RefreshSettings();
        }
    }
    if(bFocusPending){bFocusPending=false;FocusPage();}
    if(TransitionStart>=0)
    {
        const float Alpha=GolfSettings::Get().ReducedMotion?1.f:FMath::Clamp(float((T-TransitionStart)/0.16),0.f,1.f);
        const float Ease=1.f-FMath::Square(1.f-Alpha);
        Content->SetRenderOpacity(FMath::Lerp(0.35f,1.f,Ease));
        Content->SetRenderTransform(FSlateRenderTransform(FVector2f(0,8*(1-Ease))));
        if(Alpha>=1)TransitionStart=-1;
    }
}
void SMainMenu::RefreshSettings()
{
    Pages.Empty();
    bRebuildPending=true;
}
void SMainMenu::FocusPage()
{
    if(!bOpen || !FSlateApplication::IsInitialized())return;
    if(Dialog.IsEmpty() && !bConfirmDisplay)
        if(const auto* SavedFocus=PageFocus.Find(PageKey))
            if(auto Widget=SavedFocus->Pin(); Widget && Widget->IsEnabled() && Widget->GetVisibility().IsVisible())
            {FSlateApplication::Get().SetKeyboardFocus(Widget,EFocusCause::Navigation);return;}
    TFunction<TSharedPtr<SWidget>(TSharedRef<SWidget>)> First=[&First](TSharedRef<SWidget> Widget)->TSharedPtr<SWidget>
    {
        if(!Widget->GetVisibility().IsVisible() || !Widget->IsEnabled())return nullptr;
        if(Widget->SupportsKeyboardFocus())return Widget;
        auto* Children=Widget->GetChildren();
        for(int32 I=0;I<Children->Num();++I)if(auto Found=First(Children->GetChildAt(I)))return Found;
        return nullptr;
    };
    auto Target=First((bConfirmDisplay || !Dialog.IsEmpty())?ModalContent.ToSharedRef():Content.ToSharedRef());
    FSlateApplication::Get().SetKeyboardFocus(Target?Target:SharedThis(this),EFocusCause::Navigation);
}
void SMainMenu::Rebuild()
{
    const FString Next=InShots()?TEXT("shots"):InSettings()?FString::Printf(TEXT("settings:%d:%s"),Category,*Search):bStarted?TEXT("pause"):TEXT("home");
    if(PageKey!=Next && FSlateApplication::IsInitialized())PageFocus.Add(PageKey,FSlateApplication::Get().GetKeyboardFocusedWidget());
    if(bConfirmDisplay || !Dialog.IsEmpty())
    {
        if(FSlateApplication::IsInitialized())PageFocus.Add(PageKey,FSlateApplication::Get().GetKeyboardFocusedWidget());
        auto Body=SNew(SVerticalBox);BuildDialog(Body);
        ModalContent->SetContent(SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
            .BorderBackgroundColor(HudStyle::LaunchTileColor()).Padding(32)[Body]);
        bFocusPending=true;return;
    }
    const bool LeavingDialog=ModalContent->GetChildren()->GetChildAt(0)!=SNullWidget::NullWidget;
    auto* Cached=Pages.Find(Next);
    if(!Cached)
    {
        auto Body=SNew(SVerticalBox);
        if(InShots())BuildShots(Body);else if(InSettings())BuildSettings(Body);else BuildHome(Body);
        Pages.Add(Next,Body);Cached=Pages.Find(Next);
    }
    const bool Changed=PageKey!=Next || Content->GetChildren()->GetChildAt(0)!=Cached->ToSharedRef();
    Content->SetContent(Cached->ToSharedRef());
    ModalContent->SetContent(SNullWidget::NullWidget);
    if(Changed){TransitionStart=FSlateApplication::Get().GetCurrentTime();bFocusPending=true;}
    else if(LeavingDialog || !FSlateApplication::Get().GetKeyboardFocusedWidget().IsValid())bFocusPending=true;
    PageKey=Next;
}
TSharedRef<SWidget> SMainMenu::BuildTopBar()
{
    UOpenGolfOnlineSubsystem* Online=OnlineService();
    const TWeakObjectPtr<UOpenGolfOnlineSubsystem> Service=Online;
    // The title, then one account icon (each button shows itself only in its own session state), then the cog. The
    // launch monitor's status is in Settings › Launch Monitor.
    return SNew(SHorizontalBox)
        +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[AccentText(TEXT("UOPEN"),TEXT(" GOLF"),FString(),22)]
        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
        [SNew(SOpenGolfAccountButton).Online(Online).Style(Style).OnClicked_Lambda([this]{OnSignInIcon();})]
        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16,0,0,0)
        [SNew(SOpenGolfAccountButton).Online(Online).SignOut(true).Style(Style).OnClicked_Lambda([Service]{if(Service.IsValid())Service->SignOut();})]
        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(MenuStyle::ButtonGap,0,0,0)
        [SNew(SOpenGolfIconButton).Style(Style).Icon(EOpenGolfAccountIcon::Settings).Tag(TEXT("MenuSettings"))
            .Label(FText::FromString(TEXT("Settings"))).OnClicked_Lambda([this]{OnSettingsIcon();})];
}
void SMainMenu::BuildDialog(TSharedRef<SVerticalBox> Body)
{
    if(Dialog==UpdateDialog)
    {
        Body->AddSlot().AutoHeight().Padding(0,90,0,0)[SNew(SUpdatePanel).Updater(Updater()).Style(&Style)
            .OnClose_Lambda([this]{Dialog.Empty();bRebuildPending=true;})];
        Body->AddSlot().FillHeight(1);
        return;
    }
    const FString Title=bConfirmDisplay?TEXT("Keep these display settings?"):Dialog;
    Body->AddSlot().AutoHeight().Padding(0,90,0,20)[Text(Title,MenuStyle::TitleSize)];
    if(bConfirmDisplay)
    {
        Body->AddSlot().AutoHeight().Padding(0,0,0,16)[SNew(STextBlock).Font(HudStyle::Font("Regular",MenuStyle::BodySize)).ColorAndOpacity(Style.TextColor)
            .Text_Lambda([this]{return FText::FromString(FString::Printf(TEXT("Reverting in %d seconds"),FMath::Max(0,FMath::CeilToInt32(ConfirmDeadline-FPlatformTime::Seconds()))));})];
        AddMenuButton(Body, TEXT("Keep"), [this]
        {
            if (Video.bHDR != SavedVideo.bHDR)
            {
                const auto* R = RenderSettings();
                if (!R || R->IsHDROutputActive() != Video.bHDR)
                {
                    RevertDisplay();
                    SaveError = TEXT("The display could not switch to the requested HDR mode.");
                    RefreshSettings();
                    return;
                }
            }
            bConfirmDisplay = false;
            EngineSettings()->ConfirmVideoMode();
            Commit();
        }, true);
        AddMenuButton(Body,TEXT("Revert"),[this]{RevertDisplay();Rebuild();});
    }
    else if(Dialog==ResetDialog)
    {
        Body->AddSlot().AutoHeight().Padding(0,0,0,16)[Text(TEXT("Everything returns to its default except the launch monitor connection. Downloaded courses return to the standard folder on restart."),MenuStyle::BodySize,true)];
        AddMenuButton(Body,TEXT("Reset"),[this]{Dialog.Empty();ResetAll();},true);
        AddMenuButton(Body,TEXT("Cancel"),[this]{Dialog.Empty();Rebuild();});
    }
    else if(Dialog==ExitGameDialog || Dialog==ExitTrainingDialog)
    {
        Body->AddSlot().AutoHeight().Padding(0,0,0,16)[Text(Dialog==ExitGameDialog ? TEXT("Your course round will end and the main menu opens.") : TEXT("Your training session will end and the main menu opens. Recorded shots are saved and the launch monitor stays connected."),MenuStyle::BodySize,true)];
        AddMenuButton(Body,TEXT("Yes"),[this]{if(Controller.IsValid())Controller->ReturnToMainMenu();},true);
        AddMenuButton(Body,TEXT("Cancel"),[this]{Dialog.Empty();Rebuild();});
    }
    else
    {
        if(bStarted)Body->AddSlot().AutoHeight().Padding(0,0,0,16)[Text(Controller.IsValid() && Controller->IsCourseRound() ? TEXT("Your course round will end.") : TEXT("Your training session will end."),MenuStyle::BodySize,true)];
        AddMenuButton(Body,TEXT("Yes"),[this]{if(Controller.IsValid())Controller->QuitGame();},true);
        AddMenuButton(Body,TEXT("Cancel"),[this]{Dialog.Empty();Rebuild();});
    }
    Body->AddSlot().FillHeight(1);
}
void SMainMenu::BuildShots(TSharedRef<SVerticalBox> Body)
{
    SAssignNew(ShotsPanel,SOpenGolfAccountPanel).Online(OnlineService()).Style(Style).ShowHeading(false)
        .Page(EOpenGolfAccountPage::Shots);
    // The panel changes between the club list and one club's shots without a menu rebuild, so the title follows it.
    const TWeakPtr<SOpenGolfAccountPanel> Panel=ShotsPanel;
    const TAttribute<FText> Title=TAttribute<FText>::CreateLambda([Panel]
    {const TSharedPtr<SOpenGolfAccountPanel> Pinned=Panel.Pin();return Pinned.IsValid()?Pinned->GetTitle():FText::GetEmpty();});
    Body->AddSlot().AutoHeight().Padding(0,0,0,16)[PageHeader::Make(Style,Title,FSimpleDelegate::CreateSP(this,&SMainMenu::Back))];
    Body->AddSlot().FillHeight(1)[ShotsPanel.ToSharedRef()];
}
void SMainMenu::BuildHome(TSharedRef<SVerticalBox> Body)
{
    const bool bCourse = Controller.IsValid() && Controller->IsCourseRound();
    // Once Training has started, Escape opens this page as the pause menu.
    Body->AddSlot().AutoHeight().Padding(0,100,0,12)[Text(bStarted?TEXT("Paused"):TEXT("Physics, Freedom, Golf!"),16,true)];
    Body->AddSlot().AutoHeight().Padding(0,0,0,32)[bStarted?Text(bCourse ? TEXT("Course round") : TEXT("Training"),54):AccentText(TEXT("Golf for"),TEXT(" Everyone"),TEXT("."),54)];
    TSharedRef<SVerticalBox> Buttons = Body;
    if(bStarted)
    {
        AddMenuButton(Body,bCourse ? TEXT("Resume round") : TEXT("Resume training"),[this]{Resume();},true);
        AddMenuButton(Body,bCourse ? TEXT("Exit game") : TEXT("Exit training"),[this,bCourse]{Dialog=bCourse ? ExitGameDialog : ExitTrainingDialog;Rebuild();});
        AddMenuButton(Body,TEXT("Exit to desktop"),[this]{Dialog=ExitDialog;Rebuild();});
    }
    else
    {
        Buttons = SNew(SVerticalBox);
        BuildLaunchButtons(Buttons);
        Body->AddSlot().FillHeight(1)
        [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth()[Buttons]
            + SHorizontalBox::Slot().FillWidth(1).Padding(24, 0, 0, 0)[BuildCourseBrowser()]];
    }
    // Shown once a check finds a newer version; the page is cached, so it follows the updater.
    Buttons->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0,MenuStyle::ButtonGap,0,MenuStyle::ButtonGap)
        [SNew(SBox).WidthOverride(MenuStyle::MenuButtonWidth).Tag(TEXT("MenuUpdate"))
            .Visibility_Lambda([this]{const UGameUpdateSubsystem* U=Updater();return U&&U->IsUpdateAvailable()?EVisibility::Visible:EVisibility::Collapsed;})
            [SNew(SButton).ButtonStyle(&Style.Button).OnClicked_Lambda([this]{OpenUpdate();return FReply::Handled();})
                [SNew(STextBlock).Font(HudStyle::Font("Regular",18)).ColorAndOpacity(HudStyle::AccentColor())
                    .Text_Lambda([this]{const UGameUpdateSubsystem* U=Updater();return FText::FromString(U?UpdateText::Title(*U):FString());})]]];
    // On the home page, under the menu buttons: the QR sign-in, so a player can sign in without opening Settings. It
    // shows only while signed out and collapses itself on sign-in, so the cached page needs no rebuild.
    if(!bStarted)
        if(UOpenGolfOnlineSubsystem* Online=OnlineService())
            Buttons->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0,MenuStyle::QrGap,0,0)
                [SNew(SOpenGolfQrSignIn).Tag(TEXT("HomeSignInQr")).Online(Online).Style(Style).Size(MenuStyle::QrSize)];
    if (bStarted) Body->AddSlot().FillHeight(1);
}
void SMainMenu::SaveNow()
{
    auto* S=EngineSettings();if(!S)return;
    // A saved size the display lacks starts in another mode, so the size shown can differ from the one in use.
    if (const TOptional<FIntPoint> Size=ExclusiveSize(); Size && SavedVideo.Mode==DisplayOptions::Fullscreen) SavedVideo.Resolution=*Size;
    // Only a different window needs the Keep/Revert countdown; a render size inside the same window applies at once.
    const DisplayOptions::FFacts F=Facts();
    const DisplayOptions::FRequest Next=DisplayOptions::Plan(Video.Mode,Video.Resolution,F), Prev=DisplayOptions::Plan(SavedVideo.Mode,SavedVideo.Resolution,F);
    const bool bWindowChanged = Next.EngineMode != Prev.EngineMode || Next.ScreenResolution != Prev.ScreenResolution;
    const bool bHDRChanged = Video.bHDR != SavedVideo.bHDR;
    auto* R = RenderSettings();
    if (bHDRChanged && (!R || (Video.bHDR && !bWindowChanged && !R->CanUseHDR())))
    {
        Video = SavedVideo;
        SaveError = UOpenGolfGameUserSettings::GetHDRUnavailableReason();
        RefreshSettings();
        return;
    }
    if (!bWindowChanged && !bHDRChanged)
    {
        // Commit checks the data folders.
        Commit();
        return;
    }
    // Check the data folders before the countdown starts, so a display change never waits on a save that cannot happen.
    SaveError = GolfSettings::ValidateDataDirectories(Prefs);
    if (!SaveError.IsEmpty()) { Prefs = GolfSettings::Get(); Video = SavedVideo; return; }
    if (bWindowChanged)
    {
        S->SetScreenResolution(Next.ScreenResolution);
        S->SetFullscreenMode(EWindowMode::Type(Next.EngineMode));
        S->ApplyResolutionSettings(false);
    }
    if (bHDRChanged)
        R->ApplyHDR(Video.bHDR, Video.HDRPeakNits, Video.HDRSceneNits, Video.HDRUINits, Video.bSeparateHDRUI);
    bConfirmDisplay=true;ConfirmDeadline=FPlatformTime::Seconds()+15;Rebuild();
}
void SMainMenu::ResetAll()
{
    // The course library returns to the standard folder at the next start. If that cannot be queued, the other
    // settings still reset and the footer says why the library stayed.
    FString CourseError;
    if (UCourseDownloads* Library = CourseDownloads(); Library &&
        (!Library->IsDefaultDirectory() || !Library->PendingDirectory().IsEmpty() || !Library->IsLibraryAvailable()))
        CourseError = Library->QueueDirectory(FString());
    // The launch-monitor connection is changed live, never by Reset All.
    GolfSettings::FPreferences Defaults;
    Defaults.Provider=Prefs.Provider;Defaults.OpenConnectPort=Prefs.OpenConnectPort;Defaults.OpenConnectLan=Prefs.OpenConnectLan;
    Prefs=Defaults;
    Video.VSync=0;Video.FPS=60;Video.Scale=100;for(int32& Q:Video.Quality)Q=2;
    Video.Features = {};
    Video.bHDR = false;
    Video.bSeparateHDRUI = false;
    Video.HDRPeakNits = 0;
    Video.HDRSceneNits = 203;
    Video.HDRUINits = 203;
    if(EngineSettings())
    {Video.Mode=DisplayOptions::ShownMode(DisplayOptions::Borderless,BorderlessIsFullscreen);Video.Resolution=Facts().Desktop;}
    SaveNow();
    if (SaveError.IsEmpty() && !CourseError.IsEmpty()) SaveError = TEXT("Settings reset. ") + CourseError;
}
void SMainMenu::RevertDisplay()
{
    if(!bConfirmDisplay)return;
    bConfirmDisplay=false;
    if(auto* S=EngineSettings())
    {
        const DisplayOptions::FRequest Prev=DisplayOptions::Plan(SavedVideo.Mode,SavedVideo.Resolution,Facts());
        S->SetScreenResolution(Prev.ScreenResolution);S->SetFullscreenMode(EWindowMode::Type(Prev.EngineMode));S->ApplyResolutionSettings(false);S->ConfirmVideoMode();
    }
    Video.Resolution=SavedVideo.Resolution;Video.Mode=SavedVideo.Mode;
    if (Video.bHDR != SavedVideo.bHDR)
    {
        if (auto* R = RenderSettings())
            R->ApplyHDR(SavedVideo.bHDR, SavedVideo.HDRPeakNits, SavedVideo.HDRSceneNits, SavedVideo.HDRUINits,
                SavedVideo.bSeparateHDRUI);
        Video.bHDR = SavedVideo.bHDR;
        Video.bSeparateHDRUI = SavedVideo.bSeparateHDRUI;
        Video.HDRPeakNits = SavedVideo.HDRPeakNits;
        Video.HDRSceneNits = SavedVideo.HDRSceneNits;
        Video.HDRUINits = SavedVideo.HDRUINits;
    }
    // Other changes, such as the rest of a Reset All, still save.
    Commit();
}
void SMainMenu::Commit()
{
    // A folder that cannot be written keeps the saved one; the rows read Prefs, so they show what is saved again.
    SaveError = GolfSettings::ValidateDataDirectories(Prefs);
    if (!SaveError.IsEmpty()) { Prefs=GolfSettings::Get(); Video=SavedVideo; return; }
    auto* S=EngineSettings();if(!S)return;
    const FVideo Applied=SavedVideo;
    if(Video!=Applied)
    {
        // In a desktop-sized mode the chosen resolution is the render size, from which the engine derives the render scale.
        auto* R=RenderSettings();
        const DisplayOptions::FFacts F=Facts();
        if(R && DisplayOptions::DesktopSized(Video.Mode,F)) R->SetRenderResolution(Video.Resolution);
        else { if(R) R->ClearRenderResolution(); S->SetResolutionScaleValueEx(DisplayOptions::OutputScale(Applied.Mode,Video.Mode,Video.Scale,F)); }
        if (R)
        {
            if (!Video.HasSameHDR(Applied))
                R->ApplyHDR(Video.bHDR, Video.HDRPeakNits, Video.HDRSceneNits, Video.HDRUINits, Video.bSeparateHDRUI);
            R->SetVideoFeatures(Video.Features);
        }
        S->SetVSyncEnabled(Video.VSync!=0);S->SetFrameRateLimit(Video.FPS);
        S->SetViewDistanceQuality(Video.Quality[0]);S->SetAntiAliasingQuality(Video.Quality[1]);S->SetShadowQuality(Video.Quality[2]);S->SetGlobalIlluminationQuality(Video.Quality[3]);S->SetReflectionQuality(Video.Quality[4]);S->SetPostProcessingQuality(Video.Quality[5]);S->SetTextureQuality(Video.Quality[6]);S->SetVisualEffectQuality(Video.Quality[7]);S->SetFoliageQuality(Video.Quality[8]);S->SetShadingQuality(Video.Quality[9]);
        S->ApplyNonResolutionSettings();S->SaveSettings();
        SavedVideo=Video=ReadVideo();
    }
    const GolfSettings::FPreferences Before=GolfSettings::Get();
    if (!GolfSettings::Commit(Prefs,Controller.IsValid()?Controller->GetWorld():nullptr))
    { SaveError=Video!=Applied?TEXT("Video saved; could not save the other settings. Check storage and retry."):TEXT("Could not save the setting. Check storage and retry."); Prefs=GolfSettings::Get(); return; }
    SaveError.Empty(); Prefs=GolfSettings::Get();
    // Text size, HUD scale, contrast, units and shot detail are drawn into the menu's style and the HUD, so those
    // rebuild. Any other change keeps the page as it is, and keyboard or gamepad focus stays on the row just changed.
    const bool bRestyle=Before.TextPercent!=Prefs.TextPercent || Before.HudPercent!=Prefs.HudPercent || Before.HighContrast!=Prefs.HighContrast ||
        Before.DistanceUnits!=Prefs.DistanceUnits || Before.PuttingUnits!=Prefs.PuttingUnits || Before.SpeedUnits!=Prefs.SpeedUnits || Before.ShotData!=Prefs.ShotData;
    if(bRestyle)
    {
        Style=MenuStyle::Make();NavStyle=MenuStyle::NavButton();
        if(Controller.IsValid())if(auto* Hud=Cast<AUOpenGolfHUD>(Controller->GetHUD()))Hud->RefreshTheme();
    }
    // A new window mode or size changes which video rows show.
    if (bRestyle || Applied.Mode != SavedVideo.Mode || Applied.Resolution != SavedVideo.Resolution ||
        Applied.Features != SavedVideo.Features || Applied.ActiveUpscaling != SavedVideo.ActiveUpscaling ||
        Applied.bHDR != SavedVideo.bHDR || Applied.Quality[3] != SavedVideo.Quality[3] ||
        Applied.Quality[4] != SavedVideo.Quality[4]) RefreshSettings();
}
void SMainMenu::CommitNow(TFunction<void(GolfSettings::FPreferences&)> Change,const TCHAR* Error)
{
    // Saves and applies this change with its own error message.
    GolfSettings::FPreferences Next=GolfSettings::Get();
    Change(Next);
    if(!GolfSettings::Commit(Next,Controller.IsValid()?Controller->GetWorld():nullptr))
    {
        SaveError=Error;
    }
    else
    {
        SaveError.Empty();
        Change(Prefs);
    }
    RefreshSettings();
}
