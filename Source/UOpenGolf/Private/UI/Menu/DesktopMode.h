// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

class SWindow;

namespace DesktopMode
{
    /**
     * The size the desktop returns to on Window's display once exclusive Fullscreen ends. While exclusive Fullscreen
     * lowers the display mode, Slate and UGameUserSettings report the lowered mode as the desktop. Unset where the
     * platform has no exclusive modes, or when the system cannot say.
     */
    TOptional<FIntPoint> OwnSize(const TSharedPtr<SWindow>& Window);
}
