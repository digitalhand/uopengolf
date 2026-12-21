// SPDX-License-Identifier: MIT
// Auto fast-forward on the range: a long roll skips to rest on its own once it has lasted the player's delay, stops
// exactly where the same shot stops at normal speed, and a roll on the green always plays at normal speed.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "TestMaps.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "LieSearch.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenGolfSettings.h"
#include "Play/OpenGolfFastForward.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/PermissionTestAccess.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

namespace AutoFastForwardPlayTestDetail
{
    using namespace OpenGolfPlay;

    /** The delay the test plays with: the shortest the player can pick. */
    constexpr int32 DelayTenths = 35;
    constexpr double DelayS = DelayTenths / 10.0;
    /** Real-time slack for frame steps between the component's clock and the test's. */
    constexpr double SlackS = 0.5;

    class FCheckAutoFastForward : public IAutomationLatentCommand
    {
    public:
        explicit FCheckAutoFastForward(FAutomationTestBase* InTest) : Test(InTest) {}

        ~FCheckAutoFastForward() override
        {
            if (SavedPreferences.IsSet())
                GolfSettings::Commit(*SavedPreferences, nullptr);
        }

        virtual bool Update() override
        {
            if (GetCurrentRunTime() > 150.0)
            {
                Test->AddError(FString::Printf(TEXT("Timed out at stage %d."), Stage));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            auto* Controller = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
            if (!Mode || !Mode->GetBall() || !Mode->GetRange() || !Controller)
                return false;
            AOpenFairwayBall* Ball = Mode->GetBall();
            const float Dilation = UGameplayStatics::GetGlobalTimeDilation(World);
            FOpenFairwayShotResult Result;
            const bool bResult = Ball->GetShotResult(Result);
            const bool bRolling = Ball->GetBallState() == EOpenFairwayBallState::Rollout;
            const double Now = FPlatformTime::Seconds();
            switch (Stage)
            {
            case 0:
                if (!Mode->IsBallAtAddress())
                    return false;
                // The delay is a player preference; only the automation run (-NoMainMenu) may change it.
                if (!GolfSettings::BypassStartupMenu())
                {
                    Test->AddWarning(TEXT("Run with -NoMainMenu (Assets/Scripts/ue.sh test) to set the delay; the player's preferences are left alone."));
                    return true;
                }
                SavedPreferences = GolfSettings::Get();
                if (!Commit(*World, DelayTenths))
                    return true;
                // A full shot with a long roll-out, hit without Space.
                LastShot = bResult ? Result.ShotNumber : INDEX_NONE;
                Hit(*Controller);
                break;
            case 1:
                if (!bResult || Result.ShotNumber == LastShot)
                    return false;
                if (Ball->GetBallState() == EOpenFairwayBallState::Flight)
                {
                    Test->TestEqual(TEXT("Nothing speeds up while the ball flies"), Dilation, 1.0f);
                    return false;
                }
                if (bRolling)
                {
                    if (RollStart == 0.0)
                        RollStart = Now;
                    const double Rolled = Now - RollStart;
                    if (Dilation != 1.0f && Rolled < DelayS - SlackS)
                        Test->AddError(FString::Printf(TEXT("The roll sped up %.2f s after landing, before the %.1f s delay."), Rolled, DelayS));
                    if (Dilation == FastForwardSkipRate && SkippedAfter < 0.0)
                        SkippedAfter = Rolled;
                    return false;
                }
                if (!bResult || !Result.bAtRest)
                    return false;
                if (SkippedAfter < 0.0)
                    return Fail(*FString::Printf(TEXT("The fixture shot rolled %.2f s, shorter than the %.1f s delay; pick a longer roll."),
                        RollStart > 0.0 ? Now - RollStart : 0.0, DelayS));
                Test->AddInfo(FString::Printf(TEXT("Auto fast-forward began %.2f s after landing."), SkippedAfter));
                Test->TestTrue(TEXT("The roll skips once it has lasted the delay"), SkippedAfter < DelayS + SlackS);
                Test->TestEqual(TEXT("At rest the world is at normal speed"), Dilation, 1.0f);
                SkippedTotalM = Result.TotalM;
                LastShot = Result.ShotNumber;
                break;
            case 2:
                // The same shot with auto fast-forward off plays out at normal speed.
                if (!Mode->IsBallAtAddress())
                    return false;
                if (!Commit(*World, 0))
                    return true;
                Hit(*Controller);
                break;
            case 3:
                if (!bResult || Result.ShotNumber == LastShot)
                    return false;
                Test->TestEqual(TEXT("Turned off, the roll is never sped up"), Dilation, 1.0f);
                if (!Result.bAtRest)
                    return false;
                Test->TestEqual(TEXT("A skipped shot stops where the same shot stops at normal speed"), SkippedTotalM, Result.TotalM, 0.01f);
                LastShot = Result.ShotNumber;
                break;
            case 4:
            {
                // A putt on the green, too short to reach the cup, rolls longer than the delay at normal speed.
                if (!Mode->IsBallAtAddress())
                    return false;
                if (!Commit(*World, DelayTenths))
                    return true;
                const FVector Cup = Mode->GetRange()->GetCupLocation();
                FVector Spot;
                if (!LieSearch::FindLie(*Mode, EOpenFairwaySurface::Green, FVector2D(Cup) - FVector2D(1000), FVector2D(Cup) + FVector2D(1000), 50,
                        6.0, 9.0, Spot))
                    return Fail(TEXT("No green 6 to 9 m from the cup."));
                if (!Mode->PlaceBallAt(Spot))
                    return Fail(TEXT("The putt's lie could not be placed."));
                FOpenFairwayLaunch Putt;
                Putt.BallSpeedMph = 8.2f;
                Putt.bHasTotalSpin = true;
                if (!Test->TestTrue(TEXT("The putt launches"), Ball->Launch(Putt)))
                    return true;
                RollStart = 0.0;
                break;
            }
            case 5:
                if (Ball->IsMoving())
                {
                    const bool bOnGreen = Result.Surface == EOpenFairwaySurface::Green;
                    if (bRolling && bOnGreen)
                    {
                        if (RollStart == 0.0)
                            RollStart = Now;
                        GreenRollS = Now - RollStart;
                        if (Dilation != 1.0f)
                            Test->AddError(FString::Printf(TEXT("The putt sped up to %.0fx on the green after %.2f s."), Dilation, GreenRollS));
                    }
                    return false;
                }
                Test->AddInfo(FString::Printf(TEXT("The putt rolled %.2f s on the green."), GreenRollS));
                Test->TestTrue(FString::Printf(TEXT("The putt rolls past the %.1f s delay on the green"), DelayS), GreenRollS > DelayS + SlackS);
                return true;
            }
            ++Stage;
            return false;
        }

    private:
        bool Commit(UWorld& World, int32 Tenths) const
        {
            GolfSettings::FPreferences Preferences = GolfSettings::Get();
            Preferences.AutoFastForwardTenths = Tenths;
            return Test->TestTrue(FString::Printf(TEXT("Auto fast-forward set to %d tenths"), Tenths), GolfSettings::Commit(Preferences, &World));
        }

        void Hit(AUOpenGolfPlayerController& Controller) const
        {
            Controller.SelectReplayShot(0);
            FOpenGolfPermissionTestAccess::Set(Controller.GetWorld());
            Controller.InjectReplayShot();
        }

        bool Fail(const TCHAR* Message) const
        {
            Test->AddError(Message);
            return true;
        }

        FAutomationTestBase* Test;
        TOptional<GolfSettings::FPreferences> SavedPreferences;
        int32 Stage = 0;
        int32 LastShot = INDEX_NONE;
        double RollStart = 0.0;
        double SkippedAfter = -1.0;
        double GreenRollS = 0.0;
        float SkippedTotalM = 0.0f;
    };
} // namespace AutoFastForwardPlayTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAutoFastForwardPlayTest, "UOpenGolf.Range.AutoFastForward",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAutoFastForwardPlayTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<AutoFastForwardPlayTestDetail::FCheckAutoFastForward>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
