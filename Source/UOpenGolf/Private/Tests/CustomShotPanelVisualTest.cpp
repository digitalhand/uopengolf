// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "TestMaps.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "OpenFairwayBall.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/PermissionTestAccess.h"
#include "Tests/RenderedPlay.h"
#include "UI/Hud/ReplayShotPanel.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UnrealClient.h"
#include "Widgets/Input/SEditableTextBox.h"

/**
 * Uses the Test shots panel's Custom shot as a player would: Custom shows the selected preset's values and a slider per
 * value in a panel at the bottom left, Straight shot puts in its defaults, typing into a field never presses a play key
 * (H, Tab), Enter stores the typed value, text that is not a number is put back, a slider steps its value and the field
 * follows, and the hit button hits the shot. Captures the open custom panel to Saved/Screenshots/CustomShotPanel.
 */
class FCustomShotPanelCapture : public IAutomationLatentCommand
{
public:
    explicit FCustomShotPanelCapture(FAutomationTestBase* InTest) : Test(InTest) {}

    bool Update() override
    {
        if (GetCurrentRunTime() > 60.0)
        {
            Test->AddError(FString::Printf(TEXT("Custom shot panel test timed out at stage %d"), Stage));
            FScreenshotRequest::Reset();
            return true;
        }
        UWorld* World = GEditor->PlayWorld;
        Player = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
        Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        if (!Player || !Mode || !Mode->GetBall() || !World->GetGameViewport() || !World->GetGameViewport()->GetWindow() || GetCurrentRunTime() < WaitUntil)
            return false;
        Window = World->GetGameViewport()->GetWindow();
        Monitor = World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>();
        if (!File.IsEmpty())
        {
            if (!IFileManager::Get().FileExists(*File))
                return false;
            Test->AddInfo(TEXT("Captured ") + File);
            File.Empty();
            ++Stage;
        }
        return Step();
    }

private:
    bool Wait(double Seconds)
    {
        WaitUntil = GetCurrentRunTime() + Seconds;
        return false;
    }

    TSharedPtr<SEditableTextBox> Field(int32 Index) const
    {
        return StaticCastSharedPtr<SEditableTextBox>(RenderedPlay::WithTag(Window.ToSharedRef(), SReplayShotPanel::CustomFieldTag(Index)));
    }

    static void Press(const FKey& Key, bool bShift = false)
    {
        const FModifierKeysState Modifiers(bShift, false, false, false, false, false, false, false, false);
        FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Key, Modifiers, 0, false, 0, 0));
        FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Key, Modifiers, 0, false, 0, 0));
    }

    static void Type(const FString& Text)
    {
        for (const TCHAR Character : Text)
            FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Character, FModifierKeysState(), 0, false));
    }

    /** Runs the current stage; true when the test is finished. */
    bool Step()
    {
        switch (Stage)
        {
        case 0:
            FOpenGolfPermissionTestAccess::Set(Player->GetWorld());
            Player->SetReplayPanelOpen(true);
            Stage = 1;
            return Wait(1.5);
        case 1:
            if (!Test->TestTrue(TEXT("Panel open"), Player->IsReplayPanelOpen()) || !RenderedPlay::ClickLabelled(*Test, TEXT("Custom")))
                return true;
            Stage = 2;
            return Wait(1.0);
        case 2:
        {
            Test->TestTrue(TEXT("Custom selected by its button"), Player->IsCustomShotSelected());
            // Automation never reads the player's preferences, so speeds are in mph. The low wood is selected at start.
            const TCHAR* const Preset[] = {TEXT("114.46"), TEXT("6.95"), TEXT("-0.63"), TEXT("1933"), TEXT("-1.42")};
            for (int32 Index = 0; Index < SReplayShotPanel::CustomFieldCount; ++Index)
            {
                const TSharedPtr<SEditableTextBox> Box = Field(Index);
                // Laid out with a size only once Custom shows the fields.
                if (!Test->TestTrue(FString::Printf(TEXT("Field %d shown"), Index), Box.IsValid() && Box->GetTickSpaceGeometry().GetLocalSize().X > 0.0))
                    return true;
                Test->TestEqual(FString::Printf(TEXT("Field %d starts from the preset"), Index), Box->GetText().ToString(), FString(Preset[Index]));
            }
            for (int32 Index = 0; Index < SReplayShotPanel::CustomFieldCount; ++Index)
            {
                const TSharedPtr<SWidget> Slider = RenderedPlay::WithTag(Window.ToSharedRef(), SReplayShotPanel::CustomSliderTag(Index));
                Test->TestTrue(FString::Printf(TEXT("Slider %d shown"), Index), Slider.IsValid() && Slider->GetTickSpaceGeometry().GetLocalSize().X > 0.0);
            }
            const TSharedPtr<SWidget> HitButton = RenderedPlay::FindButton(Window.ToSharedRef(), TEXT("Hit custom shot [H]"));
            if (!Test->TestTrue(TEXT("Hit button names the custom shot"), HitButton.IsValid()))
                return true;
            // The panel opens at the bottom left, where the Test shots button was.
            const FVector2D WindowAt(Window->GetPositionInScreen());
            const FVector2D WindowSize(Window->GetSizeInScreen());
            const FVector2D FieldAt = FVector2D(Field(0)->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2D(0.5, 0.5))) - WindowAt;
            const FVector2D HitAt = FVector2D(HitButton->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2D(0.5, 0.5))) - WindowAt;
            Test->TestTrue(TEXT("Panel on the left"), FieldAt.X < WindowSize.X * 0.5);
            Test->TestTrue(TEXT("Panel at the bottom"), HitAt.Y > WindowSize.Y * 0.5);
            Test->TestTrue(TEXT("Dropdown reads Custom shot"), RenderedPlay::HasText(Window.ToSharedRef(), TEXT("Custom shot")));
            // The rest of the HUD stays up; only the hole map, in the same corner, steps aside.
            {
                const TSharedPtr<SWidget> Hud = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("TrainingHud"));
                const TSharedPtr<SWidget> Map = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapPanel"));
                Test->TestTrue(TEXT("HUD stays up with the panel open"), Hud.IsValid() && Hud->GetVisibility().IsVisible());
                Test->TestTrue(TEXT("Hole map steps aside for the panel"), !Map.IsValid() || !Map->GetVisibility().IsVisible());
            }
            // The close icon's HUD tooltip is the only one allowed.
            RenderedPlay::ExpectNoToolTips(*Test, Window.ToSharedRef(), TEXT("the custom test shot"), true);
            File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() /
                FString::Printf(TEXT("Screenshots/CustomShotPanel/%s.png"), *FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S"))));
            IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
            FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
            return false;
        }
        case 3:
            if (!RenderedPlay::ClickLabelled(*Test, TEXT("Straight shot")))
                return true;
            Stage = 4;
            return Wait(0.5);
        case 4:
        {
            const TCHAR* const Defaults[] = {TEXT("100"), TEXT("16"), TEXT("0"), TEXT("5000"), TEXT("0")};
            for (int32 Index = 0; Index < SReplayShotPanel::CustomFieldCount; ++Index)
                Test->TestEqual(FString::Printf(TEXT("Field %d default"), Index), Field(Index)->GetText().ToString(), FString(Defaults[Index]));

            // Typing: H and Tab stay in the panel, so no shot and no club change.
            const TSharedPtr<SEditableTextBox> Speed = Field(0);
            FSlateApplication::Get().SetKeyboardFocus(Speed, EFocusCause::SetDirectly);
            if (!Test->TestTrue(TEXT("Speed field takes focus"), Speed->HasKeyboardFocus()))
                return true;
            const int32 ShotsBefore = Mode->GetBall()->GetShotNumber();
            const ELaunchMonitorClub ClubBefore = Monitor->GetClub();
            Press(EKeys::H);
            Test->TestEqual(TEXT("H in a field does not hit"), Mode->GetBall()->GetShotNumber(), ShotsBefore);
            Test->TestTrue(TEXT("H in a field leaves the panel open"), Player->IsReplayPanelOpen());
            Press(EKeys::Tab);
            Test->TestTrue(TEXT("Tab moves to the launch field"), Field(1)->HasKeyboardFocus());
            Test->TestTrue(TEXT("Tab in a field keeps the club"), Monitor->GetClub() == ClubBefore);
            Press(EKeys::Tab, true);
            Test->TestTrue(TEXT("Shift+Tab moves back"), Speed->HasKeyboardFocus());

            Speed->SetText(FText::GetEmpty());
            Type(TEXT("120"));
            Press(EKeys::Enter);
            Test->TestEqual(TEXT("Enter stores the typed speed"), Player->GetCustomShot().BallSpeedMps * LaunchMonitorMphPerMps, 120.0f, 0.001f);
            Test->TestFalse(TEXT("Enter leaves the field"), Speed->HasKeyboardFocus());
            Test->TestEqual(TEXT("Field shows the stored speed"), Speed->GetText().ToString(), FString(TEXT("120")));

            const TSharedPtr<SEditableTextBox> Spin = Field(3);
            FSlateApplication::Get().SetKeyboardFocus(Spin, EFocusCause::SetDirectly);
            Spin->SetText(FText::GetEmpty());
            Type(TEXT("fast"));
            Press(EKeys::Enter);
            Test->TestEqual(TEXT("Text that is not a number keeps the spin"), Player->GetCustomShot().TotalSpinRpm, 5000);
            Test->TestEqual(TEXT("Spin field put back"), Spin->GetText().ToString(), FString(TEXT("5000")));

            const TSharedPtr<SEditableTextBox> Axis = Field(4);
            FSlateApplication::Get().SetKeyboardFocus(Axis, EFocusCause::SetDirectly);
            Axis->SetText(FText::GetEmpty());
            Type(TEXT("-7.5"));
            Press(EKeys::Enter);
            Test->TestEqual(TEXT("Negative axis typed"), Player->GetCustomShot().SpinAxisDeg, -7.5f);

            // A slider moves its value a step, and the box beside it follows.
            const TSharedPtr<SWidget> Direction = RenderedPlay::WithTag(Window.ToSharedRef(), SReplayShotPanel::CustomSliderTag(2));
            if (!Test->TestTrue(TEXT("Direction slider found"), Direction.IsValid()))
                return true;
            FSlateApplication::Get().SetKeyboardFocus(Direction, EFocusCause::SetDirectly);
            Press(EKeys::Right);
            Test->TestEqual(TEXT("Right on the direction slider steps right"), Player->GetCustomShot().HorizontalLaunchDeg, 0.5f);
            Stage = 5;
            return Wait(0.5);
        }
        case 5:
            // The box reads its bound value again once it has ticked.
            Test->TestEqual(TEXT("Direction field follows the slider"), Field(2)->GetText().ToString(), FString(TEXT("0.5")));
            Hits = Mode->GetBall()->GetShotNumber();
            if (!RenderedPlay::ClickLabelled(*Test, TEXT("Hit custom shot [H]")))
                return true;
            Stage = 6;
            return Wait(0.5);
        case 6:
        {
            FLaunchMonitorShot Shot;
            Test->TestTrue(TEXT("Hit button hits the custom shot"), Monitor->GetLastShot(Shot) && Shot.Source == LaunchMonitorCustomSource);
            Test->TestEqual(TEXT("Typed speed hit"), Shot.GetBallSpeedMph(), 120.0f, 0.001f);
            Test->TestEqual(TEXT("Typed axis hit"), Shot.SpinAxisDeg, -7.5f);
            Test->TestEqual(TEXT("Slid direction hit"), Shot.HorizontalLaunchDeg, 0.5f);
            Test->TestEqual(TEXT("One hit"), Mode->GetBall()->GetShotNumber(), Hits + 1);
            Test->TestFalse(TEXT("Hit closes the panel"), Player->IsReplayPanelOpen());
            FOpenGolfPermissionTestAccess::Set(Player->GetWorld(), false);
            return true;
        }
        default:
            return true;
        }
    }

    FAutomationTestBase* Test;
    AUOpenGolfPlayerController* Player = nullptr;
    AUOpenGolfGameMode* Mode = nullptr;
    UOpenLaunchMonitorSubsystem* Monitor = nullptr;
    TSharedPtr<SWindow> Window;
    int32 Stage = 0;
    int32 Hits = 0;
    double WaitUntil = 0;
    FString File;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCustomShotPanelVisualTest, "UOpenGolf.Visual.CustomShotPanel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCustomShotPanelVisualTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<RenderedPlay::FStartInWindow>());
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCustomShotPanelCapture>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
