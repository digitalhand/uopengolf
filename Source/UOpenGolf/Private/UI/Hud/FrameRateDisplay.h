// SPDX-License-Identifier: MIT
#pragma once

#include "Subsystems/LocalPlayerSubsystem.h"
#include "FrameRateDisplay.generated.h"

/** The player's FPS display preference lasts through map travel. */
UCLASS()
class UFrameRateDisplay : public ULocalPlayerSubsystem
{
    GENERATED_BODY()
public:
    bool bVisible = false;
};
