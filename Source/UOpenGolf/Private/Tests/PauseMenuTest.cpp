// SPDX-License-Identifier: MIT
// The pause menu that Escape opens in Training: its way back to the main menu reads Exit training, asks first and says
// where it goes. A course round's pause menu reads Exit game instead (UOpenGolf.Visual.CourseBrowser).
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "RenderedPlay.h"
#include "UI/Menu/MainMenu.h"
#include "Widgets/Input/SButton.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPauseExitLabelsTest, "UOpenGolf.Menu.PauseExitLabels",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPauseExitLabelsTest::RunTest(const FString&)
{
    const TSharedRef<SMainMenu> Menu = SNew(SMainMenu);
    auto Refresh = [&]
    {
        Menu->Tick(FGeometry(), 0, 0);
        Menu->SlatePrepass(1.0f);
    };
    auto Button = [&](const TCHAR* Label) { return StaticCastSharedPtr<SButton>(RenderedPlay::FindButton(Menu, Label)); };

    Menu->Open();
    Refresh();
    TestFalse(TEXT("The home page has no Exit training"), Button(TEXT("Exit training")).IsValid());

    // Enter Training, then Escape: the home page is now the pause menu.
    Menu->EnterSession();
    Menu->Open();
    Refresh();
    TestTrue(TEXT("Escape in Training opens the pause menu"), Menu->IsPauseMenu());
    const TSharedPtr<SButton> Exit = Button(TEXT("Exit training"));
    if (!TestTrue(TEXT("Training's pause menu offers Exit training"), Exit.IsValid()))
        return false;
    TestFalse(TEXT("There is no Main menu button"), Button(TEXT("Main menu")).IsValid());
    TestFalse(TEXT("Exit game belongs to course rounds"), Button(TEXT("Exit game")).IsValid());
    TestTrue(TEXT("Exit to desktop stays"), Button(TEXT("Exit to desktop")).IsValid());

    Exit->SimulateClick();
    Refresh();
    TestTrue(TEXT("Exit training asks first"), RenderedPlay::HasText(Menu, TEXT("Exit training?")));
    TestTrue(TEXT("The question says the main menu opens"), RenderedPlay::HasText(Menu, TEXT("the main menu opens"), true));
    const TSharedPtr<SButton> Cancel = Button(TEXT("Cancel"));
    if (TestTrue(TEXT("The question offers Cancel"), Cancel.IsValid()))
    {
        Cancel->SimulateClick();
        Refresh();
    }
    TestFalse(TEXT("Cancel closes the question"), RenderedPlay::HasText(Menu, TEXT("Exit training?")));
    TestTrue(TEXT("Cancel stays on the pause menu"), Button(TEXT("Exit training")).IsValid());
    return true;
}
#endif
