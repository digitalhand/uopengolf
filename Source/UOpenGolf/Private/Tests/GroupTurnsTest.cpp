// SPDX-License-Identifier: MIT
// A two-golfer course round in the saved map: a swing while the ball still moves is refused; the stopped shot shows with
// the hitter's name, then the turn passes and the HUD badge names the next golfer; a swing while the shot still shows is
// the next golfer's, from their own lie.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Course/RoundConditions.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenGolfSettings.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Play/OpenGolfRoundSetup.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/BundledCourse.h"
#include "Tests/PermissionTestAccess.h"
#include "Tests/RenderedPlay.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

namespace GroupTurnsTestDetail
{
    /** Two pitches that stop within seconds of the tee: the first golfer's is the shorter, so they are away next. */
    constexpr float ShortChipMps = 11.176f;
    constexpr float LongChipMps = 17.88f;
    constexpr float ChipLaunchDeg = 20.0f;
    constexpr int32 ChipSpinRpm = 3000;
    /** A ball this close (cm) to a lie is at it. */
    constexpr double AtLieCm = 50.0;
    const TCHAR* const FirstGolfer = TEXT("Avery Fairway");
    const TCHAR* const SecondGolfer = TEXT("Blake Bunker");

    void TickAll(const TSharedRef<SWidget>& Root)
    {
        Root->Tick(FGeometry(), 0, 0);
        FChildren* Children = Root->GetChildren();
        for (int32 Index = 0; Index < Children->Num(); ++Index)
            TickAll(Children->GetChildAt(Index));
    }

    /** The name on the HUD's player badge, as the HUD shows it this frame; empty when there is no badge. */
    FString BadgeName(UWorld& World)
    {
        UGameViewportClient* Viewport = World.GetGameViewport();
        const TSharedPtr<SViewport> Widget = Viewport ? Viewport->GetGameViewportWidget() : nullptr;
        if (!Widget)
            return FString();
        // The bar refreshes on its own tick, which a run without a window may not give it.
        if (const TSharedPtr<SWidget> Bar = RenderedPlay::WithTag(Widget.ToSharedRef(), TEXT("PlayControls")))
            TickAll(Bar.ToSharedRef());
        const TSharedPtr<SWidget> Name = RenderedPlay::WithTag(Widget.ToSharedRef(), TEXT("PlayerBadgeName"));
        return Name ? StaticCastSharedPtr<STextBlock>(Name)->GetText().ToString() : FString();
    }

    const OpenGolfPlay::FScoredHole& HoleOf(const AUOpenGolfGameMode& Mode, int32 Seat)
    {
        return Mode.GetScorecard().Players[Seat].Holes.FindChecked(Mode.GetHoleNumber());
    }
} // namespace GroupTurnsTestDetail

class FVerifyGroupTurns : public IAutomationLatentCommand
{
public:
    explicit FVerifyGroupTurns(FAutomationTestBase* InTest) : Test(InTest) {}

    virtual bool Update() override
    {
        using namespace GroupTurnsTestDetail;
        if (GetCurrentRunTime() > 90.0)
        {
            Test->AddError(FString::Printf(TEXT("Timed out at stage %d."), Stage));
            return true;
        }
        UWorld* World = GEditor->PlayWorld;
        auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
        auto* Monitor = World ? World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>() : nullptr;
        if (!Mode || !Ball || !Monitor || !Mode->GetRange() || !World->GetGameViewport())
            return false;
        const double Now = World->GetTimeSeconds();
        auto Hit = [&](float SpeedMps)
        {
            // The synthetic sign-in that lets a test hit shots can lapse while a shot rolls out; set it for each one.
            FOpenGolfPermissionTestAccess::Set(World);
            return Monitor->InjectCustomShot(SpeedMps, ChipLaunchDeg, 0, ChipSpinRpm, 0);
        };
        switch (Stage)
        {
        case 0:
        {
            PlayersClub = Monitor->GetClub();
            const UGolfCourseDefinition* Course = BundledCourse::Load();
            if (!Test->TestNotNull(TEXT("The bundled course loads"), Course))
                return true;
            OpenGolfPlay::FOpenGolfRoundSetup Round = RoundConditions::Defaults(*Course, GolfSettings::FPreferences{});
            Round.WindSpeedMph = 0;
            Round.Players = {{FirstGolfer, FString(), FString(), true}, {SecondGolfer}};
            Mode->SetPlayMode(EOpenGolfPlayMode::Hole, Course, &Round);
            Test->TestTrue(TEXT("Two golfers make a group"), Mode->IsGroupRound());
            Test->TestEqual(TEXT("A new group round plays with 3 ft gimmies"), Mode->GetGimmieRadiusFeet(), 3.0f);
            Test->TestTrue(TEXT("The first golfer has the honour"), Mode->GetActiveGolfer() && Mode->GetActiveGolfer()->Name == FirstGolfer);
            Test->TestEqual(TEXT("The badge names the first golfer"), BadgeName(*World), FString(FirstGolfer));
            Test->TestTrue(TEXT("The first golfer's chip is hit"), Hit(ShortChipMps) && Ball->IsMoving());
            ++Stage;
            return false;
        }
        case 1:
            if (Ball->IsMoving())
            {
                if (!bSwungMidRoll)
                {
                    // The next golfer swings before the first golfer's ball stops: that swing is refused, not played as
                    // the first golfer's stroke from where the ball happens to be.
                    bSwungMidRoll = true;
                    Test->TestTrue(TEXT("A swing during the moving shot reaches the game"), Hit(LongChipMps));
                    Test->TestTrue(TEXT("The moving shot keeps rolling"), Ball->IsMoving());
                    Test->TestEqual(TEXT("A refused swing counts no stroke for the first golfer"), HoleOf(*Mode, 0).Score.Strokes, 0);
                    Test->TestEqual(TEXT("A refused swing counts no stroke for the second golfer"), HoleOf(*Mode, 1).Score.Strokes, 0);
                    Test->TestEqual(TEXT("A refused swing leaves the turn with the hitter"), Mode->GetScorecard().Active, 0);
                }
                return false;
            }
            Test->TestTrue(TEXT("The moving shot was swung at"), bSwungMidRoll);
            // The stopped shot shows where it finished, under the hitter's name.
            RestedAt = Now;
            RestLocation = Ball->GetActorLocation();
            Test->TestEqual(TEXT("The first golfer's stroke counts"), HoleOf(*Mode, 0).Score.Strokes, 1);
            Test->TestEqual(TEXT("The second golfer has not played"), HoleOf(*Mode, 1).Score.Strokes, 0);
            Test->TestEqual(TEXT("The turn waits while the shot shows"), Mode->GetScorecard().Active, 0);
            Test->TestEqual(TEXT("The badge still names the hitter"), BadgeName(*World), FString(FirstGolfer));
            ++Stage;
            return false;
        case 2:
            if (Now - RestedAt < AUOpenGolfGameMode::AddressDelayS * 0.5)
                return false;
            Test->TestTrue(TEXT("Halfway through the wait the ball is where it stopped"), Ball->GetActorLocation().Equals(RestLocation, 1.0));
            ++Stage;
            return false;
        case 3:
            if (Now - RestedAt < AUOpenGolfGameMode::AddressDelayS + 0.5)
                return false;
            Test->TestEqual(TEXT("After the wait the turn passes"), Mode->GetScorecard().Active, 1);
            Test->TestTrue(TEXT("The second golfer is up"), Mode->GetActiveGolfer() && Mode->GetActiveGolfer()->Name == SecondGolfer);
            Test->TestTrue(TEXT("The second golfer tees off"), Mode->IsBallOnTee() && Mode->IsBallAtAddress());
            Test->TestEqual(TEXT("The badge names the second golfer"), BadgeName(*World), FString(SecondGolfer));
            Test->TestTrue(TEXT("The second golfer's longer chip is hit"), Hit(LongChipMps) && Ball->IsMoving());
            ++Stage;
            return false;
        case 4:
        {
            if (Ball->IsMoving())
                return false;
            Test->TestEqual(TEXT("The second golfer's stroke counts"), HoleOf(*Mode, 1).Score.Strokes, 1);
            const FVector FirstLie = HoleOf(*Mode, 0).Lie;
            Test->TestTrue(TEXT("The first golfer is away"), FVector::DistSquared2D(FirstLie, Mode->GetCupLocation()) >
                FVector::DistSquared2D(HoleOf(*Mode, 1).Lie, Mode->GetCupLocation()));
            // A swing while the second golfer's shot still shows is the first golfer's, from their own ball.
            Test->TestTrue(TEXT("A shot during the wait is hit"), Hit(ShortChipMps));
            Test->TestEqual(TEXT("A shot during the wait passes the turn first"), Mode->GetScorecard().Active, 0);
            Test->TestTrue(TEXT("It is played from the first golfer's lie"), FVector::Dist2D(Ball->GetActorLocation(), FirstLie) < AtLieCm);
            ++Stage;
            return false;
        }
        case 5:
            if (Ball->IsMoving())
                return false;
            Test->TestEqual(TEXT("The first golfer has played twice"), HoleOf(*Mode, 0).Score.Strokes, 2);
            Test->TestEqual(TEXT("The second golfer has played once"), HoleOf(*Mode, 1).Score.Strokes, 1);
            Ball->PlaceAt(Ball->GetActorLocation());
            Mode->SetPlayMode(EOpenGolfPlayMode::Range);
            Test->TestFalse(TEXT("Training has no group"), Mode->IsGroupRound() || Mode->GetActiveGolfer());
            Monitor->SetClub(PlayersClub);
            return true;
        default:
            return true;
        }
    }

private:
    FAutomationTestBase* Test;
    int32 Stage = 0;
    bool bSwungMidRoll = false;
    double RestedAt = 0.0;
    FVector RestLocation = FVector::ZeroVector;
    ELaunchMonitorClub PlayersClub = ELaunchMonitorClub::Driver;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGroupTurnsTest, "UOpenGolf.Course.GroupTurns",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGroupTurnsTest::RunTest(const FString& Parameters)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the range map."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FVerifyGroupTurns>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

#endif
