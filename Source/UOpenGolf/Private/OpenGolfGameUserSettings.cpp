// SPDX-License-Identifier: MIT
#include "OpenGolfGameUserSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Scene.h"
#include "HAL/IConsoleManager.h"
#include "HDRHelper.h"
#include "LinuxHDR.h"
#include "RenderUtils.h"
#include "RHI.h"
#include "ContentStreaming.h"
#include "Templates/UnrealTemplate.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"
#if WITH_OPENGOLF_WIN_DLSS
#include "DLSSLibrary.h"
#include "Modules/ModuleManager.h"
#elif PLATFORM_LINUX
#include "OpenGolfLinuxDLSS.h"
#include "Modules/ModuleManager.h"
#endif

namespace
{
#if WITH_OPENGOLF_WIN_DLSS
    UDLSSMode ToDLSSMode(EOpenGolfUpscaling Mode)
    {
        return Mode == EOpenGolfUpscaling::DLAA ? UDLSSMode::DLAA : UDLSSMode::Quality;
    }
#elif PLATFORM_LINUX
    IOpenGolfLinuxDLSS* LinuxDLSS()
    {
        return FModuleManager::GetModulePtr<IOpenGolfLinuxDLSS>(TEXT("OpenGolfLinuxDLSS"));
    }
#endif

    void SetRendererOption(const TCHAR* Name, int32 Value)
    {
        if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
        {
            // These options also have startup defaults in RendererSettings.
            Variable->Set(Value, ECVF_SetByProjectSetting);
        }
    }

    int32 RendererOption(const TCHAR* Name)
    {
        const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
        return Variable ? Variable->GetInt() : 0;
    }

    TOptional<FDisplayInformation> GetViewportDisplay()
    {
        if (!GIsRHIInitialized || GUsingNullRHI) return {};

        FDisplayInformationArray Displays;
        RHIGetDisplaysInformation(Displays);

        const UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport : nullptr;
        const TSharedPtr<SWindow> Window = Viewport ? Viewport->GetWindow() : nullptr;
        if (!Window && Displays.Num() == 1) return Displays[0];
        if (!Window || Displays.IsEmpty()) return {};

        const FVector2D Min = Window->GetPositionInScreen();
        const FVector2D Size = Window->GetSizeInScreen();
        const FIntRect WindowRect(int32(Min.X), int32(Min.Y), int32(Min.X + Size.X), int32(Min.Y + Size.Y));
        const FDisplayInformation* BestDisplay = nullptr;
        int64 BestArea = 0;
        for (const FDisplayInformation& Display : Displays)
        {
            FIntRect Intersection = WindowRect;
            Intersection.Clip(Display.DesktopCoordinates);
            const int64 Area = int64(Intersection.Width()) * Intersection.Height();
            if (Area > BestArea)
            {
                BestArea = Area;
                BestDisplay = &Display;
            }
        }
        return BestDisplay ? TOptional<FDisplayInformation>(*BestDisplay) : TOptional<FDisplayInformation>();
    }
}

bool UOpenGolfGameUserSettings::SupportsLumen()
{
    return GIsRHIInitialized && !GUsingNullRHI && !IsRunningCommandlet() && DoesPlatformSupportLumenGI(GMaxRHIShaderPlatform);
}

bool UOpenGolfGameUserSettings::SupportsHardwareTracing()
{
    return SupportsLumen() && GRHISupportsInlineRayTracing &&
        IsRayTracingAllowed() && IsRayTracingEnableOnDemandSupported();
}

bool UOpenGolfGameUserSettings::IsLumenActive()
{
    return SupportsLumen() && RendererOption(TEXT("r.Lumen.DiffuseIndirect.Allow")) != 0 &&
        RendererOption(TEXT("r.DynamicGlobalIlluminationMethod")) == int32(EDynamicGlobalIlluminationMethod::Lumen);
}

bool UOpenGolfGameUserSettings::AreLumenReflectionsActive()
{
    return IsLumenActive() && RendererOption(TEXT("r.Lumen.Reflections.Allow")) != 0 &&
        RendererOption(TEXT("r.ReflectionMethod")) == int32(EReflectionMethod::Lumen);
}

bool UOpenGolfGameUserSettings::IsHardwareTracingActive()
{
    return IsLumenActive() && IsRayTracingEnabled() && RendererOption(TEXT("r.Lumen.HardwareRayTracing")) != 0;
}

void UOpenGolfGameUserSettings::ValidateSettings()
{
    // Unreal clears this field when the RHI cannot report HDR. Preserve valid saved preferences.
    const bool bPreserveHDR = IsVersionValid() && bUseHDRDisplayOutput;
    Super::ValidateSettings();
    bUseHDRDisplayOutput |= bPreserveHDR;
}

void UOpenGolfGameUserSettings::ApplyNonResolutionSettings()
{
    if (!IsVersionValid()) ValidateSettings();
    if (GIsRHIInitialized && !GUsingNullRHI && !IsRunningCommandlet())
    {
        // Linux: report HDR support before Unreal applies the saved HDR choice, and select the matching output.
        const bool bHDR = bUseHDRDisplayOutput && OpenGolfLinuxHDR::RefreshSupport() && IsHDRAllowed();
        OpenGolfLinuxHDR::ConfigureOutput(bHDR, IsHDRCalibrationUsed() ? GetMaximumHDRDisplayNits() : 0);
    }
    {
        // Unreal owns output selection for each window. Applying it may clear the requested
        // setting on a headless run or an SDR-only system.
        TGuardValue<bool> RequestedHDR(bUseHDRDisplayOutput, bUseHDRDisplayOutput);
        Super::ApplyNonResolutionSettings();
    }
    if (!GIsRHIInitialized || GUsingNullRHI || IsRunningCommandlet()) return;

    ApplyUpscaling();
    SetRendererOption(TEXT("r.TSR.History.ScreenPercentage"), VideoFeatures.bEnhancedTSR ? 200 : 100);

    const bool bLumen = VideoFeatures.bLumen && GetGlobalIlluminationQuality() >= 1 && SupportsLumen();
    SetRendererOption(TEXT("r.DynamicGlobalIlluminationMethod"), bLumen ? int32(EDynamicGlobalIlluminationMethod::Lumen) : 0);
    const bool bReflections = IsLumenActive() && VideoFeatures.bLumenReflections && GetReflectionQuality() >= 2;
    const bool bHardware = IsLumenActive() && VideoFeatures.bHardwareTracing && SupportsHardwareTracing();
    SetRendererOption(TEXT("r.ReflectionMethod"), bReflections ? int32(EReflectionMethod::Lumen) : 0);
    SetRendererOption(TEXT("r.Lumen.HardwareRayTracing"), bHardware);
    if (IConsoleVariable* RayTracing = IConsoleManager::Get().FindConsoleVariable(TEXT("r.RayTracing.Enable"));
        RayTracing && IsRayTracingEnableOnDemandSupported() && RayTracing->GetBool() != bHardware &&
        (RayTracing->GetFlags() & ECVF_SetByMask) <= ECVF_SetByProjectSetting)
    {
        // Mesh stream-ins must finish with the same ray tracing state they started with.
        auto& Streaming = IStreamingManager::Get();
        if (Streaming.IsTextureStreamingEnabled())
            Streaming.GetRenderAssetStreamingManager().BlockTillAllRequestsFinished();
        SetRendererOption(TEXT("r.RayTracing.Enable"), bHardware);
    }
}

bool UOpenGolfGameUserSettings::SupportsUpscaling(EOpenGolfUpscaling Mode)
{
    if (Mode == EOpenGolfUpscaling::TSR) return true;
    if (Mode != EOpenGolfUpscaling::DLAA && Mode != EOpenGolfUpscaling::DLSSQuality) return false;
    if (!GIsRHIInitialized || GUsingNullRHI || IsRunningCommandlet()) return false;
#if WITH_OPENGOLF_WIN_DLSS
    return FModuleManager::Get().IsModuleLoaded(TEXT("DLSS")) && UDLSSLibrary::IsDLSSModeSupported(ToDLSSMode(Mode));
#elif PLATFORM_LINUX
    auto* DLSS = LinuxDLSS();
    return DLSS && DLSS->SupportsDLSS();
#else
    return false;
#endif
}

void UOpenGolfGameUserSettings::ApplyUpscaling()
{
    ActiveUpscaling = EOpenGolfUpscaling::TSR;
    if (!GIsRHIInitialized || GUsingNullRHI || IsRunningCommandlet()) return;
#if WITH_OPENGOLF_WIN_DLSS
    const EOpenGolfUpscaling Mode = VideoFeatures.Upscaling;
    IConsoleVariable* ScreenPercentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
    static const FName DLSSOverride(TEXT("OpenGolfDLSS"));
    if (!FModuleManager::Get().IsModuleLoaded(TEXT("DLSS")) || !UDLSSLibrary::IsDLSSSupported())
    {
        if (ScreenPercentage) ScreenPercentage->Unset(ECVF_SetByGameOverride, DLSSOverride);
        return;
    }

    float Percentage = 100.f;
    bool bSupported = Mode != EOpenGolfUpscaling::TSR && SupportsUpscaling(Mode);
    if (bSupported && Mode == EOpenGolfUpscaling::DLSSQuality)
    {
        bool bFixed;
        float Min, Max, Sharpness;
        const FIntPoint OutputSize = GetFullscreenMode() == EWindowMode::WindowedFullscreen
            ? GetDesktopResolution() : GetScreenResolution();
        UDLSSLibrary::GetDLSSModeInformation(ToDLSSMode(Mode), FVector2D(OutputSize),
            bSupported, Percentage, bFixed, Min, Max, Sharpness);
    }
    if (bSupported && ScreenPercentage && Percentage > 0.f)
    {
        ScreenPercentage->Set(Percentage, ECVF_SetByGameOverride, DLSSOverride);
        const bool bPercentageApplied = FMath::IsNearlyEqual(ScreenPercentage->GetFloat(), Percentage);
        UDLSSLibrary::EnableDLSS(bPercentageApplied);
        if (bPercentageApplied && UDLSSLibrary::IsDLSSEnabled())
        {
            ActiveUpscaling = Mode;
            return;
        }
    }
    UDLSSLibrary::EnableDLSS(false);
    if (ScreenPercentage) ScreenPercentage->Unset(ECVF_SetByGameOverride, DLSSOverride);
#elif PLATFORM_LINUX
    const EOpenGolfUpscaling Mode = VideoFeatures.Upscaling;
    if (auto* DLSS = LinuxDLSS())
    {
        using LinuxMode = IOpenGolfLinuxDLSS::EMode;
        const LinuxMode Requested = Mode == EOpenGolfUpscaling::DLAA ? LinuxMode::DLAA
            : Mode == EOpenGolfUpscaling::DLSSQuality ? LinuxMode::Quality : LinuxMode::Off;
        if (!DLSS->SetMode(Requested)) DLSS->SetMode(LinuxMode::Off);
        if (DLSS->GetMode() != LinuxMode::Off) ActiveUpscaling = Mode;
    }
#endif
}

EOpenGolfUpscaling UOpenGolfGameUserSettings::GetActiveUpscaling() const
{
#if PLATFORM_LINUX
    if (ActiveUpscaling != EOpenGolfUpscaling::TSR)
        if (auto* DLSS = LinuxDLSS(); !DLSS || DLSS->GetMode() == IOpenGolfLinuxDLSS::EMode::Off)
            return EOpenGolfUpscaling::TSR;
#endif
    return ActiveUpscaling;
}

bool UOpenGolfGameUserSettings::CanUseHDR() const
{
    if (!GIsRHIInitialized || GUsingNullRHI) return false;
    OpenGolfLinuxHDR::RefreshSupport();
    if (!SupportsHDRDisplayOutput() || !IsHDRAllowed()) return false;

    const auto Display = GetViewportDisplay();
    return !Display || Display->bHDRSupported;
}

const TCHAR* UOpenGolfGameUserSettings::GetHDRUnavailableReason()
{
    return OpenGolfLinuxHDR::UnavailableReason();
}

int32 UOpenGolfGameUserSettings::GetHDRDisplayPeakNits() const
{
    const auto Display = GetViewportDisplay();
    return Display && Display->bHDRSupported ? FMath::FloorToInt(Display->MaximumLuminanceInNits) : 0;
}

int32 UOpenGolfGameUserSettings::ResolveHDRPeakNits(int32 RequestedNits, int32 DisplayPeakNits)
{
    return RequestedNits > 0 && (DisplayPeakNits <= 0 || RequestedNits <= DisplayPeakNits) ? RequestedNits : 0;
}

bool UOpenGolfGameUserSettings::IsHDROutputActive() const
{
    const UGameViewportClient* Client = GEngine ? GEngine->GameViewport : nullptr;
    return Client && Client->Viewport && Client->Viewport->GetSceneHDREnabled();
}

void UOpenGolfGameUserSettings::ApplyHDR(bool bEnabled, int32 PeakNits, int32 SceneNits, int32 UINits, bool bSeparateUI)
{
    SetHDRCalibrationUsed(PeakNits > 0);
    SetMaximumHDRDisplayNits(PeakNits > 0 ? PeakNits : 1000);
    SetHDRPaperWhiteNits(SceneNits);
    SetHDRUILuminanceSeparate(bSeparateUI);
    SetHDRUILuminanceNits(UINits);
    // On Linux, the output device must change with HDR; Unreal sets only r.HDR.EnableHDROutput.
    OpenGolfLinuxHDR::ConfigureOutput(bEnabled && OpenGolfLinuxHDR::RefreshSupport() && IsHDRAllowed(), PeakNits);
    {
        TGuardValue<bool> RequestedHDR(bUseHDRDisplayOutput, bEnabled);
        SetHDREnabled(bEnabled && GIsRHIInitialized && !GUsingNullRHI);
        IConsoleManager::Get().CallAllConsoleVariableSinks();
    }
    bUseHDRDisplayOutput = bEnabled;
}

void UOpenGolfGameUserSettings::SetRenderResolution(FIntPoint Size)
{
    DesiredScreenWidth = Size.X;
    DesiredScreenHeight = Size.Y;
    bUseDesiredScreenHeight = true;
    UpdateResolutionQuality();
}

void UOpenGolfGameUserSettings::ClearRenderResolution()
{
    bUseDesiredScreenHeight = false;
}

FIntPoint UOpenGolfGameUserSettings::GetRenderResolution() const
{
    return bUseDesiredScreenHeight ? FIntPoint(DesiredScreenWidth, DesiredScreenHeight) : GetScreenResolution();
}
