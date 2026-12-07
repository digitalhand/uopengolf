// SPDX-License-Identifier: MIT
// Settings page of SMainMenu: categories, rows and the Launch Monitor connection block.
#include "UI/Menu/MainMenu.h"
#include "UI/Menu/MainMenuInternal.h"
#include "UI/Common/HudStyle.h"
#include "UI/Common/MenuStyle.h"
#include "UI/Common/PageHeader.h"
#include "UI/Common/FolderPicker.h"
#include "UI/Menu/SUpdatePanel.h"
#include "GameUpdateSubsystem.h"
#include "OpenGolfOnlineSubsystem.h"
#include "SOpenGolfAccountPanel.h"
#include "UI/Menu/AvatarPicker.h"
#include "SOpenGolfQrSignIn.h"
#include "UOpenGolfPlayerController.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Course/CourseDownloads.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Text/STextBlock.h"

using namespace MainMenuDetail;
namespace
{
    const TCHAR* ConnectionSaveError=TEXT("Could not save the launch monitor choice. Check storage and retry.");
}
bool SMainMenu::Matches(const FString& Label,const FString& Help) const
{
    return Search.IsEmpty() || (Label+Help).Contains(Search,ESearchCase::IgnoreCase);
}
TSharedRef<SWidget> SMainMenu::AddRow(TSharedRef<SVerticalBox> Rows,const FString& Label,const FString& Help,TSharedRef<SWidget> Control,bool Enabled,float ControlWidth)
{
    // The control column grows with the Text size preference, as its fonts do, so larger labels are never clipped.
    const float Scale=GolfSettings::Get().TextPercent/100.f;
    // A row without help shows its label alone, centered beside the control.
    const TSharedRef<SVerticalBox> Labels=SNew(SVerticalBox)+SVerticalBox::Slot().AutoHeight()[Text(Label,MenuStyle::BodySize,!Enabled)];
    if(!Help.IsEmpty())Labels->AddSlot().AutoHeight()[Text(Help,MenuStyle::HelpSize,true)];
    TSharedRef<SWidget> Row=SNew(SBorder).BorderImage(&Style.Section).Padding(MenuStyle::RowPadding)
        [SNew(SHorizontalBox)+SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Labels]
        +SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(20,0)[SNew(SBox).WidthOverride(ControlWidth*Scale)[Control]]];
    Rows->AddSlot().AutoHeight().Padding(0,0,0,MenuStyle::RowGap)[Row];
    return Row;
}
void SMainMenu::AddChoice(TSharedRef<SVerticalBox> Rows,const FString& Label,const FString& Help,TArray<FString> Labels,TArray<int32> Values,TFunction<int32()> Get,TFunction<void(int32)> Set,bool Enabled)
{
    if(!Matches(Label,Help)) return;
    auto Choice=SNew(SComboButton).IsEnabled(Enabled).ButtonStyle(&Style.Button)
        .OnGetMenuContent_Lambda([this,Labels,Values,Set]{
            TSharedRef<SVerticalBox> Options=SNew(SVerticalBox);
            for(int32 I=0;I<Labels.Num();++I) Options->AddSlot().AutoHeight()[NavButton(Labels[I],[Set,Values,I]{Set(Values[I]);FSlateApplication::Get().DismissAllMenus();},false)];
            return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(HudStyle::LaunchTileColor())[SNew(SScrollBox)+SScrollBox::Slot()[Options]];
        })
        .ButtonContent()[SNew(STextBlock).Font(HudStyle::Font("Regular",MenuStyle::NavSize)).ColorAndOpacity(Style.TextColor).Text_Lambda([Get,Labels,Values]{int32 I=Values.IndexOfByKey(Get());return FText::FromString(Labels.IsValidIndex(I)?Labels[I]:FString::Printf(TEXT("Custom (%d)"),Get()));})];
    AddRow(Rows,Label,Help,Choice,Enabled);
}
void SMainMenu::AddPreference(TSharedRef<SVerticalBox> Rows,const TCHAR* Label,const TCHAR* Help,int32 GolfSettings::FPreferences::*Member,TArray<FString> Labels,TArray<int32> Values)
{AddChoice(Rows,Label,Help,Labels,Values,[this,Member]{return Prefs.*Member;},[this,Member](int32 Value){Prefs.*Member=Value;SaveNow();});}
void SMainMenu::Disabled(TSharedRef<SVerticalBox> Rows,const TCHAR* Label,const TCHAR* Reason)
{AddChoice(Rows,Label,Reason,{TEXT("Unavailable")},{0},[]{return 0;},[](int32){},false);}

void SMainMenu::BuildVideoFeatures(TSharedRef<SVerticalBox> Rows)
{
    using Settings = UOpenGolfGameUserSettings;
    using Mode = EOpenGolfUpscaling;
    const auto* RenderSettings = Cast<Settings>(EngineSettings());
    if (!RenderSettings) return;

    TArray<FString> Upscalers{TEXT("TSR")};
    TArray<int32> Modes{int32(Mode::TSR)};
    if (Settings::SupportsUpscaling(Mode::DLSSQuality))
    {
        Upscalers.Add(TEXT("DLSS Quality"));
        Modes.Add(int32(Mode::DLSSQuality));
    }
    if (Settings::SupportsUpscaling(Mode::DLAA))
    {
        Upscalers.Add(TEXT("DLAA"));
        Modes.Add(int32(Mode::DLAA));
    }
    const TCHAR* UpscalingHelp = Modes.Num() == 1
        ? TEXT("DLSS and DLAA are unavailable on this GPU, driver, or build.")
        : TEXT("DLSS Quality renders fewer pixels. DLAA uses full resolution.");
    if (Video.Features.Upscaling != Video.ActiveUpscaling)
        UpscalingHelp = TEXT("The saved upscaler is unavailable. Using TSR.");
    AddChoice(Rows, TEXT("Upscaling and anti-aliasing"), UpscalingHelp, Upscalers, Modes,
        [this]{ return int32(Video.ActiveUpscaling); },
        [this](int32 Value){ Video.Features.Upscaling = Mode(Value); SaveNow(); }, Modes.Num() > 1);
    AddChoice(Rows, TEXT("TSR history"), TEXT("Enhanced retains finer detail in motion and increases GPU cost."),
        {TEXT("Standard (100%)"), TEXT("Enhanced (200%)")}, {0, 1}, [this]{ return Video.Features.bEnhancedTSR; },
        [this](int32 Value){ Video.Features.bEnhancedTSR = Value != 0; SaveNow(); }, Video.ActiveUpscaling == Mode::TSR);

    auto Toggle = [this, Rows](const TCHAR* Label, const TCHAR* Help, bool* Value, bool bEnabled)
    {
        AddChoice(Rows, Label, Help, {TEXT("Off"), TEXT("On")}, {0, 1}, [Value]{ return *Value; },
            [this, Value](int32 Selection){ *Value = Selection != 0; SaveNow(); }, bEnabled);
    };
    const bool bHDRAvailable = RenderSettings->CanUseHDR();
    Toggle(TEXT("HDR output"), bHDRAvailable && Video.bHDR && !RenderSettings->IsHDROutputActive()
        ? TEXT("HDR is requested. The display is currently using SDR.")
        : bHDRAvailable ? TEXT("Changes require display confirmation.")
        : Settings::GetHDRUnavailableReason(), &Video.bHDR, bHDRAvailable || Video.bHDR);
    if (Video.bHDR)
    {
        TArray<FString> PeakLabels{TEXT("Auto")};
        TArray<int32> PeakValues{0};
        const int32 DisplayPeakNits = RenderSettings->GetHDRDisplayPeakNits();
        for (const int32 Nits : {400, 600, 1000, 2000})
        {
            if (Nits <= DisplayPeakNits)
            {
                PeakLabels.Add(FString::Printf(TEXT("%d nits"), Nits));
                PeakValues.Add(Nits);
            }
        }
        if (Video.HDRPeakNits > 0 && !PeakValues.Contains(Video.HDRPeakNits))
        {
            PeakLabels.Add(FString::Printf(TEXT("%d nits (saved)"), Video.HDRPeakNits));
            PeakValues.Add(Video.HDRPeakNits);
        }
        AddChoice(Rows, TEXT("HDR peak brightness"), TEXT("Sets highlight headroom. Auto uses your display's reported peak."),
            MoveTemp(PeakLabels), MoveTemp(PeakValues),
            [this]{ return Video.HDRPeakNits; }, [this](int32 Value)
            {
                if (const auto* Settings = Cast<UOpenGolfGameUserSettings>(EngineSettings()))
                    Video.HDRPeakNits = UOpenGolfGameUserSettings::ResolveHDRPeakNits(Value, Settings->GetHDRDisplayPeakNits());
                SaveNow();
            }, bHDRAvailable);
        AddChoice(Rows, TEXT("HDR scene brightness"), TEXT("Adjusts the course's midtones and diffuse whites."),
            {TEXT("100 nits"), TEXT("150 nits"), TEXT("203 nits"), TEXT("250 nits"), TEXT("300 nits"), TEXT("400 nits")},
            {100, 150, 203, 250, 300, 400},
            [this]{ return Video.HDRSceneNits; }, [this](int32 Value){ Video.HDRSceneNits = Value; SaveNow(); }, bHDRAvailable);
        AddChoice(Rows, TEXT("HDR UI brightness"), TEXT("Brightness of menus and the on-course HUD."),
            {TEXT("100 nits"), TEXT("150 nits"), TEXT("203 nits"), TEXT("250 nits"), TEXT("300 nits")}, {100, 150, 203, 250, 300},
            [this]{ return Video.HDRUINits; }, [this](int32 Value)
            {
                Video.HDRUINits = Value;
                Video.bSeparateHDRUI = true;
                SaveNow();
            }, bHDRAvailable);
    }

    const bool bLumenSupported = Settings::SupportsLumen();
    const bool bLumenActive = Settings::IsLumenActive();
    const bool bHardwareSupported = Settings::SupportsHardwareTracing();
    Toggle(TEXT("Lumen global illumination"), !bLumenSupported ? TEXT("Lumen is unavailable on the active renderer.")
        : bLumenActive ? TEXT("Active. Lumen provides indirect lighting.")
        : TEXT("Inactive. Requires Medium global illumination quality."), &Video.Features.bLumen, bLumenSupported);
    Toggle(TEXT("Lumen reflections"), !bLumenActive ? TEXT("Requires active Lumen global illumination.")
        : Settings::AreLumenReflectionsActive() ? TEXT("Active.") : TEXT("Inactive. Requires High reflections quality."),
        &Video.Features.bLumenReflections, bLumenActive);
    Toggle(TEXT("Hardware ray tracing"), !bHardwareSupported ? TEXT("Unavailable on the active GPU or renderer.")
        : !bLumenActive ? TEXT("Requires active Lumen global illumination.")
        : Settings::IsHardwareTracingActive() ? TEXT("Active for Lumen lighting and reflections.")
        : TEXT("Inactive. Lumen uses software tracing."), &Video.Features.bHardwareTracing,
        bLumenActive && bHardwareSupported);
}

void SMainMenu::BuildSettings(TSharedRef<SVerticalBox> Body)
{
    SearchStyle=MenuStyle::SearchBox();
    const TSharedRef<SWidget> SearchBox=SNew(SBox).WidthOverride(MenuStyle::SearchWidth)[SNew(SSearchBox).Style(&SearchStyle).HintText(FText::FromString(TEXT("Search..."))).InitialText(FText::FromString(Search))
        .OnTextCommitted_Lambda([this](const FText& Value,ETextCommit::Type Type){if(Type==ETextCommit::OnEnter){Search=Value.ToString();Rebuild();}})];
    Body->AddSlot().AutoHeight().Padding(0,0,0,16)[PageHeader::Make(Style,FText::FromString(TEXT("Settings")),FSimpleDelegate::CreateSP(this,&SMainMenu::Back),SearchBox)];
    TSharedRef<SVerticalBox> Nav=SNew(SVerticalBox),Rows=SNew(SVerticalBox);
    for(int32 C=0;C<CategoryCount;++C) Nav->AddSlot().AutoHeight().Padding(0,0,0,4)[NavButton(Categories[C],[this,C]{Category=C;Search.Empty();Rebuild();},C==Category)];
    // Under the last category: the QR sign-in, on every Settings page. It shows only while signed out and collapses
    // itself on sign-in, so the page needs no rebuild.
    if(UOpenGolfOnlineSubsystem* Online=OnlineService())
        Nav->AddSlot().AutoHeight().HAlign(HAlign_Left).Padding(0,MenuStyle::QrGap,0,0)[SNew(SOpenGolfQrSignIn).Tag(TEXT("SignInQr")).Online(Online).Style(Style).Size(MenuStyle::QrSize)];
    for(int32 C=0;C<CategoryCount;++C)
    {
        if(Search.IsEmpty() && Category!=C)continue;
        if(!Search.IsEmpty())Rows->AddSlot().AutoHeight().Padding(0,12)[Text(Categories[C],MenuStyle::NavSize,true)];
        using P=GolfSettings::FPreferences;
        switch(C)
        {
        case 8:
            BuildEnvironment(Rows);break;
        case 0:
            BuildPlayer(Rows);break;
        case 2:
        {
            const DisplayOptions::FFacts F=Facts();
            const DisplayOptions::FModeChoice ModeChoice=DisplayOptions::Modes(BorderlessIsFullscreen);
            // Video saves as it changes. A new window mode or size applies at once and asks to be kept (SaveNow); a mode change
            // re-selects a resolution the new mode offers.
            AddChoice(Rows,TEXT("Display mode"),TEXT("A new mode or size asks to be kept and reverts after 15 seconds."),ModeChoice.Labels,ModeChoice.Values,[this]{return Video.Mode;},
                [this,F](int32 V){Video.Mode=V;Video.Resolution=DisplayOptions::Choose(DisplayOptions::Resolutions(V,F,Video.Resolution),Video.Resolution);SaveNow();});
            const bool bDesktopSized=DisplayOptions::DesktopSized(Video.Mode,F);
            const bool bNvidiaUpscaling = Video.ActiveUpscaling != EOpenGolfUpscaling::TSR;
            TArray<FIntPoint> Resolutions=DisplayOptions::Resolutions(Video.Mode,F,Video.Resolution);
            if(Resolutions.IsEmpty())Resolutions.Add(Video.Resolution);
            TArray<FString> Labels;TArray<int32> Values;
            for(int32 I=0;I<Resolutions.Num();++I){Labels.Add(FString::Printf(TEXT("%d x %d"),Resolutions[I].X,Resolutions[I].Y));Values.Add(I);}
            const TCHAR* ResolutionHelp=Video.Mode==DisplayOptions::Windowed?TEXT("Window sizes that fit the desktop."):bDesktopSized?TEXT("Rendered at this size and scaled to the display."):TEXT("Modes reported by the display.");
            if (bDesktopSized && bNvidiaUpscaling)
                AddChoice(Rows, TEXT("Resolution"), TEXT("The upscaling mode uses desktop resolution."),
                    {FString::Printf(TEXT("%d x %d"), F.Desktop.X, F.Desktop.Y)}, {0}, []{ return 0; }, [](int32){}, false);
            else
                AddChoice(Rows,TEXT("Resolution"),ResolutionHelp,Labels,Values,[this,Resolutions]{return Resolutions.IndexOfByKey(Video.Resolution);},[this,Resolutions](int32 V){Video.Resolution=Resolutions[V];SaveNow();},Resolutions.Num()>1);
            BuildVideoFeatures(Rows);
            AddChoice(Rows,TEXT("Frame rate limit"),TEXT("Limit rendering work and power use."),{TEXT("60 FPS"),TEXT("120 FPS"),TEXT("144 FPS"),TEXT("Unlimited")},{60,120,144,0},[this]{return Video.FPS;},[this](int32 V){Video.FPS=V;SaveNow();});
            AddChoice(Rows,TEXT("VSync"),TEXT("Synchronize with the display."),{TEXT("Off"),TEXT("On")},{0,1},[this]{return Video.VSync;},[this](int32 V){Video.VSync=V;SaveNow();});
            if (bNvidiaUpscaling)
                AddChoice(Rows, TEXT("Render scale"), TEXT("Set by Upscaling and anti-aliasing."),
                    {Video.ActiveUpscaling == EOpenGolfUpscaling::DLAA ? TEXT("100%") : TEXT("DLSS Quality")}, {0},
                    []{ return 0; }, [](int32){}, false);
            else if(bDesktopSized)
                AddChoice(Rows,TEXT("Render scale"),TEXT("Set by Resolution in this mode."),{FString::Printf(TEXT("%d%%"),Video.Scale)},{Video.Scale},[this]{return Video.Scale;},[](int32){},false);
            else
                AddChoice(Rows,TEXT("Render scale"),TEXT("Percentage of output resolution used for rendering."),{TEXT("75%"),TEXT("85%"),TEXT("100%")},{75,85,100},[this]{return Video.Scale;},[this](int32 V){Video.Scale=V;SaveNow();});
            const TArray<FString> Quality={TEXT("Low"),TEXT("Medium"),TEXT("High"),TEXT("Epic")}; const TArray<int32> Levels={0,1,2,3};
            AddChoice(Rows,TEXT("Quality preset"),TEXT("Individual changes produce a Custom preset."),Quality,Levels,[this]{for(int32 I=1;I<10;++I)if(Video.Quality[I]!=Video.Quality[0])return -1;return Video.Quality[0];},[this](int32 V){for(int32& Q:Video.Quality)Q=V;SaveNow();});
            const TCHAR* Names[]={TEXT("View distance"),TEXT("Anti-aliasing"),TEXT("Shadows"),TEXT("Global illumination"),TEXT("Reflections"),TEXT("Post-processing"),TEXT("Textures"),TEXT("Effects"),TEXT("Foliage"),TEXT("Shading")};
            for(int32 I=0;I<10;++I)
            {
                const bool Enabled=(I!=3 || Video.Features.bLumen) && (I!=4 || (Video.Features.bLumen && Video.Features.bLumenReflections));
                AddChoice(Rows,Names[I],Enabled?TEXT("Higher detail can increase GPU cost."):TEXT("Enable the corresponding Lumen option above."),Quality,Levels,[this,I]{return Video.Quality[I];},[this,I](int32 V){Video.Quality[I]=V;SaveNow();},Enabled);
            }
            AddPreference(Rows,TEXT("Motion blur"),TEXT("Blur during camera movement."),&P::MotionBlur,{TEXT("Off"),TEXT("On")},{0,1});
            AddPreference(Rows,TEXT("Depth of field"),TEXT("Cinematic focus where the camera supports it."),&P::DepthOfField,{TEXT("Off"),TEXT("On")},{0,1});
            break;
        }
        case 3:
            for(const TCHAR* Label:{TEXT("Master volume"),TEXT("Course ambience"),TEXT("Ball & club"),TEXT("Menu sounds"),TEXT("Dynamic range"),TEXT("Mute in background")}) Disabled(Rows,Label,TEXT("Game audio controls are not implemented yet."));break;
        case 4:
            AddPreference(Rows,TEXT("Shot camera"),TEXT("Watch from the address position or follow the ball."),&P::FixedCamera,{TEXT("Follow ball"),TEXT("Fixed address")},{0,1});
            Disabled(Rows,TEXT("Landing camera"),TEXT("Landing camera is not implemented yet."));
            AddPreference(Rows,TEXT("Cup zoom"),TEXT("Close in when the ball approaches the cup."),&P::CupZoom,{TEXT("Off"),TEXT("On")},{0,1});
            AddPreference(Rows,TEXT("Ball tracer"),TEXT("The current shot's ribbon, plus your last two shots in Training."),&P::Tracer,{TEXT("Off"),TEXT("Subtle"),TEXT("Full")},{0,1,2});
            Disabled(Rows,TEXT("Green contours"),TEXT("The playable slope overlay is not implemented yet."));
            AddPreference(Rows,TEXT("Shot data"),TEXT("Choose the amount of shot feedback."),&P::ShotData,{TEXT("Minimal"),TEXT("Essential"),TEXT("Detailed")},{0,1,2});break;
        case 1:
            BuildLaunchMonitor(Rows);break;
        case 5:
            AddPreference(Rows,TEXT("Text size"),TEXT("Increase labels and values throughout the interface."),&P::TextPercent,{TEXT("Standard"),TEXT("Large"),TEXT("Extra large")},{100,125,150});
            AddPreference(Rows,TEXT("HUD scale"),TEXT("Increase panel size on distant screens."),&P::HudPercent,{TEXT("100%"),TEXT("125%"),TEXT("150%")},{100,125,150});
            AddPreference(Rows,TEXT("High contrast"),TEXT("Opaque panel backgrounds for stronger separation."),&P::HighContrast,{TEXT("Off"),TEXT("On")},{0,1});
            AddPreference(Rows,TEXT("Reduced motion"),TEXT("Use a fixed shot camera and instant return to address."),&P::ReducedMotion,{TEXT("Off"),TEXT("On")},{0,1});
            Disabled(Rows,TEXT("Color palette"),TEXT("Color-vision palettes are not implemented yet."));Disabled(Rows,TEXT("Subtitles"),TEXT("Spoken content and subtitles are not implemented yet."));break;
        case 6:
            BuildGame(Rows);break;
        case 7:
            BuildUpdates(Rows);
            AddCourseFolderRow(Rows);
            Rows->AddSlot().AutoHeight().Padding(12)[Text(TEXT("Shot recording\nOn the range, press F9 or click the record icon to start or stop. Signed in, shots also save to your online profile."),18)];
            AddFolderRow(Rows, TEXT("Diagnostic log directory"), &P::DiagnosticDirectory, true);
            AddPreference(Rows,TEXT("Diagnostic log level"),TEXT("Application diagnostics; Debug includes verbose detail."),&P::DiagnosticLevel,
                {TEXT("Off"),TEXT("Errors"),TEXT("Warnings"),TEXT("Info"),TEXT("Debug")},{0,1,2,3,4});
            AddFolderRow(Rows, TEXT("Shot recording directory"), &P::RecordingDirectory, false);
            AddPreference(Rows,TEXT("Shot recording detail"),TEXT("Basic: ball data and metadata. Full: also club data and simulation results. Applies to new shots."),&P::RecordingDetail,
                {TEXT("Basic"),TEXT("Full")},{0,1});
            Disabled(Rows,TEXT("Recording retention"),TEXT("Automatic retention is not implemented. Recordings are kept."));break;
        }
    }
    Body->AddSlot().FillHeight(1)[SNew(SHorizontalBox)+SHorizontalBox::Slot().AutoWidth().Padding(0,0,24,0)[SNew(SBox).WidthOverride(MenuStyle::NavWidth)[SNew(SScrollBox)+SScrollBox::Slot()[Nav]]]
        +SHorizontalBox::Slot().FillWidth(1)[SNew(SScrollBox)+SScrollBox::Slot()[Rows]]];
    Body->AddSlot().AutoHeight().Padding(0,18,0,0)[SNew(SHorizontalBox)
        // Every change saves as it is made; the footer only reports how the last one went.
        +SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[SNew(STextBlock).Font(HudStyle::Font("Regular",MenuStyle::SmallSize)).ColorAndOpacity(Style.LabelColor).Text_Lambda([this]{return FText::FromString(!SaveError.IsEmpty()?SaveError:DisplayNameEdit->bSaving?TEXT("Saving display name..."):!DisplayNameEdit->Error.IsEmpty()?DisplayNameEdit->Error:TEXT("All changes saved"));})]
        +SHorizontalBox::Slot().AutoWidth().Padding(MenuStyle::ButtonGap,0,0,0)[Button(TEXT("Reset All"),[this]{Dialog=ResetDialog;Rebuild();})]];
}
void SMainMenu::BuildPlayer(TSharedRef<SVerticalBox> Rows)
{
    using P=GolfSettings::FPreferences;
    // Sign-in acts at once, an avatar pick saves at once and the display name saves when its field commits. Signed out,
    // the profile and Shot history are not shown. Neither needs a page rebuild when the session changes: the account panel
    // rebuilds itself and the Shot history row's visibility follows HasProfile.
    UOpenGolfOnlineSubsystem* Online=OnlineService();
    if(Online&&Matches(TEXT("Account"),TEXT("Sign in, create account, profile, display name, avatar")))
    {
        // The avatar picker fills the profile's right half; a pick is kept for the account that made it.
        auto Avatars=[this]
        {
            return StaticCastSharedRef<SWidget>(SNew(SAvatarPicker).Tag(TEXT("AvatarPicker")).Online(OnlineService()).Style(Style)
                .Preferences([this]()->const GolfSettings::FPreferences&{return Prefs;})
                .OnPicked_Lambda([this](const FString& Id)
                {
                    const UOpenGolfOnlineSubsystem* Service=OnlineService();
                    Prefs.AvatarId=Id;Prefs.AvatarAccount=Service?Service->GetAccountKey():FString();
                    SaveNow();
                }));
        };
        Rows->AddSlot().AutoHeight()[SNew(SOpenGolfAccountPanel).Tag(TEXT("PlayerAccountPanel")).Online(Online).Style(Style).ShowHeading(false).DisplayNameEdit(DisplayNameEdit)
            .Page(EOpenGolfAccountPage::Account).ProfileAside(Avatars)];
    }
    const FString ShotsHelp=TEXT("Club averages and saved shots from the last 90 days.");
    if(Matches(TEXT("Shot history"),ShotsHelp))
    {
        // A fresh page each time: a cached one would reopen on the last club's shots with old data.
        AddRow(Rows,TEXT("Shot history"),ShotsHelp,Button(TEXT("View"),[this]{Pages.Remove(TEXT("shots"));Route=ERoute::Shots;bRebuildPending=true;}))
            ->SetVisibility(TAttribute<EVisibility>::CreateLambda([this]{return HasProfile()?EVisibility::Visible:EVisibility::Collapsed;}));
    }
    AddPreference(Rows,TEXT("Handedness"),TEXT("Player and device preference; measured launch directions stay unchanged."),&P::LeftHanded,{TEXT("Right"),TEXT("Left")},{0,1});
    AddPreference(Rows,TEXT("Distance units"),TEXT("Carry, total and long distances."),&P::DistanceUnits,{TEXT("Yards"),TEXT("Meters")},{0,1});
    AddPreference(Rows,TEXT("Putting units"),TEXT("Short distances and height."),&P::PuttingUnits,{TEXT("Feet"),TEXT("Meters")},{0,1});
    AddPreference(Rows,TEXT("Speed units"),TEXT("Ball speed and wind."),&P::SpeedUnits,{TEXT("MPH"),TEXT("KM/H"),TEXT("M/S")},{0,1,2});
}
void SMainMenu::AddFolderRow(TSharedRef<SVerticalBox> Rows,const TCHAR* Label,FString GolfSettings::FPreferences::*Member,bool bDiagnostic)
{
    // Folders are chosen, never typed: Browse opens the system's chooser and Default goes back to the standard folder.
    const FString Help=TEXT("Folder for new files. Browse to change it; Default returns to the standard folder.");
    if(!Matches(Label,Help))return;
    auto Resolved=[this,bDiagnostic]{return bDiagnostic?GolfSettings::DiagnosticPath(Prefs):GolfSettings::RecordingPath(Prefs);};
    const TSharedRef<SHorizontalBox> Buttons=SNew(SHorizontalBox);
    if(FolderPicker::Supported())
    {
        // The chooser may answer after this page, or the menu, is gone.
        const TWeakPtr<SMainMenu> Weak=SharedThis(this);
        Buttons->AddSlot().AutoWidth()[Button(TEXT("Browse"),[Weak,Label,Member,Resolved]
        {
            // A chosen folder saves at once; Commit checks it can be written and keeps the old one if not.
            FolderPicker::Pick(Label,Resolved(),
                [Weak,Member](const FString& Picked){if(const TSharedPtr<SMainMenu> Menu=Weak.Pin()){Menu->Prefs.*Member=Picked;Menu->SaveNow();}},
                [Weak](const FString& Reason){if(const TSharedPtr<SMainMenu> Menu=Weak.Pin())Menu->SaveError=Reason;});
        },false,MenuStyle::NavSize)];
    }
    const TSharedRef<SWidget> Default=Button(TEXT("Default"),[this,Member]{(Prefs.*Member).Empty();SaveNow();},false,MenuStyle::NavSize);
    Default->SetEnabled(TAttribute<bool>::CreateLambda([this,Member]{return !(Prefs.*Member).IsEmpty();}));
    Buttons->AddSlot().AutoWidth().Padding(FolderPicker::Supported()?MenuStyle::ButtonGap:0,0,0,0)[Default];
    const TSharedRef<SVerticalBox> Control=SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(HudStyle::Font("Regular",MenuStyle::SmallSize)).ColorAndOpacity(Style.TextColor).AutoWrapText(true)
            .Text_Lambda([Resolved]{return FText::FromString(Resolved());})]
        +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0,MenuStyle::ButtonGap,0,0)[Buttons];
    if (bDiagnostic) Control->SetTag(TEXT("DiagnosticDirectoryRow"));
    AddRow(Rows,Label,Help,Control,true,MenuStyle::PathControlWidth);
}
UCourseDownloads* SMainMenu::CourseDownloads() const
{
    if (CourseLibraryOverride.IsValid()) return CourseLibraryOverride.Get();
    const UGameInstance* Instance = Controller.IsValid() ? Controller->GetGameInstance() : nullptr;
    return Instance ? Instance->GetSubsystem<UCourseDownloads>() : nullptr;
}

void SMainMenu::AddCourseFolderRow(TSharedRef<SVerticalBox> Rows)
{
    const FString Label = TEXT("Course data directory");
    const FString Help = TEXT("Choose where to keep downloaded courses. Your library moves the next time you start the game.");
    if (!Matches(Label, Help)) return;
    TWeakObjectPtr<UCourseDownloads> Library = CourseDownloads();
    if (!Library.IsValid()) return;
    const TWeakPtr<SMainMenu> Weak = SharedThis(this);
    auto Report = [Weak](const FString& Error)
    {
        if (auto Menu = Weak.Pin()) Menu->SaveError = Error;
    };
    const auto Buttons = SNew(SHorizontalBox);
    if (FolderPicker::Supported())
    {
        Buttons->AddSlot().AutoWidth()[Button(TEXT("Browse"), [Library, Report]
        {
            if (Library.IsValid())
                FolderPicker::Pick(TEXT("Choose a folder for downloaded courses"), FPaths::GetPath(Library->ActiveDirectory()),
                    [Library, Report](const FString& Parent)
                    {
                        if (Library.IsValid()) Report(Library->QueueDirectory(Parent));
                    }, Report);
        }, false, MenuStyle::NavSize)];
    }
    const auto Default = Button(TEXT("Default"), [Library, Report]
    {
        if (Library.IsValid()) Report(Library->QueueDirectory(FString()));
    }, false, MenuStyle::NavSize);
    // A missing library can always go back to the standard folder, even when that is where it was.
    Default->SetEnabled(TAttribute<bool>::CreateLambda([Library]
    {
        return Library.IsValid() &&
            (!Library->IsDefaultDirectory() || !Library->PendingDirectory().IsEmpty() || !Library->IsLibraryAvailable());
    }));
    Buttons->AddSlot().AutoWidth().Padding(MenuStyle::ButtonGap,0)[Default];
    const auto Cancel = Button(TEXT("Cancel move"), [Library, Report]
    {
        if (Library.IsValid()) Report(Library->CancelDirectoryMove());
    }, false, MenuStyle::NavSize);
    Cancel->SetVisibility(TAttribute<EVisibility>::CreateLambda([Library]
    {
        return Library.IsValid() && !Library->PendingDirectory().IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    Buttons->AddSlot().AutoWidth()[Cancel];
    Buttons->SetEnabled(TAttribute<bool>::CreateLambda([Library]{ return Library.IsValid() && Library->CanChangeDirectory(); }));
    const auto Control = SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Font(HudStyle::Font("Regular",MenuStyle::SmallSize))
            .ColorAndOpacity(Style.TextColor).AutoWrapText(true).Text_Lambda([Library]
            {
                if (!Library.IsValid()) return FText::GetEmpty();
                FString Display = Library->ActiveDirectory();
                if (Library->IsMovingLibrary()) Display += TEXT("\n") + Library->Message();
                else if (!Library->PendingDirectory().IsEmpty()) Display += TEXT("\nAfter restart: ") + Library->PendingDirectory();
                if (!Library->StorageMessage().IsEmpty()) Display += TEXT("\n") + Library->StorageMessage();
                return FText::FromString(Display);
            })]
        +SVerticalBox::Slot().AutoHeight().Padding(0,MenuStyle::ButtonGap,0,0)[Buttons];
    Control->SetTag(TEXT("CourseDirectoryRow"));
    AddRow(Rows, Label, Help, Control, true, MenuStyle::PathControlWidth);
}

void SMainMenu::BuildUpdates(TSharedRef<SVerticalBox> Rows)
{
    if(!Matches(TEXT("Updates"),TEXT("Check for updates version")))return;
    // Checks in place; once an update is found, the same button opens the update screen.
    AddRow(Rows,TEXT("Updates"),FString(),SNew(SVerticalBox)
        +SVerticalBox::Slot().AutoHeight()[SNew(SButton).ButtonStyle(&Style.Button).Tag(TEXT("SettingsCheckUpdates"))
            .IsEnabled_Lambda([this]{const UGameUpdateSubsystem* U=Updater();return U&&(U->IsUpdateAvailable()||!U->IsBusy());})
            .OnClicked_Lambda([this]{if(UGameUpdateSubsystem* U=Updater()){if(U->IsUpdateAvailable())OpenUpdate();else U->Check();}return FReply::Handled();})
            [SNew(STextBlock).Font(HudStyle::Font("Regular",MenuStyle::NavSize)).ColorAndOpacity(Style.TextColor)
                .Text_Lambda([this]{return FText::FromString(UpdateText::ButtonLabel(Updater()));})]]
        +SVerticalBox::Slot().AutoHeight().Padding(0,4,0,0)[SNew(STextBlock).AutoWrapText(true).Font(HudStyle::Font("Regular",12)).ColorAndOpacity(Style.LabelColor)
            .Text_Lambda([this]{return FText::FromString(UpdateText::Status(Updater()));})],
        true,MenuStyle::ActionControlWidth);
}
FString SMainMenu::LiveStatus() const
{
    const UOpenLaunchMonitorSubsystem* M=Monitor();
    if(!M)return TEXT("Launch monitor unavailable.");
    const ELaunchMonitorConnectionState State=M->GetConnectionState();
    FString Status;
    if(M->GetProvider()==ELaunchMonitorProvider::OpenConnect)
    {
        switch(State)
        {
        case ELaunchMonitorConnectionState::Disconnected: Status=TEXT("Not listening."); break;
        case ELaunchMonitorConnectionState::Ready: Status=FString::Printf(TEXT("Ready: %s, on %s."),*M->GetDeviceName(),*M->GetOpenConnectAddress()); break;
        case ELaunchMonitorConnectionState::Connected: Status=FString::Printf(TEXT("Connector attached: %s, on %s."),*M->GetDeviceName(),*M->GetOpenConnectAddress()); break;
        default: Status=FString::Printf(TEXT("Listening on %s; waiting for a connector."),*M->GetOpenConnectAddress()); break;
        }
        FDateTime Last;
        if(State!=ELaunchMonitorConnectionState::Disconnected && M->GetOpenConnectLastMessageUtc(Last))
            Status+=FString::Printf(TEXT("  Last message %d s ago."),FMath::Max(0,int32((FDateTime::UtcNow()-Last).GetTotalSeconds())));
    }
    else
    {
        Status=StaticEnum<ELaunchMonitorConnectionState>()->GetDisplayNameTextByValue(int64(State)).ToString();
        if(!M->GetDeviceName().IsEmpty())Status+=TEXT(": ")+M->GetDeviceName();
        Status+=TEXT(".");
    }
    if(!M->GetLastError().IsEmpty())Status+=TEXT("\n")+M->GetLastError();
    return Status;
}
void SMainMenu::BuildLaunchMonitor(TSharedRef<SVerticalBox> Rows)
{
    using P=GolfSettings::FPreferences;
    const bool bOpenConnect=Prefs.Provider==int32(ELaunchMonitorProvider::OpenConnect);
    auto ProviderName=[](int32 Provider){return StaticEnum<ELaunchMonitorProvider>()->GetDisplayNameTextByValue(Provider).ToString();};

    // Connection choices act at once, like Connect and Disconnect: no Apply. The block below always shows the live connection.
    AddChoice(Rows,TEXT("Launch monitor"),TEXT("Switches immediately. Square Home connects over Bluetooth; Open Connect accepts shots from a connector app over TCP."),
        {TEXT("Square Home"),TEXT("Open Connect")},{0,1},[this]{return Prefs.Provider;},[this](int32 V){CommitNow([V](P& Prefs){Prefs.Provider=V;},ConnectionSaveError);});

    if(Matches(TEXT("Launch monitor connection status connect disconnect listening connector"),FString()))
    {
        const UOpenLaunchMonitorSubsystem* Live=Monitor();
        const bool bLiveOpenConnect=Live && Live->GetProvider()==ELaunchMonitorProvider::OpenConnect;
        Rows->AddSlot().AutoHeight().Padding(0,8,0,4)[Text(TEXT("Launch monitor connection"),24)];
        Rows->AddSlot().AutoHeight().Padding(0,0,0,6)[SNew(STextBlock).Font(HudStyle::Font("Regular",14)).AutoWrapText(true)
            .ColorAndOpacity_Lambda([this]{const UOpenLaunchMonitorSubsystem* M=Monitor();return FSlateColor(M?HudStyle::StateColor(M->GetConnectionState()):HudStyle::LabelColor());})
            .Text_Lambda([this,ProviderName]{const UOpenLaunchMonitorSubsystem* M=Monitor();
                return FText::FromString((M?ProviderName(int32(M->GetProvider()))+TEXT("  ·  "):FString())+LiveStatus());})];
        Rows->AddSlot().AutoHeight().Padding(0,0,0,10)[SNew(SHorizontalBox)
            +SHorizontalBox::Slot().AutoWidth().Padding(0,0,MenuStyle::ButtonGap,0)[Button(bLiveOpenConnect?TEXT("Start listening"):TEXT("Connect"),[this]{if(Controller.IsValid())Controller->ConnectLaunchMonitor();bRebuildPending=true;})]
            +SHorizontalBox::Slot().AutoWidth()[Button(bLiveOpenConnect?TEXT("Stop listening"):TEXT("Disconnect"),[this]{if(Controller.IsValid())Controller->DisconnectLaunchMonitor();bRebuildPending=true;})]];
    }

    if(bOpenConnect)
    {
        const FString PortHelp=TEXT("TCP port the connector sends to (default 4921); changes restart the listener. Set the same port in the connector.");
        if(Matches(TEXT("Connector port"),PortHelp))
            AddRow(Rows,TEXT("Connector port"),PortHelp,SNew(SEditableTextBox).Style(&Style.TextField.GetValue()).Font(HudStyle::Font("Regular",MenuStyle::NavSize))
                .Text_Lambda([this]{return FText::AsNumber(Prefs.OpenConnectPort,&FNumberFormattingOptions::DefaultNoGrouping());})
                .OnTextCommitted_Lambda([this](const FText& Value,ETextCommit::Type)
                {
                    // Anything but a whole number from 1 to 65535 leaves the port unchanged.
                    int32 Port=0;
                    if(Value.ToString().IsNumeric() && LexTryParseString(Port,*Value.ToString()) && Port>=1 && Port<=65535 && Port!=Prefs.OpenConnectPort)
                        CommitNow([Port](P& Prefs){Prefs.OpenConnectPort=Port;},ConnectionSaveError);
                    else
                        bRebuildPending=true;
                }));
        AddChoice(Rows,TEXT("Allow connectors on other PCs"),TEXT("On listens on every network interface for a connector on another computer on your local network; Windows may ask to allow it through the firewall. Connectors are not authenticated, so use this only on a trusted home network. Connections from outside private network ranges are refused."),
            {TEXT("Off (this PC only)"),TEXT("On (local network)")},{0,1},[this]{return Prefs.OpenConnectLan;},[this](int32 V){CommitNow([V](P& Prefs){Prefs.OpenConnectLan=V;},ConnectionSaveError);});
        const FString ConnectorHelp=FString::Printf(TEXT("Any connector that sends Open Connect v1 shots works, for example the Rapsodo MLM2PRO and FlightScope Mevo+ connector, SkyTrak (OpenSkyPlus2), the Garmin R10 connector and PiTrac.\nPoint the connector at %s:%d."),
            Prefs.OpenConnectLan?TEXT("this PC's network address"):TEXT("127.0.0.1"),Prefs.OpenConnectPort);
        if(Matches(TEXT("Compatible connectors"),ConnectorHelp))
            Rows->AddSlot().AutoHeight().Padding(0,0,0,MenuStyle::RowGap)[SNew(SBorder).BorderImage(&Style.Section).Padding(MenuStyle::RowPadding)
                [SNew(SVerticalBox)+SVerticalBox::Slot().AutoHeight()[Text(TEXT("Compatible connectors"),18)]+SVerticalBox::Slot().AutoHeight()[Text(ConnectorHelp,12,true)]]];
        Disabled(Rows,TEXT("Auto reconnect"),TEXT("Square Home only. The Open Connect listener keeps waiting when a connector disconnects."));
        Disabled(Rows,TEXT("Square spin mode"),TEXT("Square Home only. Connectors send the spin their launch monitor reports."));
    }
    else
    {
        AddPreference(Rows,TEXT("Auto reconnect"),TEXT("Reconnect when an established connection drops."),&P::Reconnect,{TEXT("Off"),TEXT("On")},{0,1});
        AddPreference(Rows,TEXT("Square spin mode"),TEXT("Choose measured or device-calculated spin."),&P::CalculatedSpin,{TEXT("Measured"),TEXT("Calculated")},{0,1});
    }
    Disabled(Rows,TEXT("Readiness sound"),TEXT("Visual readiness is available in-game; sound is not implemented yet."));
}
