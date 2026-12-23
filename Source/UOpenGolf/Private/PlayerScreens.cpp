// SPDX-License-Identifier: MIT
#include "PlayerScreens.h"

#include "Engine/GameViewportClient.h"
#include "UI/Menu/CourseScorecard.h"
#include "UI/Menu/MainMenu.h"

void FPlayerScreens::CloseAll(UGameViewportClient* Viewport)
{
    Close(Viewport, Scorecard);
    Close(Viewport, DrillDialog);
    Close(Viewport, MainMenu);
    Close(Viewport, ReplayPanel);
}

void FPlayerScreens::Add(UGameViewportClient& Viewport, const TSharedRef<SWidget>& Widget, int32 Layer)
{
    Viewport.AddViewportWidgetContent(Widget, Layer);
}

void FPlayerScreens::Remove(UGameViewportClient& Viewport, const TSharedRef<SWidget>& Widget)
{
    Viewport.RemoveViewportWidgetContent(Widget);
}
