// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"

// UCourseDownloads reads the download catalog from [CourseDownloads] BaseUrl; without it the Courses page lists no
// downloads and says nothing. The release workflows publish packs to the same address (Assets/Scripts/publish_course.py),
// which the course host's CloudFront distribution serves only under its courses/ folder.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseCatalogAddressTest, "UOpenGolf.Course.CatalogAddress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCourseCatalogAddressTest::RunTest(const FString&)
{
    FString BaseUrl;
    const bool bFound = GConfig->GetString(TEXT("CourseDownloads"), TEXT("BaseUrl"), BaseUrl, GGameIni);
    TestTrue(TEXT("[CourseDownloads] BaseUrl is set in the game config"), bFound && !BaseUrl.IsEmpty());
    TestTrue(TEXT("BaseUrl uses HTTPS"), BaseUrl.StartsWith(TEXT("https://")));
    TestFalse(TEXT("BaseUrl has no trailing slash"), BaseUrl.EndsWith(TEXT("/")));
    TestTrue(TEXT("BaseUrl names the courses folder"), BaseUrl.EndsWith(TEXT("/courses")));
    return true;
}
#endif
