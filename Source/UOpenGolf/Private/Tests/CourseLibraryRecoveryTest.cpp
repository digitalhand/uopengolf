// SPDX-License-Identifier: MIT
// The course library recovers from a missing drive or a damaged record, finishes a move after the library changed
// between starts, never lets a player's file block a cancel or a cleanup, and refuses links into the library.
#include "Course/CourseLibraryStorage.h"
#include "GameUpdateHash.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#if PLATFORM_LINUX
#include <unistd.h>
#endif

#if WITH_DEV_AUTOMATION_TESTS
namespace CourseLibraryRecoveryTestDetail
{
    FString NewSandbox()
    {
        return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString());
    }
    void Write(const FString& Path, const TCHAR* Text) { FFileHelper::SaveStringToFile(Text, *Path); }
    FString Read(const FString& Path)
    {
        FString Text;
        FFileHelper::LoadFileToString(Text, *Path);
        return Text;
    }
    /** What a game start does: open the profile's library and finish its waiting work. */
    void Restart(FCourseLibraryStorage& Storage, const FString& Profile)
    {
        Storage.Start(Profile);
        Storage.RunPendingWork();
    }
    CourseLibrary::FManifestEntry Recorded(const FString& Path)
    {
        return {IFileManager::Get().FileSize(*Path), GameUpdate::Sha256OfFile(Path)};
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLibraryRecoveryTest, "UOpenGolf.Course.LibraryRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCourseLibraryRecoveryTest::RunTest(const FString&)
{
    using namespace CourseLibraryRecoveryTestDetail;
    const FString Sandbox = NewSandbox(), Profile = Sandbox / TEXT("Profile");
    const FString Drive = Sandbox / TEXT("DriveE"), Relettered = Sandbox / TEXT("DriveF");
    const FString Receipt = TEXT("HunterRanch/installed.json");
    auto& Files = IFileManager::Get();
    ON_SCOPE_EXIT { Files.DeleteDirectory(*Sandbox, false, true); };
    {
        FCourseLibraryStorage Storage;
        Storage.Start(Profile);
        Write(Storage.Active / Receipt, TEXT("9"));
        Files.MakeDirectory(*Drive, true);
        TestTrue(TEXT("Queue a move to the drive"), Storage.Queue(Drive).IsEmpty());
    }
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, Profile);
        TestEqual(TEXT("The library moved to the drive"), Storage.Active, Drive / TEXT("InstalledCourses"));
    }
    // The drive comes back with another letter.
    TestTrue(TEXT("Reletter the drive"), Files.Move(*Relettered, *Drive));
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, Profile);
        TestFalse(TEXT("A missing drive leaves the library unavailable"), Storage.Available());
        TestFalse(TEXT("The player is told how to recover"), Storage.Message.IsEmpty());
        const FString Unrelated = Sandbox / TEXT("Unrelated");
        Files.MakeDirectory(*Unrelated, true);
        TestFalse(TEXT("A folder without the library is refused"), Storage.Queue(Unrelated).IsEmpty());
        TestTrue(TEXT("Browse to the drive's new letter reconnects it"), Storage.Queue(Relettered).IsEmpty());
        TestTrue(TEXT("Reconnecting waits for a restart"), !Storage.Available() && Storage.Message.Contains(TEXT("Restart")));
    }
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, Profile);
        TestTrue(TEXT("The reconnected library is available"), Storage.Available());
        TestEqual(TEXT("It is used where it is"), Storage.Active, Relettered / TEXT("InstalledCourses"));
        TestEqual(TEXT("Its courses are kept"), Read(Storage.Active / Receipt), FString(TEXT("9")));
        TestFalse(TEXT("Nothing was copied back to the standard folder"), Files.DirectoryExists(*(Profile / TEXT("InstalledCourses"))));
    }
    // The drive is gone for good.
    Files.DeleteDirectory(*Relettered, false, true);
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, Profile);
        TestFalse(TEXT("A lost drive leaves the library unavailable"), Storage.Available());
        TestTrue(TEXT("Default starts a new library"), Storage.Queue(FString()).IsEmpty());
        TestFalse(TEXT("The new library waits for a restart"), Storage.Available());
    }
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, Profile);
        TestTrue(TEXT("The standard folder is in use"), Storage.Available() && Storage.IsDefault());
    }
    // A damaged record.
    Write(Profile / TEXT("CourseLibrary.json"), TEXT("not json"));
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, Profile);
        TestFalse(TEXT("A damaged record leaves the library unavailable"), Storage.Available());
        Files.MakeDirectory(*Drive, true);
        TestFalse(TEXT("Only Default can replace a damaged record"), Storage.Queue(Drive).IsEmpty());
        TestTrue(TEXT("Default replaces a damaged record"), Storage.Queue(FString()).IsEmpty());
    }
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, Profile);
        TestTrue(TEXT("The replacement record works"), Storage.Available() && Storage.IsDefault());
        // Leave a record that names the standard folder.
        TestTrue(TEXT("Queue"), Storage.Queue(Drive).IsEmpty());
        TestTrue(TEXT("Cancel"), Storage.Cancel().IsEmpty());
    }
    // A portable copy of the game moves to another folder: the standard library moves with it.
    const FString MovedProfile = Sandbox / TEXT("MovedGame") / TEXT("Saved");
    Files.MakeDirectory(*FPaths::GetPath(MovedProfile), true);
    TestTrue(TEXT("Move the game's folder"), Files.Move(*MovedProfile, *Profile));
    {
        FCourseLibraryStorage Storage;
        Restart(Storage, MovedProfile);
        TestTrue(TEXT("The standard library follows the game's folder"), Storage.Available() && Storage.IsDefault());
        TestEqual(TEXT("It is inside the moved folder"), Storage.Active, CourseLibrary::Full(MovedProfile / TEXT("InstalledCourses")));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLibraryResumeTest, "UOpenGolf.Course.LibraryResume",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCourseLibraryResumeTest::RunTest(const FString&)
{
    using namespace CourseLibraryRecoveryTestDetail;
    const FString Sandbox = NewSandbox(), Profile = Sandbox / TEXT("Profile"), Drive = Sandbox / TEXT("Drive");
    const FString Next = Drive / TEXT("InstalledCourses");
    auto& Files = IFileManager::Get();
    ON_SCOPE_EXIT { Files.DeleteDirectory(*Sandbox, false, true); };
    FString Library;
    {
        FCourseLibraryStorage Storage;
        Storage.Start(Profile);
        Library = Storage.Active;
        Write(Library / TEXT("HunterRanch/installed.json"), TEXT("9"));
        Write(Library / TEXT("HunterRanch/9/Course.pak"), TEXT("revision 9"));
        Files.MakeDirectory(*Drive, true);
        TestTrue(TEXT("Queue a move"), Storage.Queue(Drive).IsEmpty());
    }
    // The first start copies one file, then meets a file the player put in the way.
    int32 Commits = 0;
    FString Blocked;
    {
        FCourseLibraryStorage First;
        First.BeforeFileCommit = [&Commits, &Blocked](const FString& Destination)
        {
            if (++Commits == 2)
            {
                Blocked = Destination;
                FFileHelper::SaveStringToFile(TEXT("player file"), *Destination);
            }
        };
        Restart(First, Profile);
        TestTrue(TEXT("The move stops at the player's file"), !Blocked.IsEmpty() && First.Message.Contains(Blocked));
        TestEqual(TEXT("The old library stays active"), First.Active, Library);
    }
    // Before the next start the course updates from revision 9 to 10, and the player moves their file out.
    Files.DeleteDirectory(*(Library / TEXT("HunterRanch/9")), false, true);
    Write(Library / TEXT("HunterRanch/10/Course.pak"), TEXT("revision 10"));
    Write(Library / TEXT("HunterRanch/installed.json"), TEXT("10"));
    Files.Delete(*Blocked);
    {
        FCourseLibraryStorage Second;
        Restart(Second, Profile);
        TestEqual(TEXT("The move finishes after the library changed"), Second.Active, Next);
        TestEqual(TEXT("The finished move leaves no message"), Second.Message, FString());
        TestEqual(TEXT("The updated receipt moved"), Read(Next / TEXT("HunterRanch/installed.json")), FString(TEXT("10")));
        TestEqual(TEXT("The new revision moved"), Read(Next / TEXT("HunterRanch/10/Course.pak")), FString(TEXT("revision 10")));
        TestFalse(TEXT("The replaced revision did not come along"), Files.DirectoryExists(*(Next / TEXT("HunterRanch/9"))));
        TestFalse(TEXT("The old library was cleared"), Files.DirectoryExists(*Library));
        TArray<FString> Bookkeeping;
        Files.FindFiles(Bookkeeping, *(Next / TEXT(".uopengolf-manifest-*")), true, false);
        TestEqual(TEXT("The manifest is deleted after the cleanup"), Bookkeeping.Num(), 0);
        const FString Other = Sandbox / TEXT("Other");
        Files.MakeDirectory(*Other, true);
        TestTrue(TEXT("Queue another move"), Second.Queue(Other).IsEmpty());
    }
    // That move meets a player's file too. Cancel move still finishes and keeps the file.
    {
        FString Kept;
        FCourseLibraryStorage Third;
        Third.BeforeFileCommit = [&Kept](const FString& Destination)
        {
            if (Kept.IsEmpty())
            {
                Kept = Destination;
                FFileHelper::SaveStringToFile(TEXT("player file"), *Destination);
            }
        };
        Restart(Third, Profile);
        const FString Destination = Sandbox / TEXT("Other/InstalledCourses");
        TestEqual(TEXT("The move waits"), Third.Pending, Destination);
        TestTrue(TEXT("Cancel move works around the player's file"), Third.Cancel().IsEmpty() && Third.Pending.IsEmpty());
        TestEqual(TEXT("The player's file is kept"), Read(Kept), FString(TEXT("player file")));
        TestTrue(TEXT("The player is told where it is"), Third.Message.Contains(Destination));
        TestFalse(TEXT("The partial copy's marker is gone"), Files.FileExists(*(Destination / CourseLibrary::MarkerName)));
    }
    // A cleanup that could not finish still works after the new library changed: the manifest decides, not the library.
    {
        const FString Old = Sandbox / TEXT("Cleanup/Old/InstalledCourses"), New = Sandbox / TEXT("Cleanup/New/InstalledCourses");
        const FCourseLibraryPlaces Places{Sandbox / TEXT("Cleanup/Saved/InstalledCourses"), Sandbox / TEXT("Cleanup/Saved/CourseLibrary.json")};
        Write(Old / TEXT("A/one.pak"), TEXT("one"));
        Write(Old / TEXT("A/two.json"), TEXT("two"));
        Write(Old / TEXT("mine.txt"), TEXT("player"));
        CourseLibrary::FManifest Manifest;
        Manifest.Add(TEXT("A/one.pak"), Recorded(Old / TEXT("A/one.pak")));
        Manifest.Add(TEXT("A/two.json"), Recorded(Old / TEXT("A/two.json")));
        // Since the move, the new library dropped two.json.
        Write(New / TEXT("A/one.pak"), TEXT("one"));
        Write(New / CourseLibrary::MarkerName, TEXT("cleanup"));
        TestTrue(TEXT("Save the manifest"), CourseLibrary::SaveManifest(New, TEXT("cleanup"), Manifest));
        FCourseLibraryState State;
        State.Active = New;
        State.ActiveKey = TEXT("cleanup");
        State.Previous = Old;
        const FCourseLibraryResult Result = CourseLibrary::FinishCleanup(Places, State, false);
        TestTrue(TEXT("The cleanup finishes"), Result.State.Previous.IsEmpty());
        TestFalse(TEXT("Copied files are deleted"), Files.FileExists(*(Old / TEXT("A/one.pak"))) || Files.FileExists(*(Old / TEXT("A/two.json"))));
        TestEqual(TEXT("The player's file stays"), Read(Old / TEXT("mine.txt")), FString(TEXT("player")));
        TestTrue(TEXT("The player is told where it is"), Result.Message.Contains(Old));
        TestFalse(TEXT("The manifest is deleted"), Files.FileExists(*(New / CourseLibrary::ManifestName(TEXT("cleanup")))));
        TestEqual(TEXT("The new library is untouched"), Read(New / TEXT("A/one.pak")), FString(TEXT("one")));
    }
    // A stop request leaves the move for the next start; a full run counts every file.
    {
        const FCourseLibraryPlaces Places{Sandbox / TEXT("Progress/Saved/InstalledCourses"), Sandbox / TEXT("Progress/Saved/CourseLibrary.json")};
        Write(Places.Default / TEXT("a.pak"), TEXT("a"));
        Write(Places.Default / TEXT("b/c.pak"), TEXT("c"));
        Files.MakeDirectory(*(Sandbox / TEXT("Progress/Drive")), true);
        FCourseLibraryState State;
        State.Active = Places.Default;
        State.Pending = Sandbox / TEXT("Progress/Drive/InstalledCourses");
        State.MoveKey = TEXT("progress");
        FCourseLibraryProgress Stopped;
        Stopped.bStop = true;
        const FCourseLibraryResult Paused = CourseLibrary::RunStartupWork(Places, State, Stopped);
        TestEqual(TEXT("A stop leaves the move pending"), Paused.State.Pending, State.Pending);
        TestEqual(TEXT("A stop copies nothing"), Stopped.Done.Load(), 0);
        FCourseLibraryProgress Progress;
        const FCourseLibraryResult Moved = CourseLibrary::RunStartupWork(Places, State, Progress);
        TestEqual(TEXT("The move finishes"), Moved.State.Active, State.Pending);
        TestTrue(TEXT("Progress counts every file"), Progress.Total.Load() == 2 && Progress.Done.Load() == 2);
    }
    TestFalse(TEXT("A drive without room is refused"), CourseLibrary::SpaceProblem(Sandbox, MAX_int64 / 2).IsEmpty());
    TestTrue(TEXT("A small library fits"), CourseLibrary::SpaceProblem(Sandbox, 1).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLibraryLinkTest, "UOpenGolf.Course.LibraryLinks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCourseLibraryLinkTest::RunTest(const FString&)
{
#if PLATFORM_LINUX
    using namespace CourseLibraryRecoveryTestDetail;
    const FString Sandbox = NewSandbox(), Profile = Sandbox / TEXT("Profile"), Drive = Sandbox / TEXT("Drive");
    const FString Alias = Sandbox / TEXT("Alias"), Outside = Sandbox / TEXT("outside.txt");
    auto& Files = IFileManager::Get();
    FCourseLibraryStorage Storage;
    Storage.Start(Profile);
    const FString Library = Storage.Active, LinkedFile = Library / TEXT("HunterRanch/linked.txt");
    ON_SCOPE_EXIT
    {
        unlink(TCHAR_TO_UTF8(*Alias));
        unlink(TCHAR_TO_UTF8(*LinkedFile));
        Files.DeleteDirectory(*Sandbox, false, true);
    };
    Write(Library / TEXT("HunterRanch/installed.json"), TEXT("9"));
    Write(Outside, TEXT("outside"));
    // A folder reached through a link into the library looks separate by name, but is inside it.
    TestEqual(TEXT("Link into the library"), symlink(TCHAR_TO_UTF8(*(Library / TEXT("HunterRanch"))), TCHAR_TO_UTF8(*Alias)), 0);
    TestTrue(TEXT("The link is seen"), CourseLibrary::IsLink(Alias));
    TestFalse(TEXT("A folder inside the library through a link is refused"), Storage.Queue(Alias).IsEmpty());
    // A linked file inside the library stops a move instead of being copied through.
    TestEqual(TEXT("Link out of the library"), symlink(TCHAR_TO_UTF8(*Outside), TCHAR_TO_UTF8(*LinkedFile)), 0);
    Files.MakeDirectory(*Drive, true);
    TestFalse(TEXT("A library with a link cannot be queued"), Storage.Queue(Drive).IsEmpty());
    FCourseLibraryState State = Storage.Snapshot();
    State.Pending = Drive / TEXT("InstalledCourses");
    State.MoveKey = TEXT("links");
    FCourseLibraryProgress Progress;
    const FCourseLibraryResult Result = CourseLibrary::Move(Storage.Places(), State, Progress);
    TestEqual(TEXT("A library with a link is not moved"), Result.State.Active, Library);
    TestFalse(TEXT("The player is told why"), Result.Message.IsEmpty());
    TestFalse(TEXT("Nothing is written to the destination"), Files.DirectoryExists(*State.Pending));
    TestEqual(TEXT("The linked file's target is untouched"), Read(Outside), FString(TEXT("outside")));
    Storage.Close();
#else
    AddInfo(TEXT("Symbolic links are created and checked on Linux only."));
#endif
    return true;
}
#endif
