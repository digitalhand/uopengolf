// SPDX-License-Identifier: MIT
#include "Course/CourseLibraryStorage.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#if PLATFORM_LINUX
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace CourseLibraryStorageDetail
{
    const TCHAR* const Unavailable = TEXT(". Reconnect the drive and restart, Browse to the library's new place, or choose "
        "Default to start a new library in the standard folder.");
    const TCHAR* const ChooseDefault = TEXT("Could not read the saved course library location. Choose Default to start a "
        "new library in the standard folder.");
}

bool FCourseLibraryStorage::Available() const
{
    return bLocked && bReadable && bFound && !bRestartRequired;
}

bool FCourseLibraryStorage::IsDefault() const
{
    return FPaths::IsSamePath(Active, Where.Default);
}

bool FCourseLibraryStorage::NeedsWork() const
{
    return Available() && (!Previous.IsEmpty() || !Pending.IsEmpty());
}

FCourseLibraryState FCourseLibraryStorage::Snapshot() const
{
    return {Active, ActiveKey, Pending, MoveKey, Previous, PreviousKey};
}

void FCourseLibraryStorage::Take(const FCourseLibraryState& State)
{
    Active = State.Active;
    ActiveKey = State.ActiveKey;
    Pending = State.Pending;
    MoveKey = State.MoveKey;
    Previous = State.Previous;
    PreviousKey = State.PreviousKey;
    // The standard folder is always the right place, even after the player deleted it; another folder must carry
    // the library's marker, which a missing drive or an unrelated folder lacks.
    bFound = FPaths::IsSamePath(Active, Where.Default) || CourseLibrary::Matches(Active, ActiveKey);
}

void FCourseLibraryStorage::Apply(const FCourseLibraryResult& Result)
{
    Take(Result.State);
    Message = Result.Message;
}

void FCourseLibraryStorage::RunPendingWork()
{
    if (!NeedsWork()) return;
    FCourseLibraryProgress Progress;
    TFunction<void(const FString&)> BeforeCommit;
#if WITH_DEV_AUTOMATION_TESTS
    BeforeCommit = BeforeFileCommit;
#endif
    Apply(CourseLibrary::RunStartupWork(Where, Snapshot(), Progress, BeforeCommit));
}

void FCourseLibraryStorage::Close()
{
#if PLATFORM_LINUX
    if (ProfileLock >= 0)
    {
        close(ProfileLock);
        ProfileLock = -1;
    }
#else
    ProfileLock.Reset();
#endif
    bLocked = false;
}

void FCourseLibraryStorage::Start(const FString& SavedDirectory)
{
    using namespace CourseLibraryStorageDetail;
    Close();
    Where = {CourseLibrary::Full(SavedDirectory / TEXT("InstalledCourses")), CourseLibrary::Full(SavedDirectory / TEXT("CourseLibrary.json"))};
    FCourseLibraryState Standard;
    Standard.Active = Where.Default;
    Take(Standard);
    Message.Empty();
    bReadable = false;
    bRestartRequired = false;
    const FString Lock = Where.Record + TEXT(".lock");
    auto& Disk = IPlatformFile::GetPlatformPhysical();
    const FString Profile = FPaths::GetPath(Where.Record);
    if (CourseLibrary::IsLink(Lock) || !Disk.CreateDirectoryTree(*Profile))
    {
        Message = TEXT("Could not open the course library settings in ") + Profile;
        return;
    }
#if PLATFORM_LINUX
    ProfileLock = open(TCHAR_TO_UTF8(*Lock), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (ProfileLock < 0 || flock(ProfileLock, LOCK_EX | LOCK_NB) != 0)
#else
    // Opened without sharing, so a second copy of the game cannot open it until this one closes.
    ProfileLock.Reset(Disk.OpenWrite(*Lock, true));
    if (!ProfileLock)
#endif
    {
        Close();
        Message = TEXT("Could not lock the course library. Close other copies of the game and restart.");
        return;
    }
    bLocked = true;
    bReadable = true;
    if (!IFileManager::Get().FileExists(*Where.Record)) return;
    FCourseLibraryState Saved;
    if (!CourseLibrary::LoadRecord(Where, Saved))
    {
        bReadable = false;
        Message = ChooseDefault;
        return;
    }
    Take(Saved);
    if (!bFound) Message = TEXT("The course library is unavailable: ") + Active + Unavailable;
}

FString FCourseLibraryStorage::Queue(const FString& Parent)
{
    using namespace CourseLibrary;
    if (!bLocked) return Message.IsEmpty() ? FString(TEXT("The course library is unavailable.")) : Message;
    const FString Next = Parent.IsEmpty() ? Where.Default : Full(Parent / TEXT("InstalledCourses"));
    if (!Available()) return Recover(Next, Parent.IsEmpty());
    if (SamePlace(Active, Next)) return Cancel();
    if (!Pending.IsEmpty() && SamePlace(Pending, Next)) return {};
    if (IsLink(Active) || IsLink(Next) || Related(Active, Next))
        return TEXT("Choose a folder outside the current course library, without linked folders.");
    if (!Previous.IsEmpty() && Related(Previous, Next))
        return TEXT("Choose a folder outside the previous course library; it is cleared at the next start.");
    if (!Empty(Next)) return TEXT("The destination InstalledCourses directory must be empty.");
    if (!IFileManager::Get().DirectoryExists(*FPaths::GetPath(Next))) return TEXT("The selected drive is unavailable.");
    if (!Pending.IsEmpty() && Related(Pending, Next)) return TEXT("Choose a directory separate from the pending move.");
    const int64 Bytes = CourseBytes(Active);
    if (Bytes < 0) return TEXT("The course library contains a linked or unreadable item, so it cannot be moved.");
    const FString Space = SpaceProblem(FPaths::GetPath(Next), Bytes);
    if (!Space.IsEmpty()) return Space;
    FString Note;
    if (!Pending.IsEmpty() && !ClearPartialCopy(Snapshot(), Note)) return Note;
    FCourseLibraryState Queued = Snapshot();
    Queued.Pending = Next;
    Queued.MoveKey = FGuid::NewGuid().ToString();
    if (!Save(Queued)) return TEXT("Could not save the course directory change.");
    Take(Queued);
    Message = Note;
    return {};
}

FString FCourseLibraryStorage::Recover(const FString& Next, bool bDefault)
{
    using namespace CourseLibrary;
    FCourseLibraryState Recovered;
    if (bDefault)
    {
        // The standard folder needs no marker. The missing library's files stay wherever they are.
        Recovered.Active = Where.Default;
    }
    else
    {
        if (!bReadable || ActiveKey.IsEmpty() || IsLink(Next) || !Matches(Next, ActiveKey))
            return TEXT("That folder doesn't hold your course library. Choose the folder that does, or Default to start a "
                "new library in the standard folder.");
        Recovered = Snapshot();
        Recovered.Active = Next;
        if (!Recovered.Pending.IsEmpty() && Related(Recovered.Active, Recovered.Pending))
        {
            Recovered.Pending.Empty();
            Recovered.MoveKey.Empty();
        }
        if (!Recovered.Previous.IsEmpty() && Related(Recovered.Active, Recovered.Previous))
        {
            Recovered.Previous.Empty();
            Recovered.PreviousKey.Empty();
        }
    }
    if (!Save(Recovered)) return TEXT("Could not save the course directory change.");
    bRestartRequired = true;
    Message = (bDefault ? TEXT("Restart the game to start a new course library in ") : TEXT("Restart the game to use the course library in ")) +
        Recovered.Active + TEXT(".");
    return {};
}

FString FCourseLibraryStorage::Cancel()
{
    if (!bLocked || !bReadable || bRestartRequired) return Message;
    if (Pending.IsEmpty()) return {};
    FString Note;
    if (!CourseLibrary::ClearPartialCopy(Snapshot(), Note)) return Note;
    FCourseLibraryState Cancelled = Snapshot();
    Cancelled.Pending.Empty();
    Cancelled.MoveKey.Empty();
    if (!Save(Cancelled)) return TEXT("Could not cancel the course move.");
    Take(Cancelled);
    Message = Note;
    return {};
}
