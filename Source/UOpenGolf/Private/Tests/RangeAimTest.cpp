// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "TestMaps.h"
#include "Tests/PermissionTestAccess.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "Play/OpenGolfPlayRules.h"
#include "OpenFairwayBall.h"
#include "Tests/AutomationEditorCommon.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

// The aim turns the teed ball and the tee camera, is limited, cannot change during or after a
// shot, turns the launch itself and stays set after the automatic re-tee, as does the hole map's target.
class FVerifyRangeAim : public IAutomationLatentCommand
{
public:
    explicit FVerifyRangeAim(FAutomationTestBase* InTest)
        : Test(InTest) {}

    virtual bool Update() override
    {
        if (GetCurrentRunTime() > 90.0)
        {
            Test->AddError(TEXT("Timed out verifying the range aim."));
            return true;
        }
        UWorld* World = GEditor->PlayWorld;
        auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        auto* Controller = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
        if (!World || !World->HasBegunPlay() || !Mode || !Mode->GetRange() || !Mode->GetBall() || !Controller || !Controller->GetViewTarget())
        {
            return false;
        }
        const AOpenFairwayBall* Ball = Mode->GetBall();
        const FVector FromTee = Ball->GetActorLocation() - Mode->GetRange()->GetTeeLocation();
        const double FromTeeCm = FromTee.Size2D();
        const double BearingDeg = FMath::RadiansToDegrees(FMath::Atan2(FromTee.Y, FromTee.X));
        FOpenFairwayShotResult Result;
        const bool bHasResult = Ball->GetShotResult(Result);

        switch (Stage)
        {
        case 0:
        {
            // The hole map's target ring: at the cup's distance until the map is clicked, then where it was clicked.
            Test->TestEqual(TEXT("The aim target starts at the cup's distance"), Controller->GetAimTargetDistanceCm(),
                Mode->GetDistanceToCupM() * 100.0, 1.0);
            const FVector2D Clicked = FVector2D(Ball->GetActorLocation()) + FVector2D(15000, 3000);
            Test->TestTrue(TEXT("Aiming at a map point turns on the tee"), Controller->AimToward(Clicked));
            Test->TestEqual(TEXT("Aiming at a map point sets the target's distance"), Controller->GetAimTargetDistanceCm(),
                FVector2D(15000, 3000).Size(), 1.0);
            Test->TestTrue(TEXT("Aim turns on the tee"), Controller->SetAimYaw(30.0f));
            Test->TestEqual(TEXT("Turning the aim keeps the target's distance"), Controller->GetAimTargetDistanceCm(),
                FVector2D(15000, 3000).Size(), 1.0);
            TurnFrame = GFrameCounter;
            CameraYawBeforeTurn = Controller->GetViewTarget()->GetActorRotation().Yaw;
            break;
        }
        case 1:
            // In the editor's first Play session the controller can miss the frame after the turn, so wait
            // for the camera's first update (a few frames at most). That update must already be the full turn.
            if (FMath::IsNearlyEqual(Controller->GetViewTarget()->GetActorRotation().Yaw, CameraYawBeforeTurn, 1.0e-4) && GFrameCounter - TurnFrame < 10)
                return false;
            Test->AddInfo(FString::Printf(TEXT("Tee camera moved %llu frames after the turn."), GFrameCounter - TurnFrame));
            Test->TestEqual(TEXT("Teed ball faces the aim"), Ball->GetActorRotation().Yaw, 30.0, 0.01);
            Test->TestEqual(TEXT("Tee camera faces the aim"), Controller->GetViewTarget()->GetActorRotation().Yaw, 30.0, 0.01);
            {
                // The camera moves with the turn, not after it: it is already behind the ball on the new line.
                const FVector CameraToBall = Ball->GetActorLocation() - Controller->GetViewTarget()->GetActorLocation();
                Test->TestEqual(TEXT("Tee camera sits on the aim line"), FMath::RadiansToDegrees(FMath::Atan2(CameraToBall.Y, CameraToBall.X)), 30.0, 0.5);
                Test->TestEqual(TEXT("Tee camera keeps its distance"), CameraToBall.Size2D(), 600.0, 1.0);
            }
            // A tap turns exactly one step, whatever the frame rate.
            Test->TestTrue(TEXT("A tap of D turns"), Controller->NudgeAim(1));
            Test->TestEqual(TEXT("A tap turns one step"), Controller->GetAimYaw(), 30.0f + OpenGolfPlay::AimTapStepDeg, 1e-4f);
            Controller->NudgeAim(-1);
            Test->TestEqual(TEXT("A tap of A turns back"), Controller->GetAimYaw(), 30.0f, 1e-4f);
            Test->TestEqual(TEXT("The range reads the aim off its target line"), Controller->GetAimOffsetDeg(), 30.0f, 1e-4f);
            // The aim, and the camera behind it, turn all the way round.
            Test->TestTrue(TEXT("The aim turns past the old 45 degree limit"), Controller->SetAimYaw(170.0f));
            Test->TestEqual(TEXT("The aim points backwards"), Controller->GetAimYaw(), 170.0f, 1e-4f);
            Controller->SetAimYaw(-190.0f);
            Test->TestEqual(TEXT("A turn past 180 degrees comes round"), Controller->GetAimYaw(), 170.0f, 1e-4f);
            Test->TestEqual(TEXT("The offset reads the full turn"), Controller->GetAimOffsetDeg(), 170.0f, 1e-3f);
            TurnFrame = GFrameCounter;
            CameraYawBeforeTurn = Controller->GetViewTarget()->GetActorRotation().Yaw;
            break;
        case 2:
        {
            // The camera follows on its next update, already behind the ball on the turned line.
            if (FMath::IsNearlyEqual(Controller->GetViewTarget()->GetActorRotation().Yaw, CameraYawBeforeTurn, 1.0e-4) && GFrameCounter - TurnFrame < 10)
                return false;
            const FVector CameraToBall = Ball->GetActorLocation() - Controller->GetViewTarget()->GetActorLocation();
            Test->TestEqual(TEXT("The tee camera sits behind the ball on the turned line"),
                FMath::RadiansToDegrees(FMath::Atan2(CameraToBall.Y, CameraToBall.X)), 170.0, 0.5);
            Test->TestEqual(TEXT("The tee camera faces the turned aim"), Controller->GetViewTarget()->GetActorRotation().Yaw, 170.0, 0.5);
            Controller->SetAimYaw(0.0f);
            Controller->SelectReplayShot(0);
            FOpenGolfPermissionTestAccess::Set(Controller->GetWorld());
            Controller->InjectReplayShot();
            break;
        }
        case 3:
            if (FromTeeCm < 300.0)
                return false;
            StraightBearingDeg = BearingDeg;
            Test->TestFalse(TEXT("Aim cannot turn in flight"), Controller->SetAimYaw(10.0f));
            Test->TestEqual(TEXT("Aim unchanged in flight"), Controller->GetAimYaw(), 0.0f);
            Controller->ResetBallToTee();
            break;
        case 4:
            Test->TestTrue(TEXT("Aim turns after the re-tee"), Controller->SetAimYaw(20.0f));
            FOpenGolfPermissionTestAccess::Set(Controller->GetWorld());
            Controller->InjectReplayShot();
            break;
        case 5:
            if (FromTeeCm < 300.0)
                return false;
            // The same shot leaves the tee turned by exactly the aim.
            Test->TestEqual(TEXT("Launch follows the aim"), BearingDeg - 20.0, StraightBearingDeg, 0.5);
            break;
        case 6:
            if (!bHasResult || !Result.bAtRest)
                return false;
            Test->TestFalse(TEXT("Aim cannot turn under a stopped ball"), Controller->SetAimYaw(0.0f));
            Test->AddInfo(FString::Printf(TEXT("Aimed 20 deg right: stopped %.1f m from the tee at bearing %.1f deg, %.1f m offline, lie %s."),
                FromTeeCm / 100.0, BearingDeg, Result.LateralM, *UEnum::GetValueAsString(Result.Surface)));
            break;
        default:
            if (Ball->IsMoving() || FromTeeCm > 1.0)
                return false;
            Test->TestEqual(TEXT("Aim kept after the automatic re-tee"), Controller->GetAimYaw(), 20.0f);
            Test->TestEqual(TEXT("Re-teed ball faces the aim"), Ball->GetActorRotation().Yaw, 20.0, 0.01);
            // The re-tee is the same lie, so the target stays where it was set, as the aim does.
            Test->TestEqual(TEXT("Target kept after the automatic re-tee"), Controller->GetAimTargetDistanceCm(),
                FVector2D(15000, 3000).Size(), 1.0);
            return true;
        }
        ++Stage;
        return false;
    }

private:
    FAutomationTestBase* Test;
    int32 Stage = 0;
    uint64 TurnFrame = 0;
    double CameraYawBeforeTurn = 0.0;
    double StraightBearingDeg = 0.0;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRangeAimTest, "UOpenGolf.Range.Aim",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRangeAimTest::RunTest(const FString& Parameters)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the range map."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FVerifyRangeAim>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
