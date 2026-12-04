// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"
#include "LaunchMonitorTypes.h"
#include "Misc/ScopeLock.h"

class UTexture2D;

/** What a course load waits for, in the order it happens. */
enum class ECourseLoadStage : uint8
{
    /** The level itself: the blocking load. */
    Map,
    /** The game mode places the tee, cup and ball. */
    Hole,
    /** Loads the level started in the background. */
    Assets,
    /** Shader and pipeline compiles; until they finish the first frames hitch or draw placeholders. */
    Shaders,
    /** Texture streaming, so the course does not sharpen in front of the player. */
    Textures,
    /** The minimap's top-down capture. */
    HoleMap,
    Done
};

/** The stages of a course load: their share of the bar, their status line and how long each may hold the screen. */
namespace CourseLoad
{
    inline constexpr int32 StageCount = static_cast<int32>(ECourseLoadStage::Done);
    /** After the level has loaded, the screen never stays longer than this (seconds), whatever is still pending. */
    inline constexpr double PostLoadCapS = 20.0;

    /** The share of the bar Stage fills; the level itself is most of the wait. The shares add up to 1. */
    float Weight(ECourseLoadStage Stage);
    /** The bar's fill once every stage before Stage is done: 0 for Map, 1 for Done. */
    float FractionBefore(ECourseLoadStage Stage);
    /** The longest Stage may hold the screen once it is the current one (seconds); a stage that never settles moves on. */
    double StageTimeoutS(ECourseLoadStage Stage);
    /** The status line, such as "Drawing the hole map…"; HoleNumber names the hole being set up. */
    FText StatusText(ECourseLoadStage Stage, int32 HoleNumber);
    /** "4 of 6" for the stage being worked on; empty once done. */
    FText StepText(ECourseLoadStage Stage);
    /** The launch monitor line under the bar, such as "Launch monitor connected". */
    FText MonitorText(ELaunchMonitorConnectionState State);
} // namespace CourseLoad

/** What the screen shows about the course, resolved before it shows. */
struct FCourseLoadInfo
{
    FText Name;
    /** Such as "18 holes  ·  Par 72  ·  6,512 yd". */
    FText Detail;
    /** The hole the round starts on, numbered from 1. */
    int32 FirstHole = 1;
    /** The course card; kept loaded by whoever shows the screen. Null shows no card. */
    UTexture2D* Preview = nullptr;
};

/** The changing part of the screen, copied between the game thread and the loading screen's thread. */
struct FCourseLoadSnapshot
{
    ECourseLoadStage Stage = ECourseLoadStage::Map;
    ELaunchMonitorConnectionState Monitor = ELaunchMonitorConnectionState::Disconnected;
    float Opacity = 1.0f;
};

/**
 * Written by UCourseLoadingSubsystem on the game thread and read by both copies of the screen: the one in the game
 * viewport, and the one the movie player draws on its own thread while the game thread is blocked loading the level.
 */
class FCourseLoadState
{
public:
    FCourseLoadSnapshot Get() const
    {
        FScopeLock Lock(&Mutex);
        return Snapshot;
    }

    void Set(const FCourseLoadSnapshot& Value)
    {
        FScopeLock Lock(&Mutex);
        Snapshot = Value;
    }

private:
    mutable FCriticalSection Mutex;
    FCourseLoadSnapshot Snapshot;
};
