// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
#include "Course/CourseLibraryMove.h"
#include "GenericPlatform/GenericPlatformFile.h"

/**
 * Where downloaded courses live: Saved/InstalledCourses, or a folder the player chose. A change is queued and the
 * files move at the next start, through RunPendingWork or CourseLibrary::RunStartupWork on a worker thread. One copy
 * of the game at a time holds the profile's lock.
 *
 * When the library is missing, for example because its drive is unplugged or has a new letter, Queue offers a way
 * back: Default starts a new library in the standard folder, and Browse to the library's new place reconnects it
 * without copying. Both take effect at the next start.
 */
class FCourseLibraryStorage
{
public:
    FCourseLibraryStorage() = default;
    ~FCourseLibraryStorage() { Close(); }
    FCourseLibraryStorage(const FCourseLibraryStorage&) = delete;
    FCourseLibraryStorage& operator=(const FCourseLibraryStorage&) = delete;

    /** Takes the profile's lock and reads where the library is. No files move here. */
    void Start(const FString& SavedDirectory);
    void Close();
    /** A previous library to clear, or a move to finish. */
    bool NeedsWork() const;
    /** Does the waiting work here and now. */
    void RunPendingWork();
    FCourseLibraryState Snapshot() const;
    const FCourseLibraryPlaces& Places() const { return Where; }
    /** Takes the outcome of CourseLibrary::RunStartupWork, on the thread that owns this storage. */
    void Apply(const FCourseLibraryResult& Result);

    /** Moves the library into Parent/InstalledCourses at the next start; an empty Parent means the standard folder. */
    FString Queue(const FString& Parent);
    FString Cancel();
    bool Available() const;
    bool IsDefault() const;
    FString Active, Pending, Message;
#if WITH_DEV_AUTOMATION_TESTS
    TFunction<void(const FString&)> BeforeFileCommit;
#endif

private:
    FString Recover(const FString& Next, bool bDefault);
    bool Save(const FCourseLibraryState& State) const { return CourseLibrary::SaveRecord(Where, State); }
    void Take(const FCourseLibraryState& State);
    FCourseLibraryPlaces Where;
    FString ActiveKey, MoveKey, Previous, PreviousKey;
#if PLATFORM_LINUX
    int ProfileLock = -1;
#else
    TUniquePtr<IFileHandle> ProfileLock;
#endif
    bool bLocked = false;
    bool bReadable = false;
    /** The active library's marker was found when the library was last read. */
    bool bFound = false;
    /** A recovery rewrote the record; the game uses it after a restart. */
    bool bRestartRequired = false;
};
