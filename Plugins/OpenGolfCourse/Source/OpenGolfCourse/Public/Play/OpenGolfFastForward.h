// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

namespace OpenGolfPlay
{
    /** Holding the fast-forward key plays a rolling ball this many times faster. */
    inline constexpr float FastForwardHoldRate = 4.0f;
    /**
     * A tap skips to where the ball stops at this rate: a 30 s roll is over in half a second. The world's
     * MaxGlobalTimeDilation (Config/DefaultGame.ini) must allow it.
     */
    inline constexpr float FastForwardSkipRate = 60.0f;
    /** A press released within this (real seconds) is a tap. */
    inline constexpr double FastForwardTapSeconds = 0.25;

    /**
     * A ball still rolling this long after it lands (real seconds the player has watched) skips to rest on its own, off
     * the green. The player picks the delay in these bounds and steps, or turns it off.
     */
    inline constexpr double AutoSkipMinSeconds = 3.5;
    inline constexpr double AutoSkipMaxSeconds = 6.5;
    inline constexpr double AutoSkipStepSeconds = 0.5;

    /**
     * The fast-forward key as the player uses it, in real time: held, the roll plays at FastForwardHoldRate; tapped,
     * it skips to rest at FastForwardSkipRate until Reset. Only a ball rolling on the ground is sped up, and only a tap
     * pressed while it rolls skips; a key held from the flight plays the roll fast once the ball lands.
     *
     * A roll that has lasted the player's delay also skips on its own (WatchRoll), at the same rate, but never on the
     * green: putts and balls running at the cup play at normal speed. The key works as before alongside it.
     */
    struct OPENGOLFCOURSE_API FOpenGolfFastForward
    {
        void Press(double RealSeconds, bool bRolling);
        void Release(double RealSeconds);
        /**
         * Called every frame with the real time since the last one. Time on the ground adds up from the first landing;
         * once it reaches AfterSeconds (0: never) the roll skips while the ball is off the green.
         */
        void WatchRoll(double RealDeltaSeconds, bool bRolling, bool bOnGreen, double AfterSeconds);
        /** The shot ended, a new one started, the ball was moved or a menu opened: normal speed until the next press. */
        void Reset();

        /** How much faster than normal the world should run now. */
        float Rate(bool bRolling) const;
        bool IsHeld() const { return bHeld; }
        /** A tap of the key skips this roll. */
        bool IsSkipping() const { return bSkipping; }
        /** The roll has lasted the player's delay off the green and skips on its own. */
        bool IsAutoSkipping() const { return bAutoSkipping; }

    private:
        double PressedAt = 0.0;
        double RolledSeconds = 0.0;
        bool bHeld = false;
        bool bPressedRolling = false;
        bool bSkipping = false;
        bool bAutoSkipping = false;
    };
} // namespace OpenGolfPlay
