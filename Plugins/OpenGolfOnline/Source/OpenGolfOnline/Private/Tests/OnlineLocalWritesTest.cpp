// SPDX-License-Identifier: MIT
// Saving a shot keeps it in memory at once and writes the pending-shot file on a worker, so the game never waits for
// the disk. The writes land in order: the file ends with the newest queue, and a save that must be on disk (before a
// deletion, at sign-out and when the game closes) waits for the background write first.
#if WITH_DEV_AUTOMATION_TESTS
#include "OpenGolfOnlineSubsystem.h"
#include "OnlineJson.h"
#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenGolfLocalWritesTest, "OpenGolf.Online.LocalWrites",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenGolfLocalWritesTest::RunTest(const FString&)
{
    using namespace OpenGolfOnline;
    FConfig Config;
    Config.Authority = TEXT("https://login.example.test/"); Config.ClientId = TEXT("test-client");
    Config.Audience = TEXT("https://api.example.test"); Config.ApiOrigin = TEXT("https://api.example.test");
    Config.ApplicationName = TEXT("Test golf"); Config.StorageName = TEXT("OpenGolfOnlineTests"); Config.CallbackPorts = {47801};
    const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation") / FGuid::NewGuid().ToString(EGuidFormats::Digits);
    auto Never = [](const FString&, const FString&, const FString&, const FString&, FHttpCallback)
    {
        auto Cancel = MakeShared<FRequestCancellation, ESPMode::ThreadSafe>(); Cancel->Finished.store(true); return Cancel;
    };
    auto Make = [&]
    {
        auto* Online = NewObject<UOpenGolfOnlineSubsystem>(NewObject<UGameInstance>());
        Online->SetupForTests(Config, Never, Root);
        return Online;
    };
    auto* Session = Make();
    Session->AccountKey = Session->OutboxOwner = FString::ChrN(64, TEXT('a'));
    FEvent* Gate = FPlatformProcess::GetSynchEventFromPool(true);
    Session->TestBeforeLocalWrite = [Gate] { Gate->Wait(); };
    TArray<FString> Ids;
    auto Queue = [&]
    {
        auto Shot = MakeShared<FJsonObject>();
        Ids.Add(FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens));
        Shot->SetStringField(TEXT("id"), Ids.Last());
        return Session->QueueShot(Shot, Session->AccountKey);
    };
    auto OnDisk = [&]
    {
        auto* Reload = Make();
        Reload->LoadLocal();
        TArray<FString> Result;
        for (const auto& Row : Reload->Outbox) Result.Add(Text(Row->AsObject(), TEXT("id")));
        return Result;
    };

    TestTrue(TEXT("A shot is queued while the disk is busy"), Queue());
    TestEqual(TEXT("It is pending at once"), Session->GetPendingCount(), 1);
    TestTrue(TEXT("The file is written on a worker, not before QueueShot returns"), OnDisk().IsEmpty());
    Queue(); Queue();
    Gate->Trigger();
    TestTrue(TEXT("Finishing the writes succeeds"), Session->FinishLocalWrites());
    TestEqual(TEXT("The file holds every queued shot, in order"), OnDisk(), Ids);

    // A save that must be on disk waits for the background write, so the older queue cannot land after it.
    Gate->Reset();
    Queue();
    Session->Outbox.RemoveAt(0);
    Ids.RemoveAt(0);
    TFuture<void> Opener = Async(EAsyncExecution::Thread, [Gate] { FPlatformProcess::Sleep(0.2f); Gate->Trigger(); });
    TestTrue(TEXT("The direct save succeeds"), Session->SaveLocal());
    Opener.Wait();
    Session->FinishLocalWrites();
    TestEqual(TEXT("The direct save is the last word"), OnDisk(), Ids);

    Gate->Trigger();
    Session->FinishLocalWrites();
    FPlatformProcess::ReturnSynchEventToPool(Gate);
    IFileManager::Get().DeleteDirectory(*Root, false, true);
    return true;
}
#endif
