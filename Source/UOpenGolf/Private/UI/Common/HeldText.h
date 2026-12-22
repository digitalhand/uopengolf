// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

/**
 * The text for the last string shown, made again only when the string changes. A label bound to a lambda is asked for
 * its text every frame; holding it saves making a new text each time, as SRangeHud does for its tiles.
 */
struct FHeldText
{
    const FText& Get(const FString& Shown)
    {
        if (!bHeld || !Shown.Equals(Source, ESearchCase::CaseSensitive))
        {
            Source = Shown;
            Text = FText::FromString(Shown);
            bHeld = true;
        }
        return Text;
    }

private:
    FString Source;
    FText Text;
    bool bHeld = false;
};
