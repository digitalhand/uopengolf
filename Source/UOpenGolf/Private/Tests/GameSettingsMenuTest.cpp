// SPDX-License-Identifier: MIT
// Settings › Game holds the round choices and the play assists, Player keeps only what belongs to the player, and every
// change saves as it is made: there is no Apply or Discard, and Reset All asks first.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Course/CourseDownloads.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "OpenGolfSettings.h"
#include "RenderedPlay.h"
#include "UI/Common/FolderPicker.h"
#include "UI/Menu/MainMenu.h"
#include "Engine/GameInstance.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"

namespace GameSettingsMenuTestDetail
{
    const TCHAR* const GameRows[] = {TEXT("Gimmie radius"), TEXT("Stimp"), TEXT("Fairway speed"), TEXT("Wind")};
    const TCHAR* const PlayAssists[] = {TEXT("Auto club"), TEXT("Auto tee delay"), TEXT("Auto fast-forward"), TEXT("Green distances")};
    const TCHAR* const PlayerRows[] = {TEXT("Handedness"), TEXT("Distance units"), TEXT("Putting units"), TEXT("Speed units")};

    /** The first shown button under Root, depth first. */
    TSharedPtr<SButton> FirstButton(const TSharedRef<SWidget>& Root)
    {
        if (!Root->GetVisibility().IsVisible())
            return nullptr;
        if (Root->GetTypeAsString() == TEXT("SButton"))
            return StaticCastSharedRef<SButton>(Root);
        FChildren* Children = Root->GetChildren();
        for (int32 Index = 0; Index < Children->Num(); ++Index)
            if (TSharedPtr<SButton> Found = FirstButton(Children->GetChildAt(Index)))
                return Found;
        return nullptr;
    }

    /** Whether a shown widget of Type is under Root. */
    bool HasWidget(const TSharedRef<SWidget>& Root, const FString& Type)
    {
        if (!Root->GetVisibility().IsVisible())
            return false;
        if (Root->GetTypeAsString() == Type)
            return true;
        FChildren* Children = Root->GetChildren();
        for (int32 Index = 0; Index < Children->Num(); ++Index)
            if (HasWidget(Children->GetChildAt(Index), Type))
                return true;
        return false;
    }
} // namespace GameSettingsMenuTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameSettingsMenuTest, "UOpenGolf.Menu.GameSettings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameSettingsMenuTest::RunTest(const FString&)
{
    using namespace GameSettingsMenuTestDetail;
    // The course folder row works on a library in a sandbox profile, never the player's.
    const FString CourseSandbox = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString());
    const FString CourseDrive = CourseSandbox / TEXT("Drive");
    IFileManager::Get().MakeDirectory(*CourseDrive, true);
    const TStrongObjectPtr<UCourseDownloads> Library(NewObject<UCourseDownloads>(NewObject<UGameInstance>(GetTransientPackage())));
    Library->StartLibraryForTests(CourseSandbox / TEXT("Profile"));
    ON_SCOPE_EXIT
    {
        FolderPicker::SetForTests({});
        Library->StopLibraryForTests();
        IFileManager::Get().DeleteDirectory(*CourseSandbox, false, true);
    };
    const TSharedRef<SMainMenu> Menu = SNew(SMainMenu).CourseLibrary(Library.Get());
    auto Refresh = [&]
    {
        Menu->Tick(FGeometry(), 0, 0);
        Menu->SlatePrepass(1.0f);
    };
    auto ClickButton = [&](const TSharedPtr<SButton>& Button, const FString& Name)
    {
        if (!TestTrue(FString::Printf(TEXT("%s is an enabled button"), *Name), Button.IsValid() && Button->IsEnabled()))
            return false;
        Button->SimulateClick();
        Refresh();
        return true;
    };
    auto Click = [&](const FString& Label)
    {
        return ClickButton(StaticCastSharedPtr<SButton>(RenderedPlay::FindButton(Menu, Label)), Label);
    };
    auto Shows = [&](const FString& Label) { return RenderedPlay::HasText(Menu, Label); };

    Menu->Open();
    Refresh();
    const TSharedPtr<SWidget> Cog = RenderedPlay::WithTag(Menu, TEXT("MenuSettings"));
    if (!TestTrue(TEXT("The cog is shown"), Cog.IsValid()) || !ClickButton(FirstButton(Cog.ToSharedRef()), TEXT("The cog")))
        return false;

    // Settings opens on Player: the player's own rows only.
    for (const TCHAR* Row : PlayerRows)
        TestTrue(FString::Printf(TEXT("Player shows %s"), Row), Shows(Row));
    for (const TCHAR* Row : PlayAssists)
        TestFalse(FString::Printf(TEXT("Player no longer shows %s"), Row), Shows(Row));
    TestFalse(TEXT("The category is no longer called Game Defaults"), RenderedPlay::FindButton(Menu, TEXT("Game Defaults")).IsValid());

    // Game: the round's starting choices and the play assists.
    if (!Click(TEXT("Game")))
        return false;
    for (const TCHAR* Row : GameRows)
        TestTrue(FString::Printf(TEXT("Game shows %s"), Row), Shows(Row));
    for (const TCHAR* Row : PlayAssists)
        TestTrue(FString::Printf(TEXT("Game shows %s"), Row), Shows(Row));
    TestFalse(TEXT("Game does not show Handedness"), Shows(TEXT("Handedness")));

    // Changes save as they are made.
    TestFalse(TEXT("There is no Apply"), RenderedPlay::FindButton(Menu, TEXT("Apply")).IsValid());
    TestFalse(TEXT("There is no Discard"), RenderedPlay::FindButton(Menu, TEXT("Discard")).IsValid());
    TestTrue(TEXT("The footer says everything is saved"), Shows(TEXT("All changes saved")));

    // Reset All asks first; Cancel changes nothing.
    const GolfSettings::FPreferences Before = GolfSettings::Get();
    if (!Click(TEXT("Reset All")))
        return false;
    TestTrue(TEXT("Reset All asks first"), Shows(TEXT("Reset all settings?")));
    TestTrue(TEXT("The question offers Reset"), RenderedPlay::FindButton(Menu, TEXT("Reset")).IsValid());
    if (!Click(TEXT("Cancel")))
        return false;
    TestFalse(TEXT("Cancel closes the question"), Shows(TEXT("Reset all settings?")));
    TestTrue(TEXT("Cancel changes nothing"), GolfSettings::Get() == Before);
    TestTrue(TEXT("Cancel stays on Game"), Shows(TEXT("Auto fast-forward")));

    // Data & system: folders are chosen with Browse, never typed.
    if (!Click(TEXT("Data & system")))
        return false;
    TestFalse(TEXT("No folder is typed"), HasWidget(Menu, TEXT("SEditableTextBox")));
    TestTrue(TEXT("A folder is chosen with Browse"), RenderedPlay::FindButton(Menu, TEXT("Browse")).IsValid());
    TestTrue(TEXT("A folder can return to the standard one"), RenderedPlay::FindButton(Menu, TEXT("Default")).IsValid());

    // The course library moves at the next start: Browse queues the move, and Cancel move withdraws it.
    auto ClickCourse = [&](const TCHAR* Label)
    {
        const auto Row = RenderedPlay::WithTag(Menu, TEXT("CourseDirectoryRow"));
        return TestTrue(TEXT("Course data directory row found"), Row.IsValid()) &&
            ClickButton(StaticCastSharedPtr<SButton>(RenderedPlay::FindButton(Row.ToSharedRef(), Label)), Label);
    };
    FolderPicker::SetForTests([CourseDrive] { return TOptional<FString>(CourseDrive); });
    if (!ClickCourse(TEXT("Browse")))
        return false;
    TestTrue(TEXT("Browse queues the course library for the next start"),
        RenderedPlay::HasText(Menu, TEXT("After restart: ") + CourseDrive / TEXT("InstalledCourses"), true));
    if (!ClickCourse(TEXT("Cancel move")))
        return false;
    TestFalse(TEXT("Cancel move withdraws it"), RenderedPlay::HasText(Menu, TEXT("After restart:"), true));
    FolderPicker::SetForTests({});

    // Browse saves the chosen folder at once, and Default goes back to the standard one. Only the automation run
    // (-NoMainMenu), which never writes the player's preferences file, changes a preference.
    if (!GolfSettings::BypassStartupMenu())
    {
        AddInfo(TEXT("Run with -NoMainMenu (Assets/Scripts/ue.sh test) to check that Browse and Default save at once."));
        return true;
    }
    const GolfSettings::FPreferences Original = GolfSettings::Get();
    const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString());
    FolderPicker::SetForTests([Folder] { return TOptional<FString>(Folder); });
    ON_SCOPE_EXIT
    {
        FolderPicker::SetForTests({});
        GolfSettings::Commit(Original, nullptr);
        IFileManager::Get().DeleteDirectory(*Folder, false, true);
    };
    auto ClickDiagnostic = [&](const TCHAR* Label)
    {
        const auto Row = RenderedPlay::WithTag(Menu, TEXT("DiagnosticDirectoryRow"));
        return TestTrue(TEXT("Diagnostic directory row found"), Row.IsValid()) &&
            ClickButton(StaticCastSharedPtr<SButton>(RenderedPlay::FindButton(Row.ToSharedRef(), Label)), Label);
    };
    if (!ClickDiagnostic(TEXT("Browse")))
        return false;
    TestEqual(TEXT("Browse saves the chosen folder at once"), GolfSettings::Get().DiagnosticDirectory, Folder);
    TestTrue(TEXT("The row shows the folder in use"), Shows(Folder));
    TestTrue(TEXT("The footer says it is saved"), Shows(TEXT("All changes saved")));
    if (!ClickDiagnostic(TEXT("Default")))
        return false;
    TestTrue(TEXT("Default goes back to the standard folder"), GolfSettings::Get().DiagnosticDirectory.IsEmpty());
    TestTrue(TEXT("The row shows the standard folder"), Shows(GolfSettings::DiagnosticPath(GolfSettings::Get())));
    return true;
}

#endif
