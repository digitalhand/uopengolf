// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Docking/TabManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUOpenGolfEditorModuleTest, "UOpenGolfEditor.Module",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUOpenGolfEditorModuleTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("The editor tools' module is loaded"), FModuleManager::Get().IsModuleLoaded(TEXT("UOpenGolfEditor")));
    TestTrue(TEXT("It registers the Course Designer tab"), FGlobalTabmanager::Get()->HasTabSpawner(FName(TEXT("OpenGolfCourseDesigner"))));
    TestNotNull(TEXT("and the command that creates the wind indicator"),
        IConsoleManager::Get().FindConsoleObject(TEXT("uopengolf.CreateWindIndicatorAsset")));
    return true;
}
#endif
