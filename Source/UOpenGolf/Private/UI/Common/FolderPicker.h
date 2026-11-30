// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

/**
 * The operating system's folder chooser: the shell dialog on Windows; on Linux, SDL's, which asks the desktop portal
 * and falls back to zenity. Settings never takes a typed folder.
 */
namespace FolderPicker
{
    bool Supported();

    /**
     * Shows the chooser over the game window, opened at Start. OnPicked gets the chosen folder; OnError gets the reason
     * when no chooser could be shown. Both run on the game thread, and a cancelled choice calls neither. The chooser may
     * still be open when this returns.
     */
    void Pick(const FString& Title, const FString& Start, TFunction<void(const FString&)> OnPicked, TFunction<void(const FString&)> OnError);

#if WITH_DEV_AUTOMATION_TESTS
    /**
     * Tests only: Pick asks Chooser instead of the operating system; unset means a cancel. An empty function restores
     * the real chooser.
     */
    void SetForTests(TFunction<TOptional<FString>()> Chooser);
#endif
}
