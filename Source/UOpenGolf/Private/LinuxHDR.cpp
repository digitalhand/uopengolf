// SPDX-License-Identifier: MIT
#include "LinuxHDR.h"
#include "RHI.h"

#if PLATFORM_LINUX
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "GenericPlatform/GenericWindow.h"
#include "HAL/IConsoleManager.h"
#include "Widgets/SWindow.h"
#include "SDL3/SDL_properties.h"
#include "SDL3/SDL_stdinc.h"
#include "SDL3/SDL_video.h"
#endif

namespace OpenGolfLinuxHDR
{
EMode ModeFromValue(int32 Value)
{
    return EMode(FMath::Clamp(Value, int32(EMode::Auto), int32(EMode::On)));
}

bool ResolveSupport(EMode Mode, bool bCompositorHDR)
{
    return Mode == EMode::On || (Mode == EMode::Auto && bCompositorHDR);
}

#if PLATFORM_LINUX
namespace
{
    // Unreal's Vulkan swapchain requests the HDR10 colour space for the ST2084 output devices.
    constexpr int32 OutputDeviceST2084 = 3; // ACES 1000 nit ST-2084
    constexpr int32 ColorGamutRec2020 = 2;
    constexpr int32 DefaultPeakNits = 1000;

    TAutoConsoleVariable<int32> CVarLinuxHDR(
        TEXT("uopengolf.LinuxHDR"), int32(EMode::Auto),
        TEXT("HDR output on Linux Vulkan. -1 (default): offered when the compositor shows HDR for the game window. ")
        TEXT("0: never offered. 1: always offered."),
        FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*)
        {
            // Turning support off must not leave HDR10 output selected.
            if (!RefreshSupport()) ConfigureOutput(false, 0);
        }),
        ECVF_Default);

    bool IsVulkan()
    {
        return GIsRHIInitialized && !GUsingNullRHI && GDynamicRHI &&
            GDynamicRHI->GetInterfaceType() == ERHIInterfaceType::Vulkan;
    }

    SDL_Window* GameWindow()
    {
        const UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport : nullptr;
        const TSharedPtr<SWindow> Window = Viewport ? Viewport->GetWindow() : nullptr;
        const TSharedPtr<FGenericWindow> Native = Window ? Window->GetNativeWindow() : nullptr;
        return Native ? static_cast<SDL_Window*>(Native->GetOSWindowHandle()) : nullptr;
    }

    // SDL reads Wayland colour management: HDR means headroom above SDR white on the window's output.
    bool CompositorShowsHDR()
    {
        if (SDL_Window* Window = GameWindow())
            return SDL_GetBooleanProperty(SDL_GetWindowProperties(Window), SDL_PROP_WINDOW_HDR_ENABLED_BOOLEAN, false);

        // Before the game window opens, any display showing HDR counts.
        int Count = 0;
        SDL_DisplayID* Displays = SDL_GetDisplays(&Count);
        bool bHDR = false;
        for (int Index = 0; Displays && Index < Count && !bHDR; ++Index)
            bHDR = SDL_GetBooleanProperty(SDL_GetDisplayProperties(Displays[Index]), SDL_PROP_DISPLAY_HDR_ENABLED_BOOLEAN, false);
        SDL_free(Displays);
        return bHDR;
    }

    void SetOption(const TCHAR* Name, int32 Value)
    {
        if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
            Variable->Set(Value, ECVF_SetByGameSetting);
    }
}

bool RefreshSupport()
{
    if (!IsVulkan()) return GRHISupportsHDROutput;
    const EMode Mode = ModeFromValue(CVarLinuxHDR.GetValueOnGameThread());
    GRHIGlobals.SupportsHDROutput = ResolveSupport(Mode, Mode == EMode::Auto && CompositorShowsHDR());
    return GRHISupportsHDROutput;
}

void ConfigureOutput(bool bEnabled, int32 PeakNits)
{
    if (!IsVulkan()) return;
    SetOption(TEXT("r.HDR.Display.OutputDevice"), bEnabled ? OutputDeviceST2084 : 0);
    SetOption(TEXT("r.HDR.Display.ColorGamut"), bEnabled ? ColorGamutRec2020 : 0);
    SetOption(TEXT("r.HDR.Display.MaxLuminance"), bEnabled ? (PeakNits > 0 ? PeakNits : DefaultPeakNits) : 0);
}

const TCHAR* UnavailableReason()
{
    return TEXT("HDR needs a Wayland session with HDR turned on for this display.");
}
#else
bool RefreshSupport()
{
    return GRHISupportsHDROutput;
}

void ConfigureOutput(bool, int32)
{
}

const TCHAR* UnavailableReason()
{
    return TEXT("HDR is unavailable on the current display.");
}
#endif
}
