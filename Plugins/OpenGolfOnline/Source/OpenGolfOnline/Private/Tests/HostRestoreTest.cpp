// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "OpenGolfOnlineSubsystem.h"
#include "Async/TaskGraphInterfaces.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenGolfHostRestoreTest, "OpenGolf.Online.HostRestore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenGolfHostRestoreTest::RunTest(const FString&)
{
    using namespace OpenGolfOnline;
    const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString();
    FConfig Config;
    Config.Authority = TEXT("https://login.example.test/");
    Config.ApiOrigin = Config.Audience = TEXT("https://api.example.test");
    Config.ClientId = TEXT("test-client");
    Config.ApplicationName = TEXT("Host restore test");
    Config.StorageName = TEXT("HostRestoreTest");
    Config.CallbackPorts = {47801};

    FString Stored;
    bool bStoreAvailable = true;
    TArray<TFunction<void()>> Workers;
    TArray<FHttpCallback> Replies;
    const auto NewGame = [&]
    {
        auto* Online = NewObject<UOpenGolfOnlineSubsystem>(NewObject<UGameInstance>());
        Online->SetupForTests(Config, [&](const FString&, const FString&, const FString&, const FString&, FHttpCallback Done)
        {
            Replies.Add(MoveTemp(Done));
            auto Handle = MakeShared<FRequestCancellation, ESPMode::ThreadSafe>();
            Handle->Finished.store(true);
            return Handle;
        }, Root);
        Online->TestCredentialReader = [&](const FString&, FString& Token)
        {
            if (!bStoreAvailable) return EStoreResult::Unavailable;
            Token = Stored;
            return Token.IsEmpty() ? EStoreResult::Empty : EStoreResult::Ok;
        };
        Online->TestCredentialWriter = [&](const FString&, const FString& Token)
        {
            if (!bStoreAvailable) return EStoreResult::Unavailable;
            Stored = Token;
            return EStoreResult::Ok;
        };
        Online->TestCredentialDispatch = [&](TFunction<void()> Work) { Workers.Add(MoveTemp(Work)); };
        Online->LoadLocal();
        return Online;
    };
    const auto Work = [&]
    {
        auto Queued = MoveTemp(Workers);
        for (auto& Task : Queued) Task();
        FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
    };
    const auto Reply = [&](int32 Code, const FString& Body)
    {
        if (!TestFalse(TEXT("The game made the request"), Replies.IsEmpty())) return;
        auto Callback = MoveTemp(Replies[0]);
        Replies.RemoveAt(0);
        Callback({Code, Body, Code != 0});
    };
    const auto Tokens = [](const FString& Refresh)
    {
        return FString::Printf(TEXT(R"({"access_token":"test-access","refresh_token":"%s","token_type":"Bearer","expires_in":3600})"), *Refresh);
    };
    const FString User = TEXT(R"({"sub":"test-host","name":"Player"})");
    const FString Profile = TEXT(R"({"id":"test-host-id","display_name":"Player"})");

    auto* First = NewGame();
    TestTrue(TEXT("Previous logout prevents restore"), First->BlockSessionRestore());
    First->AcceptTokens({200, Tokens(TEXT("first")), true}, First->AuthAttempt, false);
    Reply(200, User);
    First->Deinitialize();
    Work();
    TestEqual(TEXT("Closing immediately after sign-in saves the main account"), Stored, FString(TEXT("first")));
    TestFalse(TEXT("The new sign-in permits restart"), First->IsSessionRestoreBlocked());

    auto* Second = NewGame();
    bStoreAvailable = false;
    Second->RestoreCredentials();
    Work();
    TestTrue(TEXT("A locked credential store will be retried"), Second->CredentialReadRetryAt > 0);
    bStoreAvailable = true;
    Second->CredentialReadRetryAt = FPlatformTime::Seconds();
    Second->AdvanceForTests();
    Work();
    TestTrue(TEXT("The saved sign-in is available on restart"), Second->HasSession());
    Reply(0, {});
    TestTrue(TEXT("An offline start keeps the main sign-in"), Second->HasSession() && Second->RetryAt > 0);
    Second->RetryAt = FPlatformTime::Seconds();
    Second->AdvanceForTests();
    Reply(200, Tokens(TEXT("rotated")));
    Second->Deinitialize();
    Work();
    TestEqual(TEXT("Closing during renewal saves the latest token"), Stored, FString(TEXT("rotated")));

    auto* Third = NewGame();
    Third->RestoreCredentials();
    Work();
    TestEqual(TEXT("Restart reads the rotated token"), Third->RefreshToken, Stored);
    Reply(200, TEXT(R"({"access_token":"test-access","token_type":"Bearer","expires_in":3600})"));
    Work();
    Reply(200, User);
    Reply(200, Profile);
    TestTrue(TEXT("Renewal without a new refresh token restores the profile"), Third->GetAccountState() == EOpenGolfAccountState::Ready);
    Third->TokenExpiresAt = FPlatformTime::Seconds();
    Third->AdvanceForTests();
    bStoreAvailable = false;
    Reply(200, Tokens(TEXT("renewed")));
    Work();
    Reply(200, User);
    TestTrue(TEXT("A failed save explains the session limit and retries"), !Third->GetStorageWarning().IsEmpty() && Third->CredentialWriteRetryAt > 0);
    TestEqual(TEXT("A failed write keeps the existing stored credential"), Stored, FString(TEXT("rotated")));
    bStoreAvailable = true;
    Third->CredentialWriteRetryAt = FPlatformTime::Seconds();
    Third->AdvanceForTests();
    Work();
    TestEqual(TEXT("The store receives the latest token after recovery"), Stored, FString(TEXT("renewed")));

    Third->SignOut();
    Third->Deinitialize();
    Work();
    Replies.Reset();
    auto* SignedOut = NewGame();
    SignedOut->RestoreCredentials();
    TestTrue(TEXT("Explicit logout survives restart"), Stored.IsEmpty() && Workers.IsEmpty() && !SignedOut->HasSession());
    IFileManager::Get().DeleteDirectory(*Root, false, true);
    return true;
}
#endif
