// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

class SCourseScorecard;
class SMainMenu;
class SWidget;
class UGameViewportClient;

/**
 * The player's screens on the game viewport: the test-shot panel, a drill's dialog, the main menu and the scorecard. Each
 * is added at its own layer (HudLayers) and taken off when it closes; CloseAll at the end of play lets go of every one,
 * even when the viewport is already gone. When and how each opens, and the input it takes, is the controller's.
 */
struct UOPENGOLF_API FPlayerScreens
{
    TSharedPtr<SWidget> ReplayPanel;
    TSharedPtr<SWidget> DrillDialog;
    TSharedPtr<SMainMenu> MainMenu;
    TSharedPtr<SCourseScorecard> Scorecard;

    /** Puts Widget in Slot and on the viewport at Layer, closing what the slot held. False, keeping nothing, without a viewport. */
    template <class T, class U>
    bool Show(UGameViewportClient* Viewport, TSharedPtr<T>& Slot, const TSharedRef<U>& Widget, int32 Layer)
    {
        Close(Viewport, Slot);
        if (!Viewport)
            return false;
        Slot = Widget;
        Add(*Viewport, Widget, Layer);
        return true;
    }

    /** Takes Slot's widget off the viewport, if there is one, and lets it go. */
    template <class T>
    void Close(UGameViewportClient* Viewport, TSharedPtr<T>& Slot)
    {
        if (Viewport && Slot)
            Remove(*Viewport, Slot.ToSharedRef());
        Slot.Reset();
    }

    void CloseAll(UGameViewportClient* Viewport);

private:
    static void Add(UGameViewportClient& Viewport, const TSharedRef<SWidget>& Widget, int32 Layer);
    static void Remove(UGameViewportClient& Viewport, const TSharedRef<SWidget>& Widget);
};
