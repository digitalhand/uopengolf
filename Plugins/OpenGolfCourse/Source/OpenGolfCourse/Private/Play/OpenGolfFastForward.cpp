// SPDX-License-Identifier: MIT
#include "Play/OpenGolfFastForward.h"

namespace OpenGolfPlay
{
    void FOpenGolfFastForward::Press(double RealSeconds, bool bRolling)
    {
        if (bHeld)
            return;
        bHeld = true;
        PressedAt = RealSeconds;
        bPressedRolling = bRolling;
    }

    void FOpenGolfFastForward::Release(double RealSeconds)
    {
        if (!bHeld)
            return;
        bHeld = false;
        if (bPressedRolling && RealSeconds - PressedAt <= FastForwardTapSeconds)
            bSkipping = true;
    }

    void FOpenGolfFastForward::WatchRoll(double RealDeltaSeconds, bool bRolling, bool bOnGreen, double AfterSeconds)
    {
        if (bRolling)
            RolledSeconds += FMath::Max(RealDeltaSeconds, 0.0);
        bAutoSkipping = bRolling && !bOnGreen && AfterSeconds > 0.0 && RolledSeconds >= AfterSeconds;
    }

    void FOpenGolfFastForward::Reset()
    {
        bHeld = false;
        bPressedRolling = false;
        bSkipping = false;
        bAutoSkipping = false;
        RolledSeconds = 0.0;
    }

    float FOpenGolfFastForward::Rate(bool bRolling) const
    {
        if (!bRolling)
            return 1.0f;
        return bSkipping || bAutoSkipping ? FastForwardSkipRate : bHeld ? FastForwardHoldRate : 1.0f;
    }
} // namespace OpenGolfPlay
