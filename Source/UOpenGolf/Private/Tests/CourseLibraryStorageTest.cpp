// SPDX-License-Identifier: MIT
#include "Course/CourseLibraryStorage.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLibraryMoveTest, "UOpenGolf.Course.LibraryMove",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FCourseLibraryMoveTest::RunTest(const FString&)
{
    const FString Sandbox = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString());
    const FString Profile = Sandbox / TEXT("Profile"), Drive = Sandbox / TEXT("Drive");
    const FString Next = Drive / TEXT("InstalledCourses"), Receipt = TEXT("HunterRanch/pending.json");
    auto& Files = IFileManager::Get();
    FCourseLibraryStorage Initial;
    Initial.Start(Profile);
    FCourseLibraryStorage Concurrent;
    Concurrent.Start(Profile);
    TestFalse(TEXT("Another instance cannot change the same profile"), Concurrent.Available());
    FCourseLibraryStorage Separate;
    Separate.Start(Sandbox / TEXT("OtherProfile"));
    TestTrue(TEXT("A separate profile stays available"), Separate.Available());
    Separate.Close();
    Files.MakeDirectory(*(Initial.Active / TEXT("HunterRanch")), true);
    Files.MakeDirectory(*Drive, true);
    FFileHelper::SaveStringToFile(TEXT("pending revision"), *(Initial.Active / Receipt));
    TestFalse(TEXT("Reject a folder inside the library"), Initial.Queue(Initial.Active).IsEmpty());
    Files.MakeDirectory(*Next, true);
    FFileHelper::SaveStringToFile(TEXT("keep"), *(Next / TEXT("personal.txt")));
    TestFalse(TEXT("Occupied destination is rejected"), Initial.Queue(Drive).IsEmpty());
    Files.Delete(*(Next / TEXT("personal.txt")));
    TestTrue(TEXT("Queue move"), Initial.Queue(Drive).IsEmpty());
    TestTrue(TEXT("Cancel before restart"), Initial.Cancel().IsEmpty() && Initial.Pending.IsEmpty());
    TestTrue(TEXT("Queue move again"), Initial.Queue(Drive).IsEmpty());
    const FString Replacement = Sandbox / TEXT("Replacement");
    Files.MakeDirectory(*Replacement, true);
    TestTrue(TEXT("Change the requested drive"), Initial.Queue(Replacement).IsEmpty());
    TestTrue(TEXT("Return to the first drive"), Initial.Queue(Drive).IsEmpty());
    // A directory at the temporary record path makes the settings write fail.
    const FString BlockSave = Profile / TEXT("CourseLibrary.json.tmp");
    Files.MakeDirectory(*BlockSave, true);
    TestFalse(TEXT("Failed replacement is reported"), Initial.Queue(Replacement).IsEmpty());
    TestEqual(TEXT("Previous drive is still pending"), Initial.Pending, Next);
    Files.DeleteDirectory(*BlockSave, true);
    Files.DeleteDirectory(*Drive, true, true);
    Initial.Close();
    FCourseLibraryStorage Offline;
    Offline.Start(Profile);
    TestTrue(TEXT("The move waits for the start's work"), Offline.NeedsWork());
    Offline.RunPendingWork();
    TestTrue(TEXT("Missing destination preserves the old library"), Offline.Available() && Files.FileExists(*(Offline.Active / Receipt)));
    TestFalse(TEXT("Failure visible in settings"), Offline.Message.IsEmpty());
    Files.MakeDirectory(*Drive, true);
    Offline.Close();
    FCourseLibraryStorage Conflict;
    Conflict.BeforeFileCommit = [](const FString& Destination)
    {
        FFileHelper::SaveStringToFile(TEXT("player file"), *Destination);
    };
    Conflict.Start(Profile);
    Conflict.RunPendingWork();
    FString Contents;
    FFileHelper::LoadFileToString(Contents, *(Next / Receipt));
    TestEqual(TEXT("A file arriving during the copy survives"), Contents, FString(TEXT("player file")));
    TestTrue(TEXT("The conflict identifies the file"), Conflict.Message.Contains(Receipt));
    TestEqual(TEXT("The original library remains active"), Conflict.Active, Initial.Active);
    TestTrue(TEXT("The pending request survived reopening"), Conflict.Pending == Next);
    const FString NestedParent = Next / TEXT("Subfolder");
    Files.MakeDirectory(*NestedParent, true);
    TestFalse(TEXT("Reject a replacement inside the partial copy"), Conflict.Queue(NestedParent).IsEmpty());
    Files.DeleteDirectory(*NestedParent, true);
    // Replacing the move clears its own copy and leaves the player's file where it is.
    TestTrue(TEXT("A player's file does not block replacing the move"), Conflict.Queue(Replacement).IsEmpty());
    FFileHelper::LoadFileToString(Contents, *(Next / Receipt));
    TestEqual(TEXT("The player's file stays"), Contents, FString(TEXT("player file")));
    TestTrue(TEXT("The player is told where it stayed"), Conflict.Message.Contains(Next));
    TestFalse(TEXT("The partial copy's marker is gone"), Files.FileExists(*(Next / CourseLibrary::MarkerName)));
    // The player moves their file out, and the first drive becomes the destination again.
    Files.DeleteDirectory(*Next, false, true);
    TestTrue(TEXT("Return to the first drive after the conflict"), Conflict.Queue(Drive).IsEmpty());
    Conflict.Close();
    FCourseLibraryStorage Retry;
    Retry.Start(Profile);
    TestEqual(TEXT("The request survives a restart"), Retry.Pending, Next);
    Files.MakeDirectory(*BlockSave, true);
    TestFalse(TEXT("Replacement reports a failed save"), Retry.Queue(Replacement).IsEmpty());
    TestEqual(TEXT("Original request remains in memory"), Retry.Pending, Next);
    Files.DeleteDirectory(*BlockSave, true);
    Retry.Close();
    FCourseLibraryStorage Moved;
    Moved.Start(Profile);
    Moved.RunPendingWork();
    TestEqual(TEXT("Custom directory is active"), Moved.Active, Next);
    TestTrue(TEXT("Pending revision survived"), Files.FileExists(*(Next / Receipt)));
    TestFalse(TEXT("Old copy cleared"), Files.DirectoryExists(*Initial.Active));
    TestTrue(TEXT("Move back to default"), Moved.Queue({}).IsEmpty());
    Moved.Close();
    FCourseLibraryStorage Restored;
    Restored.Start(Profile);
    Restored.RunPendingWork();
    TestTrue(TEXT("Default library recovered"), Restored.IsDefault() && Files.FileExists(*(Restored.Active / Receipt)));
    TestFalse(TEXT("Custom copy cleared"), Files.DirectoryExists(*Next));
    Restored.Close();
    Files.DeleteDirectory(*Sandbox, false, true);
    return true;
}
#endif
