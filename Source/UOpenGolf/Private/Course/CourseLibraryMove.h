// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
#include "Course/CourseLibraryFiles.h"
#include "Templates/Atomic.h"

/** Shared with the thread that moves the library: files done, the total, and a request to stop between files. */
struct FCourseLibraryProgress
{
    TAtomic<int32> Done{0};
    TAtomic<int32> Total{0};
    TAtomic<bool> bStop{false};
};

struct FCourseLibraryResult
{
    FCourseLibraryState State;
    /** For the player. Empty when the work finished cleanly. */
    FString Message;
};

/**
 * The file work of a course library move. These functions touch only files and the record, never the game, so the
 * startup work can run on a worker thread. Each one returns a new state and leaves its input alone.
 */
namespace CourseLibrary
{
    /** Clears the previous library, then finishes a pending move. A stop request returns between files. */
    FCourseLibraryResult RunStartupWork(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State,
        FCourseLibraryProgress& Progress, const TFunction<void(const FString&)>& BeforeCommit = {});

    /**
     * Copies the active library into the pending folder file by file, each verified by SHA-256 and never replacing a
     * file, then makes it active and clears the old one. A file the manifest does not list is the player's: the move
     * stops and names it. A file an earlier attempt copied is replaced when the library has changed since.
     */
    FCourseLibraryResult Move(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State,
        FCourseLibraryProgress& Progress, const TFunction<void(const FString&)>& BeforeCommit = {});

    /**
     * Deletes the previous library's files that the manifest says the move copied. Other files stay where they are
     * and are reported once. A file that cannot be deleted keeps the previous library listed so the next start tries
     * again, unless bAbandonOnFailure, which reports the folder and forgets it.
     */
    FCourseLibraryResult FinishCleanup(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State,
        bool bAbandonOnFailure);

    /**
     * Removes the files a pending move copied, without reading their contents. Files it did not copy stay, and
     * OutMessage names their folder. False with OutMessage set when the copy could not be cleared.
     */
    bool ClearPartialCopy(const FCourseLibraryState& State, FString& OutMessage);
}
