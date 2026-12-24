// SPDX-License-Identifier: MIT
#pragma once

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"

/** Text helpers for HUD widgets that paint themselves. */
namespace HudText
{
    /** Text's size in local units; zero when it is empty or Slate is not running. */
    inline FVector2f Measure(const FString& Text, const FSlateFontInfo& Font)
    {
        if (Text.IsEmpty() || !FSlateApplication::IsInitialized())
            return FVector2f::ZeroVector;
        return FVector2f(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font));
    }
} // namespace HudText
