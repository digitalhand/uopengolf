// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "LinuxHDR.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLinuxHDRSupportTest, "UOpenGolf.Menu.LinuxHDRSupport",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FLinuxHDRSupportTest::RunTest(const FString&)
{
    using OpenGolfLinuxHDR::EMode;
    using OpenGolfLinuxHDR::ResolveSupport;
    TestTrue(TEXT("Automatic follows a compositor that shows HDR"), ResolveSupport(EMode::Auto, true));
    TestFalse(TEXT("Automatic stays off when the compositor shows SDR"), ResolveSupport(EMode::Auto, false));
    TestTrue(TEXT("On reports HDR whatever the compositor shows"), ResolveSupport(EMode::On, false));
    TestFalse(TEXT("Off never reports HDR"), ResolveSupport(EMode::Off, true));
    TestEqual(TEXT("Out-of-range values clamp to Automatic"), OpenGolfLinuxHDR::ModeFromValue(-7), EMode::Auto);
    TestEqual(TEXT("Out-of-range values clamp to On"), OpenGolfLinuxHDR::ModeFromValue(9), EMode::On);
    return true;
}
#endif
