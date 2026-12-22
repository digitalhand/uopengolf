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
    /** The turf blades round the tee and along the hole, for a course that places them while playing (FOpenGolfTurfStreamer). */
    Turf,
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
    /** The stage's name without punctuation, such as "Loading the course"; HoleNumber names the hole being set up. */
    FText StageName(ECourseLoadStage Stage, int32 HoleNumber);
    /** The status line, such as "Drawing the hole map…"; HoleNumber names the hole being set up. */
    FText StatusText(ECourseLoadStage Stage, int32 HoleNumber);
    /**
     * The status line with what the engine is still preparing, such as "Loading the course. Preparing Textures and
     * Shaders."; in the shaders stage, which waits on just that, the list alone ("Preparing Shaders and Textures."). The
     * plain status line when Preparing is empty or the load is done.
     */
    FText StatusText(ECourseLoadStage Stage, int32 HoleNumber, const FText& Preparing);
    /** "A", "A and B", "A, B, and C". */
    FText ListText(TConstArrayView<FText> Items);
    /**
     * The kinds of asset the engine is still preparing (compiling), listed as the status line shows them, such as
     * "Textures, Shaders, and Static Meshes"; empty when there are none. KindsMask holds the kinds the last call found:
     * while they stay the same Previous is returned as is, so the text is built only when the list changes. Game thread only.
     */
    FText EnginePreparing(uint64& KindsMask, const FText& Previous);
    /** "4 of 6" for the stage being worked on; empty once done. */
    FText StepText(ECourseLoadStage Stage);
    /** The launch monitor line under the bar, such as "Launch monitor connected". */
    FText MonitorText(ELaunchMonitorConnectionState State);
    /**
     * Hides the engine's text in the top-left corner (GAreScreenMessagesEnabled) until every hold is released, then
     * puts back what was there before the first. Counted, because each game instance holds it (several play clients in
     * the editor) and they go in any order. Game thread only.
     */
    void HoldScreenMessages();
    void ReleaseScreenMessages();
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
    /** Same monotonic clock as Slate. Zero until travel starts. */
    double MapStart = 0.0;
    FText MapStatus;
    /**
     * What the engine is still preparing, listed: "Textures, Shaders, and Static Meshes"; empty when nothing is. The
     * status line names it, in place of the engine's own text in the corner of the screen.
     */
    FText Preparing;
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
