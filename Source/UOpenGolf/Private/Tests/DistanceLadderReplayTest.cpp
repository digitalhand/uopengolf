// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "TestMaps.h"
#include "Engine/GameViewportClient.h"
#include "FileHelpers.h"
#include "OpenFairwayBall.h"
#include "LaunchMonitorTypes.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/PermissionTestAccess.h"
#include "Tests/RenderedPlay.h"
#include "Training/DistanceLadder.h"
#include "Training/TargetRings.h"
#include "Training/TrainingScoring.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

namespace
{
    class FReplayLadderShots : public IAutomationLatentCommand
    {
    public:
        explicit FReplayLadderShots(FAutomationTestBase& InTest) : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 90)
            {
                Test.AddError(TEXT("Timed out replaying the 35 yd ladder shot"));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            auto* Player = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
            if (!Mode || !Player || !Mode->GetBall() || !Mode->GetTrainingSession() || !World->GetGameViewport())
                return false;

            ATrainingSession* Session = Mode->GetTrainingSession();
            if (ShotsHit == 0)
            {
                FindSpeeds(*World, *Mode);
                if (!Test.TestTrue(TEXT("Start Distance Ladder"), Session->StartDrill(UDistanceLadder::StaticClass(), 3)))
                    return true;
                FOpenGolfPermissionTestAccess::Set(World);
                Player->SelectCustomShot();
            }
            auto* Ladder = CastChecked<UDistanceLadder>(Session->Active());
            if (Mode->GetBall()->IsMoving())
            {
                if (Ladder->GetState().TotalShots != ShotsHit - 1)
                {
                    Test.AddError(TEXT("The ladder scored a ball still in motion"));
                    return true;
                }
                return false;
            }
            if (ShotsHit < UE_ARRAY_COUNT(Targets))
            {
                if (!Test.TestEqual(TEXT("Target before the shot"), Ladder->TargetYards(), Targets[ShotsHit]))
                    return true;
                FOpenGolfCustomShot Shot;
                Shot.BallSpeedMps = SpeedsMph[ShotsHit] / LaunchMonitorMphPerMps;
                Player->SetCustomShot(Shot);
                Player->InjectReplayShot();
                Pin = Mode->GetCupLocation();
                ++ShotsHit;
                return !Test.TestTrue(TEXT("The custom shot launched"), Mode->GetBall()->IsMoving());
            }

            if (!bCaptured)
            {
                const double Distance = FVector::Dist2D(Mode->GetBall()->GetActorLocation(), Pin);
                Test.AddInfo(FString::Printf(TEXT("35 yd shot stopped %.17g cm from the cup"), Distance));
                Test.TestEqual(TEXT("The 35 yd shot advances to 45 yd"), Ladder->TargetYards(), 45);
                Test.TestEqual(TEXT("Each stopped ball scored once"), Ladder->GetState().TotalShots, 3);
                const auto Window = World->GetGameViewport()->GetWindow();
                if (!Test.TestTrue(TEXT("A rendered Play window"), Window.IsValid()))
                    return true;
                Test.TestTrue(TEXT("The HUD awards the line touch"), RenderedPlay::HasText(Window.ToSharedRef(), TEXT("on the 3 ft line"), true));
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("TrainingGames/ladder-35yd-rest.png"));
                bCaptured = true;
            }
            if (Ladder->GetPendingYards())
                return false;
            Test.TestEqual(TEXT("The next pin is at 45 yd"), Ladder->GetPinYards(), 45);
            return true;
        }

    private:
        /**
         * The reported session's shots, at 16 degrees with 5000 rpm backspin: two inside the ring, then one that stops on
         * its 3 ft line. The speeds that do it depend on the ground, so a ball of the test's own finds them first.
         */
        void FindSpeeds(UWorld& World, const AUOpenGolfGameMode& Mode)
        {
            const AUOpenGolfRange& Range = *Mode.GetRange();
            const FVector Tee = Range.GetTeeLocation(), Line = (Range.GetTargetLineEnd() - Tee).GetSafeNormal2D();
            auto* Ball = World.SpawnActor<AOpenFairwayBall>(Mode.GetBall()->GetClass());
            Ball->bDrawTracer = false;
            Ball->WindSpeedMph = Mode.GetBall()->WindSpeedMph;
            Ball->WindFromDeg = Mode.GetBall()->WindFromDeg;
            Ball->GreenStimpFeet = Mode.GetBall()->GreenStimpFeet;
            for (int32 Shot = 0; Shot < UE_ARRAY_COUNT(Targets); ++Shot)
            {
                const double TargetCm = Targets[Shot] * TrainingScoring::CmPerYard, RingCm = 3 * TrainingScoring::CmPerFoot;
                const double Stripe = UTargetRings::EdgeWidthCm(TargetCm);
                const bool bOnLine = Shot == UE_ARRAY_COUNT(Targets) - 1;
                double Closest = UE_BIG_NUMBER;
                for (float Mph = Shot > 0 ? SpeedsMph[Shot - 1] : 20; Mph < 60 && SpeedsMph[Shot] == 0; Mph += .02f)
                {
                    FOpenGolfCustomShot Custom;
                    Custom.BallSpeedMps = Mph / LaunchMonitorMphPerMps;
                    FOpenFairwayLaunch Launch;
                    Launch.BallSpeedMph = Mph;
                    Launch.VerticalLaunchDeg = Custom.VerticalLaunchDeg;
                    Launch.bHasTotalSpin = Launch.bHasBackSpin = Launch.bHasSpinAxis = true;
                    Launch.TotalSpinRpm = Launch.BackSpinRpm = Custom.TotalSpinRpm;
                    Ball->PlaceAt(Mode.GetBall()->GetActorLocation());
                    Ball->AimYawDeg = Mode.GetBall()->AimYawDeg;
                    Ball->Launch(Launch);
                    for (int32 Frame = 0; Frame < 30 * 60 && Ball->IsMoving(); ++Frame)
                        Ball->Tick(1.f / 60);
                    // Inside the ring with room to spare, or on its line: the range's slopes move a ball sideways as it rolls.
                    const double Away = FVector::Dist2D(Ball->GetActorLocation(), Tee + Line * TargetCm);
                    Closest = FMath::Min(Closest, Away);
                    // On the line, as the game says it: at or past the ring's radius, and still a hit (TargetDrill.cpp).
                    if (bOnLine ? Away > RingCm + 1 && TrainingScoring::IsHit(Away + 1, false, false, RingCm, Stripe) : Away < RingCm * .75)
                        SpeedsMph[Shot] = Mph;
                }
                Test.TestTrue(FString::Printf(TEXT("A shot for %d yd (%.2f mph; closest %.0f cm)"), Targets[Shot], SpeedsMph[Shot], Closest),
                    SpeedsMph[Shot] > 0);
            }
            Ball->Destroy();
        }

        static constexpr int32 Targets[] = {15, 25, 35};
        float SpeedsMph[UE_ARRAY_COUNT(Targets)] = {};
        FAutomationTestBase& Test;
        FVector Pin;
        int32 ShotsHit = 0;
        bool bCaptured = false;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDistanceLadderReplayTest, "UOpenGolf.Visual.DistanceLadderReplay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FDistanceLadderReplayTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<RenderedPlay::FStartInWindow>());
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FReplayLadderShots>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
