// SPDX-License-Identifier: MIT
#include "Course/CourseLibraryStorage.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseLibraryMoveTest, "UOpenGolf.Course.LibraryMove",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCourseLibraryMoveTest::RunTest(const FString&)
{
    const FString Sandbox = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString());
    const FString Profile = Sandbox / TEXT("Profile"), Drive = Sandbox / TEXT("Drive");
    const FString Next = Drive / TEXT("InstalledCourses"), Receipt = TEXT("HunterRanch/pending.json");
    auto& Files = IFileManager::Get();
    FCourseLibraryStorage Initial;
    Initial.Start(Profile);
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
    Files.DeleteDirectory(*Drive, true, true);
    Initial.Close();
    FCourseLibraryStorage Offline;
    Offline.Start(Profile);
    TestTrue(TEXT("Missing destination preserves the old library"), Offline.Available() && Files.FileExists(*(Offline.Active / Receipt)));
    TestFalse(TEXT("Failure visible in settings"), Offline.Message.IsEmpty());
    Files.MakeDirectory(*Drive, true);
    Offline.Close();
    FCourseLibraryStorage Moved;
    Moved.Start(Profile);
    TestEqual(TEXT("Custom directory is active"), Moved.Active, Next);
    TestTrue(TEXT("Pending revision survived"), Files.FileExists(*(Next / Receipt)));
    TestFalse(TEXT("Old copy cleared"), Files.DirectoryExists(*Initial.Active));
    TestTrue(TEXT("Move back to default"), Moved.Queue({}).IsEmpty());
    Moved.Close();
    FCourseLibraryStorage Restored;
    Restored.Start(Profile);
    TestTrue(TEXT("Default library recovered"), Restored.IsDefault() && Files.FileExists(*(Restored.Active / Receipt)));
    TestFalse(TEXT("Custom copy cleared"), Files.DirectoryExists(*Next));
    Files.DeleteDirectory(*Sandbox, false, true);
    return true;
}
#endif
