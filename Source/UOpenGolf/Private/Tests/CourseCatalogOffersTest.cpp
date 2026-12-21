// SPDX-License-Identifier: MIT
// The catalog never offers a course this build already has, as course plugins are in the editor: its card would sit
// beside the course's own, and a download would mount a pack over the plugin's content.
#if WITH_DEV_AUTOMATION_TESTS
#include "Course/CourseDownloads.h"
#include "Course/GolfCourseSubsystem.h"
#include "Engine/AssetManager.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tests/TestCourses.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace CourseCatalogOffersTestDetail
{
    FCoursePack Pack(const TCHAR* Id, const TCHAR* Name, const TCHAR* Definition)
    {
        FCoursePack Result;
        Result.Id = Id;
        Result.Name = Name;
        Result.Version = TEXT("3");
        Result.Definition = Definition;
        return Result;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseCatalogOffersTest, "UOpenGolf.Course.CatalogOffers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCourseCatalogOffersTest::RunTest(const FString&)
{
    using namespace CourseCatalogOffersTestDetail;
    const FString Sandbox = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString());
    const TStrongObjectPtr<UCourseDownloads> Downloads(NewObject<UCourseDownloads>(NewObject<UGameInstance>(GetTransientPackage())));
    Downloads->StartLibraryForTests(Sandbox / TEXT("Profile"));
    ON_SCOPE_EXIT
    {
        Downloads->StopLibraryForTests();
        IFileManager::Get().DeleteDirectory(*Sandbox, false, true);
    };
    // Hunter Ranch is a course plugin of this build; the other course is only in the catalog.
    UAssetManager* Manager = UAssetManager::GetIfInitialized();
    if (!TestNotNull(TEXT("The Asset Manager is running"), Manager))
        return false;
    UGolfCourseSubsystem::ScanCoursePlugins(*Manager);
    Downloads->SetCatalogForTests({
        Pack(TEXT("BuiltIn"), TEXT("Built In"), TestCourses::HunterPath),
        Pack(TEXT("Elsewhere"), TEXT("Elsewhere"), TEXT("/Elsewhere/DA_Elsewhere.DA_Elsewhere"))});
    const FCoursePack* BuiltIn = Downloads->FindEntry(TEXT("BuiltIn"));
    const FCoursePack* Remote = Downloads->FindEntry(TEXT("Elsewhere"));
    if (!TestNotNull(TEXT("The built-in entry is in the catalog"), BuiltIn) || !TestNotNull(TEXT("The remote entry is in the catalog"), Remote))
        return false;
    TestTrue(TEXT("A course the build has is not offered"), Downloads->IsBuiltIn(*BuiltIn));
    TestFalse(TEXT("A course the build lacks is offered"), Downloads->IsBuiltIn(*Remote));
    Downloads->Install(TEXT("BuiltIn"));
    TestTrue(TEXT("No download starts"), Downloads->DownloadingId().IsEmpty() && !Downloads->Busy());
    TestTrue(TEXT("The player is told why"), Downloads->Message().Contains(TEXT("already part of this build")));
    return true;
}
#endif
