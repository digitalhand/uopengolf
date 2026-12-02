// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

/**
 * HDR output on Linux. Unreal's Vulkan renderer never reports HDR output there, and its HDR metadata falls back to
 * sRGB. The game reports HDR output when the compositor shows HDR for the game window (Wayland colour management,
 * read through SDL) and selects HDR10 output, which Unreal's Vulkan swapchain turns into an HDR10 colour space.
 * Other platforms keep Unreal's own HDR handling.
 */
namespace OpenGolfLinuxHDR
{
    /** Values of uopengolf.LinuxHDR. */
    enum class EMode : int32
    {
        Auto = -1,
        Off = 0,
        On = 1,
    };

    EMode ModeFromValue(int32 Value);

    /** Whether HDR output is reported for Mode, given whether the compositor shows HDR for the game window. */
    bool ResolveSupport(EMode Mode, bool bCompositorHDR);

    /** Linux Vulkan: reports HDR output support to Unreal from uopengolf.LinuxHDR and the compositor, and returns it.
     *  Elsewhere: returns Unreal's own report. Game thread. */
    bool RefreshSupport();

    /** Linux Vulkan: selects HDR10 output (ST2084, Rec2020) peaking at PeakNits (0: 1000) when enabled, SDR otherwise. */
    void ConfigureOutput(bool bEnabled, int32 PeakNits);

    /** The menu's text when HDR cannot be turned on. */
    const TCHAR* UnavailableReason();
}
