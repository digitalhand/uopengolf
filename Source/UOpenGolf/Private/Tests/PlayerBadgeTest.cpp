// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "OpenGolfOnlineSubsystem.h"
#include "OpenGolfSettings.h"
#include "Profile/AvatarCatalog.h"
#include "UI/Common/AvatarImage.h"
#include "UI/Common/HudStyle.h"
#include "UI/Hud/PlayerBadge.h"
#include "Widgets/Text/STextBlock.h"

namespace PlayerBadgeTestDetail
{
    TSharedPtr<SWidget> FindTag(const TSharedRef<SWidget>& Root, const FName Tag)
    {
        if (Root->GetTag() == Tag) return Root;
        FChildren* Children = Root->GetChildren();
        for (int32 I = 0; I < Children->Num(); ++I)
            if (TSharedPtr<SWidget> Found = FindTag(Children->GetChildAt(I), Tag)) return Found;
        return nullptr;
    }

    /** Ticks every widget under Root, as a window would before painting. */
    void TickAll(const TSharedRef<SWidget>& Root)
    {
        Root->Tick(FGeometry(), 0, 0);
        FChildren* Children = Root->GetChildren();
        for (int32 I = 0; I < Children->Num(); ++I)
            TickAll(Children->GetChildAt(I));
    }
} // namespace PlayerBadgeTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenGolfPlayerBadgeTest, "UOpenGolf.Hud.PlayerBadge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOpenGolfPlayerBadgeTest::RunTest(const FString&)
{
    using namespace PlayerBadgeTestDetail;
    using namespace OpenGolfOnline;
    auto* Session = NewObject<UOpenGolfOnlineSubsystem>(NewObject<UGameInstance>());
    FConfig Config;
    Config.Authority = TEXT("https://login.example.test/"); Config.ClientId = TEXT("test-client");
    Config.Audience = TEXT("https://api.example.test"); Config.ApiOrigin = Config.Audience;
    Config.ApplicationName = TEXT("UOpenGolf"); Config.StorageName = TEXT("PlayerBadgeTest"); Config.CallbackPorts = {47801};
    const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString();
    Session->SetupForTests(Config, [](const FString&, const FString&, const FString&, const FString&, FHttpCallback)
    {
        auto Cancel = MakeShared<FRequestCancellation, ESPMode::ThreadSafe>(); Cancel->Finished.store(true); return Cancel;
    }, Root);
    // A synthetic signed-in account whose key matches no real pick in this computer's preferences.
    Session->AccountKey = TEXT("player-badge-test"); Session->RefreshToken = TEXT("test-refresh"); Session->AccessToken = TEXT("test-access");
    Session->TokenExpiresAt = FPlatformTime::Seconds() + 3600;
    Session->Profile = MakeShared<FJsonObject>(); Session->Profile->SetStringField(TEXT("display_name"), TEXT("Pat Putter"));

    const TSharedRef<SPlayerBadge> Badge = SNew(SPlayerBadge).Online(Session);
    auto Refresh = [&] { TickAll(Badge); Badge->SlatePrepass(1.0f); };
    auto Name = [&]
    {
        const TSharedPtr<SWidget> Text = FindTag(Badge, TEXT("PlayerBadgeName"));
        return Text.IsValid() ? StaticCastSharedPtr<STextBlock>(Text) : nullptr;
    };
    auto Avatar = [&]
    {
        const TSharedPtr<SWidget> Image = FindTag(Badge, TEXT("PlayerBadgeAvatar"));
        return Image.IsValid() ? StaticCastSharedPtr<SAvatarImage>(Image)->GetShownTexture() : nullptr;
    };
    Refresh();
    if (!TestTrue(TEXT("The badge names the player"), Name().IsValid())) return false;
    TestEqual(TEXT("The badge shows the display name"), Name()->GetText().ToString(), FString(TEXT("Pat Putter")));
    TestEqual(TEXT("The name uses the course tiles' number size"), Name()->GetFont().Size, HudStyle::ValueFont().Size);
    UTexture2D* Default = AvatarCatalog::LoadTexture(AvatarCatalog::Default());
    TestNotNull(TEXT("The default avatar is imported"), Default);
    TestTrue(TEXT("Without a picture the default avatar shows"), Avatar() == Default);

    UTexture2D* Picture = UTexture2D::CreateTransient(4, 4);
    Session->Picture = Picture;
    Refresh();
    TestTrue(TEXT("The account picture shows once it arrives"), Avatar() == Picture);

    Session->Profile->SetStringField(TEXT("display_name"), TEXT("A Remarkably Long Display Name For A Golfer"));
    Refresh();
    TestTrue(FString::Printf(TEXT("A long name is capped at %.0f"), SPlayerBadge::MaxNameWidth),
        Badge->GetDesiredSize().X <= SPlayerBadge::AvatarSize + SPlayerBadge::MaxNameWidth + 40.0f);

    Session->RefreshToken.Empty(); Session->Picture = nullptr;
    Refresh();
    TestTrue(TEXT("Signed out, the badge has no name"), Name()->GetText().IsEmpty());
    TestNull(TEXT("Signed out, the badge has no avatar"), Avatar());

    // A group round binds the golfer whose turn it is; signed out or not, the badge names them.
    FString Golfer = TEXT("Robin Chip");
    UTexture2D* GolferPicture = nullptr;
    const TSharedRef<SPlayerBadge> Turn = SNew(SPlayerBadge).Online(Session)
        .Name_Lambda([&Golfer] { return Golfer; })
        .Texture_Lambda([&GolferPicture] { return GolferPicture; });
    auto TurnText = [&](const TCHAR* Tag)
    {
        const TSharedPtr<SWidget> Text = FindTag(Turn, Tag);
        return Text.IsValid() ? StaticCastSharedPtr<STextBlock>(Text) : nullptr;
    };
    auto TurnAvatar = [&]
    {
        const TSharedPtr<SWidget> Image = FindTag(Turn, TEXT("PlayerBadgeAvatar"));
        return Image.IsValid() ? StaticCastSharedPtr<SAvatarImage>(Image)->GetShownTexture() : nullptr;
    };
    auto RefreshTurn = [&] { TickAll(Turn); Turn->SlatePrepass(1.0f); };
    RefreshTurn();
    if (TestTrue(TEXT("The group's badge has a name and an initial"), TurnText(TEXT("PlayerBadgeName")).IsValid() && TurnText(TEXT("PlayerBadgeInitial")).IsValid()))
    {
        TestEqual(TEXT("The badge names the golfer it is given"), TurnText(TEXT("PlayerBadgeName"))->GetText().ToString(), FString(TEXT("Robin Chip")));
        TestNull(TEXT("A golfer without a picture has none"), TurnAvatar());
        TestTrue(TEXT("Without a picture the disc shows the initial"), TurnText(TEXT("PlayerBadgeInitial"))->GetVisibility().IsVisible() &&
            TurnText(TEXT("PlayerBadgeInitial"))->GetText().ToString() == TEXT("R"));
        Golfer = TEXT("Sam Wedge");
        GolferPicture = Picture;
        RefreshTurn();
        TestEqual(TEXT("The next turn's golfer is named"), TurnText(TEXT("PlayerBadgeName"))->GetText().ToString(), FString(TEXT("Sam Wedge")));
        TestTrue(TEXT("A golfer's picture shows"), TurnAvatar() == Picture);
        TestFalse(TEXT("A picture hides the initial"), TurnText(TEXT("PlayerBadgeInitial"))->GetVisibility().IsVisible());
    }
    IFileManager::Get().DeleteDirectory(*Root, false, true);
    return true;
}
#endif
