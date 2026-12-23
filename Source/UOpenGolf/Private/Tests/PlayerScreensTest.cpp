// SPDX-License-Identifier: MIT
// The player's screens on the game viewport (FPlayerScreens): each has its own layer, in the order they cover one
// another, and closing them lets go of every widget even when the viewport is already gone. The menu, scorecard and
// drill tests open them in play.
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "PlayerScreens.h"
#include "UI/Common/HudLayers.h"
#include "Widgets/SNullWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerScreensTest, "UOpenGolf.Menu.PlayerScreens",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayerScreensTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("The test-shot panel sits over the HUD's controls"), HudLayers::TestShotPanel > HudLayers::Controls);
    TestTrue(TEXT("...a drill's dialog over the panel"), HudLayers::DrillDialog > HudLayers::TestShotPanel);
    TestTrue(TEXT("...the menu over the dialog"), HudLayers::MainMenu > HudLayers::DrillDialog);
    TestTrue(TEXT("...and the scorecard over the menu"), HudLayers::Scorecard > HudLayers::MainMenu);

    FPlayerScreens Screens;
    TestFalse(TEXT("Without a viewport nothing shows"), Screens.Show(nullptr, Screens.DrillDialog, SNullWidget::NullWidget, HudLayers::DrillDialog));
    TestFalse(TEXT("...and nothing is kept"), Screens.DrillDialog.IsValid());

    Screens.DrillDialog = SNullWidget::NullWidget;
    Screens.ReplayPanel = SNullWidget::NullWidget;
    Screens.Close(nullptr, Screens.DrillDialog);
    TestFalse(TEXT("Closing one lets it go without a viewport"), Screens.DrillDialog.IsValid());
    TestTrue(TEXT("...and keeps the others"), Screens.ReplayPanel.IsValid());
    Screens.CloseAll(nullptr);
    TestFalse(TEXT("Closing all lets every one go"), Screens.ReplayPanel.IsValid() || Screens.MainMenu.IsValid() ||
        Screens.Scorecard.IsValid() || Screens.DrillDialog.IsValid());
    return true;
}

#endif
