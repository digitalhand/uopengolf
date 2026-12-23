// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "OpenGolfGameUserSettings.h"
#if WITH_EDITOR
#include "UI/Menu/DisplayOptions.h"
#include "HAL/IConsoleManager.h"
#include "RHI.h"

namespace DisplayOptionsTestDetail
{
    using namespace DisplayOptions;
    FFacts LinuxUltrawide()
    {
        FFacts F; F.bBorderlessIsFullscreen=true; F.Desktop={3440,1440}; F.WorkArea={3440,1394}; return F;
    }
    FFacts WindowsQhd()
    {
        FFacts F; F.bBorderlessIsFullscreen=false; F.RhiModes={{1280,720},{1920,1080},{2560,1440}}; F.Desktop={2560,1440}; F.WorkArea={2560,1400}; return F;
    }
    FString Describe(const TArray<FIntPoint>& Sizes)
    {
        FString S; for(const FIntPoint& P:Sizes) S+=FString::Printf(TEXT("%dx%d "),P.X,P.Y); return S;
    }
    bool Same(FAutomationTestBase* T,const TCHAR* What,const TArray<FIntPoint>& Actual,const TArray<FIntPoint>& Expected)
    {
        return T->TestEqual(FString(What)+TEXT(": ")+Describe(Actual),Actual,Expected);
    }
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDisplayResolutionsTest,"UOpenGolf.Menu.DisplayResolutions",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FDisplayResolutionsTest::RunTest(const FString&)
{
    using namespace DisplayOptions;
    using namespace DisplayOptionsTestDetail;
    const FFacts Linux=LinuxUltrawide(), Windows=WindowsQhd();
    const FIntPoint SavedByV006(3440,1394);

    // Linux, 3440x1440 with a panel: Fullscreen renders at aspect-matched sizes up to the desktop.
    Same(this,TEXT("Linux fullscreen"),Resolutions(Fullscreen,Linux,SavedByV006),{{2560,1080},{3440,1440}});
    TestEqual(TEXT("Saved work-area size snaps to the desktop"),Choose(Resolutions(Fullscreen,Linux,SavedByV006),SavedByV006,Linux.Desktop),FIntPoint(3440,1440));
    const TArray<FIntPoint> Windowed=Resolutions(DisplayOptions::Windowed,Linux,SavedByV006);
    Same(this,TEXT("Linux windowed"),Windowed,{{1280,720},{1280,800},{1366,768},{1440,900},{1600,900},{1680,1050},{1920,1080},{1920,1200},{2560,1080}});
    for(const FIntPoint& P:Windowed) TestTrue(TEXT("Window fits inside the work area"),P.X<3440 && P.Y<1394);

    // Windows, 2560x1440: exclusive fullscreen keeps the display's modes; Borderless renders at aspect-matched sizes.
    Same(this,TEXT("Windows fullscreen offers only the display's modes"),Resolutions(Fullscreen,Windows,{1600,900}),{{1280,720},{1920,1080},{2560,1440}});
    Same(this,TEXT("Windows fullscreen drops a current size above the desktop"),Resolutions(Fullscreen,Windows,{3840,2160}),{{1280,720},{1920,1080},{2560,1440}});
    Same(this,TEXT("Windows borderless"),Resolutions(Borderless,Windows,{2560,1440}),{{1280,720},{1366,768},{1600,900},{1920,1080},{2560,1440}});
    Same(this,TEXT("Windows windowed"),Resolutions(DisplayOptions::Windowed,Windows,{2560,1440}),{{1280,720},{1280,800},{1366,768},{1440,900},{1600,900},{1680,1050},{1920,1080},{1920,1200}});
    // A virtual mode above the desktop stays selectable, but is not what an unsupported window size turns into.
    FFacts Ultrawide=Windows; Ultrawide.RhiModes={{1280,720},{3440,1440},{3840,2160}}; Ultrawide.Desktop={3440,1440}; Ultrawide.WorkArea={3440,1392};
    TestEqual(TEXT("An unreported window size becomes the desktop size in fullscreen"),
        Choose(Resolutions(Fullscreen,Ultrawide,{2560,1080}),{2560,1080},Ultrawide.Desktop),FIntPoint(3440,1440));

    // Exclusive fullscreen at 1440x900 makes the system report that mode as the desktop.
    FFacts Lowered=Ultrawide; Lowered.Desktop={1440,900}; Lowered.WorkArea={1440,852};
    SetDesktop(Lowered,{3440,1440});
    TestEqual(TEXT("The desktop's own size is put back"),Lowered.Desktop,FIntPoint(3440,1440));
    TestEqual(TEXT("The work area keeps the same panels"),Lowered.WorkArea,FIntPoint(3440,1392));
    TestEqual(TEXT("Leaving a lowered fullscreen for borderless asks for the desktop's size"),
        Choose(Resolutions(Borderless,Lowered,{1440,900}),{1440,900},Lowered.Desktop),FIntPoint(3440,1440));
    TestTrue(TEXT("Leaving a lowered fullscreen for a window keeps its size"),Resolutions(DisplayOptions::Windowed,Lowered,{1440,900}).Contains(FIntPoint(1440,900)));

    // A scale derived in a desktop-sized mode belongs to that mode's resolution.
    TestEqual(TEXT("Borderless to fullscreen renders at full size"),OutputScale(Borderless,Fullscreen,75,Windows),100);
    TestEqual(TEXT("Borderless to windowed renders at full size"),OutputScale(Borderless,DisplayOptions::Windowed,51,Windows),100);
    TestEqual(TEXT("A chosen scale is kept between fullscreen and windowed"),OutputScale(DisplayOptions::Windowed,Fullscreen,85,Windows),85);
    TestEqual(TEXT("A chosen scale is kept within a mode"),OutputScale(Fullscreen,Fullscreen,75,Windows),75);
    FFacts Small=Windows; Small.WorkArea={1024,768};
    TestEqual(TEXT("No window fits a small work area"),Resolutions(DisplayOptions::Windowed,Small,{1024,768}).Num(),0);

    // Which modes are desktop-sized, and so rendered at the chosen size and scaled by the GPU.
    TestFalse(TEXT("Windows fullscreen is exclusive"),DesktopSized(Fullscreen,Windows));
    TestTrue(TEXT("Windows borderless is desktop-sized"),DesktopSized(Borderless,Windows));
    TestFalse(TEXT("Windowed is not desktop-sized"),DesktopSized(DisplayOptions::Windowed,Windows));
    TestTrue(TEXT("Linux fullscreen is desktop-sized"),DesktopSized(Fullscreen,Linux));
    FFacts NoModes=Windows; NoModes.RhiModes.Empty();
    TestTrue(TEXT("Fullscreen without display modes is desktop-sized"),DesktopSized(Fullscreen,NoModes));
    // Without somewhere to store a render resolution, a desktop-sized mode can only render at the desktop.
    FFacts NoStore=Linux; NoStore.bRenderResolution=false;
    Same(this,TEXT("Desktop only without render-resolution storage"),Resolutions(Fullscreen,NoStore,{1920,1080}),{{3440,1440}});
    Same(this,TEXT("Windowed is unaffected by render-resolution storage"),Resolutions(DisplayOptions::Windowed,NoStore,{1920,1080}),Windowed);

    // Mode lists and the mapping between shown and engine modes.
    TestEqual(TEXT("Linux offers Fullscreen and Windowed"),Modes(true).Values,TArray<int32>({0,2}));
    TestEqual(TEXT("Linux labels"),Modes(true).Labels,TArray<FString>({TEXT("Fullscreen"),TEXT("Windowed")}));
    TestEqual(TEXT("Windows offers three modes"),Modes(false).Values,TArray<int32>({0,1,2}));
    TestEqual(TEXT("Saved borderless shows as Fullscreen on Linux"),ShownMode(1,true),0);
    TestEqual(TEXT("Saved fullscreen shows as Fullscreen on Linux"),ShownMode(0,true),0);
    TestEqual(TEXT("Saved windowed shows as Windowed on Linux"),ShownMode(2,true),2);
    TestEqual(TEXT("Saved borderless shows as Borderless on Windows"),ShownMode(1,false),1);
    TestEqual(TEXT("Linux Fullscreen is sent as WindowedFullscreen"),EngineMode(0,true),1);
    TestEqual(TEXT("Linux Windowed is sent as Windowed"),EngineMode(2,true),2);
    TestEqual(TEXT("Windows Fullscreen is sent as Fullscreen"),EngineMode(0,false),0);
    TestEqual(TEXT("Windows Borderless is sent as WindowedFullscreen"),EngineMode(1,false),1);

    // Requests sent to the engine.
    FRequest R=Plan(Fullscreen,{2560,1080},Linux);
    TestEqual(TEXT("Linux fullscreen engine mode"),R.EngineMode,1);TestEqual(TEXT("Linux fullscreen window is the desktop"),R.ScreenResolution,FIntPoint(3440,1440));
    TestTrue(TEXT("Linux fullscreen renders at the choice"),R.RenderResolution.IsSet() && R.RenderResolution.GetValue()==FIntPoint(2560,1080));
    R=Plan(DisplayOptions::Windowed,{1920,1080},Linux);
    TestEqual(TEXT("Windowed engine mode"),R.EngineMode,2);TestEqual(TEXT("Windowed size is the choice"),R.ScreenResolution,FIntPoint(1920,1080));TestFalse(TEXT("Windowed has no render override"),R.RenderResolution.IsSet());
    R=Plan(Fullscreen,{1920,1080},Windows);
    TestEqual(TEXT("Exclusive engine mode"),R.EngineMode,0);TestEqual(TEXT("Exclusive mode size is the choice"),R.ScreenResolution,FIntPoint(1920,1080));TestFalse(TEXT("Exclusive has no render override"),R.RenderResolution.IsSet());
    R=Plan(Borderless,{1920,1080},Windows);
    TestEqual(TEXT("Borderless engine mode"),R.EngineMode,1);TestEqual(TEXT("Borderless window is the desktop"),R.ScreenResolution,FIntPoint(2560,1440));
    TestTrue(TEXT("Borderless renders at the choice"),R.RenderResolution.IsSet() && R.RenderResolution.GetValue()==FIntPoint(1920,1080));

    // Choosing within a list.
    TestEqual(TEXT("Offered size is kept"),Choose({{1280,720},{1920,1080}},{1280,720},{1920,1080}),FIntPoint(1280,720));
    TestEqual(TEXT("Unoffered size becomes the largest that fits"),Choose({{1920,1080},{1280,720}},{1600,900},{1920,1080}),FIntPoint(1920,1080));
    TestEqual(TEXT("Empty list keeps the current size"),Choose({},{1600,900},{1920,1080}),FIntPoint(1600,900));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRenderResolutionTest,"UOpenGolf.Menu.RenderResolution",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRenderResolutionTest::RunTest(const FString&)
{
    // Settings → Video needs the project class, which DefaultEngine.ini selects with GameUserSettingsClassName.
    TestNotNull(TEXT("The engine uses the project settings class"),GEngine?Cast<UOpenGolfGameUserSettings>(GEngine->GetGameUserSettings()):nullptr);
    auto* S=NewObject<UOpenGolfGameUserSettings>();
    // NewObject copies the class defaults, which carry this machine's saved GameUserSettings.ini; a render resolution
    // chosen in Settings › Video would otherwise be in use here. Start from a cleared state.
    S->ClearRenderResolution();
    S->SetFullscreenMode(EWindowMode::WindowedFullscreen);
    TestFalse(TEXT("No render resolution once cleared"),S->UsesRenderResolution());
    S->SetRenderResolution({1920,1080});
    TestTrue(TEXT("Render resolution in use"),S->UsesRenderResolution());
    TestEqual(TEXT("Render resolution read back"),S->GetRenderResolution(),FIntPoint(1920,1080));
    // Half the desktop, same aspect, is exactly half the render scale wherever the test runs.
    const FIntPoint Desktop=S->GetDesktopResolution();
    if(Desktop.X>=1280 && Desktop.Y>=720)
    {
        S->SetRenderResolution(Desktop/2);
        float Normalized,Current,Min,Max;S->GetResolutionScaleInformationEx(Normalized,Current,Min,Max);
        TestEqual(TEXT("Half the desktop renders at 50%"),Current,50.f,0.5f);
    }
    else AddInfo(TEXT("Desktop resolution unavailable; render-scale derivation not checked."));
    S->ClearRenderResolution();
    TestFalse(TEXT("Render resolution cleared"),S->UsesRenderResolution());
    TestEqual(TEXT("Falls back to the screen resolution"),S->GetRenderResolution(),S->GetScreenResolution());
    return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHDRPeakCalibrationTest, "UOpenGolf.Menu.HDRPeakCalibration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FHDRPeakCalibrationTest::RunTest(const FString&)
{
    using Settings = UOpenGolfGameUserSettings;
    TestEqual(TEXT("Auto is preserved"), Settings::ResolveHDRPeakNits(0, 1068), 0);
    TestEqual(TEXT("A supported manual peak is preserved"), Settings::ResolveHDRPeakNits(1000, 1068), 1000);
    TestEqual(TEXT("A saved peak above the display's capability falls back to Auto"), Settings::ResolveHDRPeakNits(2000, 1068), 0);
    TestEqual(TEXT("A display capable of 2000 nits can use that peak"), Settings::ResolveHDRPeakNits(2000, 2000), 2000);
    TestEqual(TEXT("Previously saved calibration survives unavailable metadata"), Settings::ResolveHDRPeakNits(1000, 0), 1000);
    return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVideoFeaturesTest, "UOpenGolf.Menu.VideoFeatures",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FVideoFeaturesTest::RunTest(const FString&)
{
    const FOpenGolfVideoFeatures Defaults;
    TestTrue(TEXT("TSR is the default"), Defaults.Upscaling == EOpenGolfUpscaling::TSR);
    TestFalse(TEXT("Enhanced TSR is opt-in"), Defaults.bEnhancedTSR);
    TestFalse(TEXT("New lighting features are opt-in"), Defaults.bLumen || Defaults.bLumenReflections || Defaults.bHardwareTracing);

    auto* Settings = GEngine ? Cast<UOpenGolfGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
    if (!TestNotNull(TEXT("Game user settings"), Settings)) return false;
    if (GUsingNullRHI)
    {
        TestFalse(TEXT("Headless mode cannot use HDR"), Settings->CanUseHDR());
        TestFalse(TEXT("Headless mode cannot use DLSS"), Settings->SupportsUpscaling(EOpenGolfUpscaling::DLSSQuality));
        const bool bPreviousHDR = Settings->IsHDREnabled();
        const bool bPreviousSeparateUI = Settings->IsHDRUILuminanceSeparate();
        const int32 PreviousPeak = Settings->IsHDRCalibrationUsed() ? Settings->GetMaximumHDRDisplayNits() : 0;
        const int32 PreviousScene = FMath::RoundToInt(Settings->GetHDRPaperWhiteNits());
        const int32 PreviousUI = FMath::RoundToInt(Settings->GetHDRUILuminanceNits());
        Settings->ApplyHDR(true, 600, 250, 150, true);
        Settings->ApplyNonResolutionSettings();
        TestTrue(TEXT("Unavailable HDR output preserves the saved request"), Settings->IsHDREnabled());
        TestTrue(TEXT("Unavailable HDR output preserves manual calibration"), Settings->IsHDRCalibrationUsed());
        TestEqual(TEXT("Unavailable HDR output preserves the saved peak"), Settings->GetMaximumHDRDisplayNits(), 600);
        TestFalse(TEXT("Headless viewport stays in SDR"), Settings->IsHDROutputActive());
        Settings->ApplyHDR(bPreviousHDR, PreviousPeak, PreviousScene, PreviousUI, bPreviousSeparateUI);
        return true;
    }

    const auto PreviousFeatures = Settings->GetVideoFeatures();
    const int32 PreviousGI = Settings->GetGlobalIlluminationQuality();
    const int32 PreviousReflections = Settings->GetReflectionQuality();
    auto CVar = [](const TCHAR* Name)
    {
        const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
        return Variable ? Variable->GetInt() : -1;
    };

    auto Features = Defaults;
    Features.bEnhancedTSR = true;
    Features.bLumen = true;
    Features.bLumenReflections = true;
    Settings->SetVideoFeatures(Features);
    Settings->SetGlobalIlluminationQuality(0);
    Settings->SetReflectionQuality(2);
    Settings->ApplyNonResolutionSettings();
    TestEqual(TEXT("Enhanced TSR history is applied"), CVar(TEXT("r.TSR.History.ScreenPercentage")), 200);
    TestEqual(TEXT("Low quality suppresses Lumen GI"), CVar(TEXT("r.DynamicGlobalIlluminationMethod")), 0);
    TestFalse(TEXT("Effective Lumen status is off at Low"), Settings->IsLumenActive());
    TestEqual(TEXT("Reflections wait for Lumen GI"), CVar(TEXT("r.ReflectionMethod")), 0);

    if (Settings->SupportsLumen())
    {
        Settings->SetGlobalIlluminationQuality(1);
        Settings->ApplyNonResolutionSettings();
        TestEqual(TEXT("Medium enables Lumen GI"), CVar(TEXT("r.DynamicGlobalIlluminationMethod")), 1);
        TestEqual(TEXT("High enables Lumen reflections"), CVar(TEXT("r.ReflectionMethod")), 1);
        TestTrue(TEXT("Effective Lumen status is on at Medium"), Settings->IsLumenActive());
        TestTrue(TEXT("Effective reflection status is on at High"), Settings->AreLumenReflectionsActive());
        if (Settings->SupportsHardwareTracing())
        {
            Features.bHardwareTracing = true;
            Settings->SetVideoFeatures(Features);
            Settings->ApplyNonResolutionSettings();
            TestTrue(TEXT("Hardware ray tracing applies when supported"), Settings->IsHardwareTracingActive());
            Settings->SetGlobalIlluminationQuality(0);
            Settings->ApplyNonResolutionSettings();
            TestFalse(TEXT("Disabling Lumen suppresses hardware ray tracing"), Settings->IsHardwareTracingActive());
        }
    }

    Settings->SetVideoFeatures(Defaults);
    Settings->ApplyNonResolutionSettings();
    TestEqual(TEXT("Standard TSR history is restored"), CVar(TEXT("r.TSR.History.ScreenPercentage")), 100);
    TestEqual(TEXT("Lumen GI can be disabled"), CVar(TEXT("r.DynamicGlobalIlluminationMethod")), 0);
    TestEqual(TEXT("Lumen reflections can be disabled"), CVar(TEXT("r.ReflectionMethod")), 0);
    for (const auto Mode : {EOpenGolfUpscaling::DLSSQuality, EOpenGolfUpscaling::DLAA})
    {
        Features = Defaults;
        Features.Upscaling = Mode;
        Settings->SetVideoFeatures(Features);
        Settings->ApplyUpscaling();
        const auto Expected = Settings->SupportsUpscaling(Mode) ? Mode : EOpenGolfUpscaling::TSR;
        TestTrue(TEXT("Upscaling applies when supported and falls back to TSR otherwise"), Settings->GetActiveUpscaling() == Expected);
    }

    Settings->SetVideoFeatures(PreviousFeatures);
    Settings->SetGlobalIlluminationQuality(PreviousGI);
    Settings->SetReflectionQuality(PreviousReflections);
    Settings->ApplyNonResolutionSettings();
    return true;
}
#endif
#endif
