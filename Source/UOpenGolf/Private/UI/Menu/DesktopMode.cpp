// SPDX-License-Identifier: MIT
#include "UI/Menu/DesktopMode.h"
#include "GenericPlatform/GenericWindow.h"
#include "Widgets/SWindow.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

TOptional<FIntPoint> DesktopMode::OwnSize(const TSharedPtr<SWindow>& Window)
{
#if PLATFORM_WINDOWS
    const TSharedPtr<FGenericWindow> Native = Window ? Window->GetNativeWindow() : nullptr;
    if (!Native) return {};
    MONITORINFOEXW Monitor = {};
    Monitor.cbSize = sizeof(Monitor);
    if (!::GetMonitorInfoW(::MonitorFromWindow(static_cast<HWND>(Native->GetOSWindowHandle()), MONITOR_DEFAULTTONEAREST), &Monitor)) return {};
    // The stored mode; a full-screen program's mode change is temporary and is never stored.
    DEVMODEW Mode = {};
    Mode.dmSize = sizeof(Mode);
    if (!::EnumDisplaySettingsW(Monitor.szDevice, ENUM_REGISTRY_SETTINGS, &Mode) || Mode.dmPelsWidth == 0 || Mode.dmPelsHeight == 0) return {};
    return FIntPoint(int32(Mode.dmPelsWidth), int32(Mode.dmPelsHeight));
#else
    return {};
#endif
}
