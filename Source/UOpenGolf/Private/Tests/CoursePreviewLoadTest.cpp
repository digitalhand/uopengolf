// SPDX-License-Identifier: MIT
// A course installed while the game runs shows in the browser at once and its preview loads in the background, so
// installing or reinstalling one does not stop the menu while a texture of up to a megabyte is read.
#if WITH_DEV_AUTOMATION_TESTS
#include "Course/GolfCourseSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "GolfCourseDefinition.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCoursePreviewLoadTest, "UOpenGolf.Course.PreviewLoad",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCoursePreviewLoadTest::RunTest(const FString&)
{
    // An engine texture nothing in the game loads, so the test sees whether asking for the preview loads it at once.
    const FSoftObjectPath Texture(TEXT("/Engine/MaterialTemplates/Textures/T_multiMask.T_multiMask"));
    if (!TestNull(TEXT("The test texture is not loaded yet"), Texture.ResolveObject()))
        return true;
    // Not added to the course list: registering a made-up course would leave it in the asset manager for later tests.
    TStrongObjectPtr<UGolfCourseSubsystem> Courses(NewObject<UGolfCourseSubsystem>(NewObject<UGameInstance>()));
    TStrongObjectPtr<UGolfCourseDefinition> Course(NewObject<UGolfCourseDefinition>(GetTransientPackage(),
        MakeUniqueObjectName(GetTransientPackage(), UGolfCourseDefinition::StaticClass(), TEXT("PreviewLoadTestCourse"))));
    Course->Preview = TSoftObjectPtr<UTexture2D>(Texture);
    TSharedRef<int32> Loaded = MakeShared<int32>(0);
    Courses->OnPreviewLoaded.AddLambda([Loaded] { ++*Loaded; });

    Courses->RetainPreview(*Course);
    TestFalse(TEXT("Asking for the preview does not load it on the game thread"), Course->Preview.IsValid());
    TestTrue(TEXT("The course is waiting for its preview"), Courses->InstalledPreviews.Contains(FSoftObjectPath(Course.Get())));

    const double Deadline = FPlatformTime::Seconds() + 30.0;
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Courses, Course, Loaded, Deadline]
    {
        if (*Loaded == 0 && FPlatformTime::Seconds() < Deadline)
            return false;
        TestEqual(TEXT("The preview loads in the background and says so once"), *Loaded, 1);
        CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
        TestTrue(TEXT("The course keeps its preview"), Course->Preview.IsValid());
        Courses->RemoveCourse(FSoftObjectPath(Course.Get()));
        TestFalse(TEXT("Removing the course lets its preview go"), Courses->InstalledPreviews.Contains(FSoftObjectPath(Course.Get())));
        return true;
    }));
    return true;
}
#endif
