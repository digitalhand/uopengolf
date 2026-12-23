// SPDX-License-Identifier: MIT
// What every round uses besides its course (UOpenGolfSharedAssets): loaded as the game starts, then still in memory after
// a travel to a course, without being read from disk again on the game thread.
//
// The editor never drops an asset by itself (its garbage collection keeps RF_Standalone objects), so on the range this
// clears that flag on everything in the shared packages, as a cooked game has it, and sets it back at the end.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Course/GolfCourseSubsystem.h"
#include "CourseRoundChecks.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "OpenGolfSharedAssets.h"
#include "OpenGolfWaterEffects.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UOpenGolfAssetPaths.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfHUD.h"
#include "UOpenGolfPlayerController.h"

namespace SharedAssetsTest
{
    TArray<FSoftObjectPath> Expected()
    {
        return {FSoftObjectPath(AUOpenGolfHUD::WindWidgetPath), FSoftObjectPath(UOpenGolfAssetPaths::ShotTrailMaterial),
            FSoftObjectPath(UOpenGolfAssetPaths::TargetRingLineMaterial), FSoftObjectPath(UOpenGolfWaterEffects::SplashSystemPath),
            FSoftObjectPath(OpenGolfRippleSim::ClassPath)};
    }

    struct FState
    {
        /** One per Expected(), as loaded on the range. */
        TArray<TWeakObjectPtr<UObject>> Assets;
        /** What this test took RF_Standalone from, to give it back. */
        TArray<TWeakObjectPtr<UObject>> Unflagged;
        /** Packages read on the game thread during the travel. */
        TSet<FString> SyncLoaded;
        FDelegateHandle SyncHandle;

        void Restore()
        {
            FCoreDelegates::OnSyncLoadPackage.Remove(SyncHandle);
            for (const TWeakObjectPtr<UObject>& Object : Unflagged)
                if (Object.IsValid())
                    Object->SetFlags(RF_Standalone);
            Unflagged.Reset();
        }
    };

    /** On the range, once the shared assets have loaded: each is held, then the round travels to Hunter Ranch. */
    class FTravel : public IAutomationLatentCommand
    {
    public:
        FTravel(FAutomationTestBase& InTest, TSharedRef<FState> InState) : Test(InTest), State(InState) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 120)
            {
                Test.AddError(TEXT("Timed out waiting for the shared assets and the course picker."));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            if (!World || !World->HasBegunPlay())
                return false;
            auto* Player = Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController());
            auto* Courses = World->GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>();
            auto* Shared = World->GetGameInstance()->GetSubsystem<UOpenGolfSharedAssets>();
            if (!Test.TestNotNull(TEXT("The game instance keeps the shared assets"), Shared))
                return true;
            if (!Player || !Courses->IsLoaded() || !Shared->IsLoaded())
                return false;
            for (const FSoftObjectPath& Path : Expected())
            {
                UObject* Asset = Path.ResolveObject();
                Test.TestTrue(FString::Printf(TEXT("%s is preloaded"), *Path.ToString()), Shared->GetPaths().Contains(Path));
                Test.TestNotNull(FString::Printf(TEXT("%s has loaded"), *Path.ToString()), Asset);
                Test.TestTrue(FString::Printf(TEXT("%s comes from the kept ones"), *Path.ToString()),
                    Asset && UOpenGolfSharedAssets::Get(World, Path) == Asset);
                State->Assets.Add(Asset);
                if (const UPackage* Package = Asset ? Asset->GetPackage() : nullptr)
                    ForEachObjectWithPackage(Package, [this](UObject* Object)
                    {
                        if (Object->HasAnyFlags(RF_Standalone))
                        {
                            Object->ClearFlags(RF_Standalone);
                            State->Unflagged.Add(Object);
                        }
                        return true;
                    });
            }
            const auto* Found = Courses->GetCourses().FindByPredicate([](const auto& Entry)
                { return Entry && Entry->GetFName() == TEXT("DA_HunterRanch"); });
            if (!Test.TestNotNull(TEXT("Hunter Ranch is installed"), Found))
            {
                State->Restore();
                return true;
            }
            TSharedRef<FState> Shared_ = State;
            State->SyncHandle = FCoreDelegates::OnSyncLoadPackage.AddLambda([Shared_](const FString& Package) { Shared_->SyncLoaded.Add(Package); });
            Player->StartCourse(**Found, Courses->LastSetup(**Found));
            return true;
        }

    private:
        FAutomationTestBase& Test;
        TSharedRef<FState> State;
    };

    /** On Hunter Ranch: every shared asset is the one loaded on the range, and none was read again on the way. */
    class FCheck : public IAutomationLatentCommand
    {
    public:
        FCheck(FAutomationTestBase& InTest, TSharedRef<FState> InState) : Test(InTest), State(InState) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 180)
            {
                Test.AddError(TEXT("Timed out waiting for Hunter Ranch to load."));
                State->Restore();
                return true;
            }
            const AUOpenGolfGameMode* Mode = CourseRoundChecks::PlayingMode();
            if (!Mode || !Mode->GetCourse() || Mode->GetCourse()->GetFName() != TEXT("DA_HunterRanch"))
                return false;
            const TArray<FSoftObjectPath> Paths = Expected();
            for (int32 Index = 0; Index < Paths.Num() && Index < State->Assets.Num(); ++Index)
            {
                const FString Package = Paths[Index].GetLongPackageName();
                Test.TestTrue(FString::Printf(TEXT("%s is still in memory after the travel"), *Package), State->Assets[Index].IsValid());
                Test.TestFalse(FString::Printf(TEXT("%s was not read again on the game thread"), *Package), State->SyncLoaded.Contains(Package));
            }
            State->Restore();
            return true;
        }

    private:
        FAutomationTestBase& Test;
        TSharedRef<FState> State;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedAssetsTest, "UOpenGolf.Loading.SharedAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedAssetsTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    const TSharedRef<SharedAssetsTest::FState> State = MakeShared<SharedAssetsTest::FState>();
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<SharedAssetsTest::FTravel>(*this, State));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<SharedAssetsTest::FCheck>(*this, State));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
