// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Tests/RenderedPlay.h"
#include "TestMaps.h"
#include "Tests/HoleMapContent.h"
#include "Tests/AutomationEditorCommon.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "OpenFairwayBall.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Tests/TestCourses.h"
#include "Tests/LieSearch.h"
#include "UOpenGolfGameMode.h"
#include "BallPlacementComponent.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"
#include "Tests/PermissionTestAccess.h"
#include "UI/Hud/HoleMinimap.h"
#include "Widgets/Text/STextBlock.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoleMapFrameTest, "UOpenGolf.Minimap.Projection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHoleMapFrameTest::RunTest(const FString&)
{
    TestEqual(TEXT("The render target keeps the frame's aspect"), double(FHoleMapFrame::TextureWidth) / FHoleMapFrame::TextureHeight,
        FHoleMapFrame::Aspect, 1e-3);
    for (const FVector Cup : {FVector(36576, 0, 20), FVector(-19000, 24000, 300)})
    {
        const FVector Tee(-3500, 700, 95);
        const auto Frame = FHoleMapFrame::FromHole(Tee, Cup, 3200, 18000, 2800);
        TestTrue(TEXT("Pin above tee"), Frame.ToUV(FVector2D(Cup)).Y < Frame.ToUV(FVector2D(Tee)).Y);
        for (const FVector Point : {Tee, Cup, Tee + FVector(5000, -890, 0)})
            TestTrue(TEXT("World hit round trip"), Frame.ToWorld(Frame.ToUV(FVector2D(Point))).Equals(FVector2D(Point), .01));
    }
    TestEqual(TEXT("A tee on its cup still frames the minimum"), FHoleMapFrame::FromHole(FVector::ZeroVector, FVector::ZeroVector, 0, 0, 0).Length,
        FHoleMapFrame::MinimumLength);
    return true;
}

namespace HoleMapTestDetail
{
    /** The text of the header's block tagged Tag, or empty when it is missing. */
    FString HeaderText(const TSharedRef<SWindow>& Window, FName Tag)
    {
        const TSharedPtr<SWidget> Text = RenderedPlay::WithTag(Window, Tag);
        return Text ? StaticCastSharedPtr<STextBlock>(Text)->GetText().ToString() : FString();
    }

    /** The lie the hole map's header shows, or empty when the header is missing. */
    FString HeaderLie(const TSharedRef<SWindow>& Window) { return HeaderText(Window, TEXT("HoleMapLie")); }
} // namespace HoleMapTestDetail

namespace
{
    using HoleMapTestDetail::HeaderLie;
    using HoleMapTestDetail::HeaderText;

    /**
     * Clicks on the HUD's hole map: aiming at address, placing the ball during placement, nothing in flight, right clicks
     * to the game; the heat map tool under the green grid's.
     */
    class FClickHoleMap : public IAutomationLatentCommand
    {
    public:
        explicit FClickHoleMap(FAutomationTestBase& InTest)
            : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 100)
            {
                Test.AddError(FString::Printf(TEXT("Timed out at stage %d waiting for %s"), Stage, WaitingFor));
                return true;
            }
            // Records what the test is waiting for, so a timeout names it.
            const auto Wait = [this](const TCHAR* For) { WaitingFor = For; return false; };
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            if (!Mode || !Mode->GetBall() || !World->GetGameViewport())
                return Wait(TEXT("Play to start"));
            const TSharedPtr<SWindow> Window = World->GetGameViewport()->GetWindow();
            if (!Window)
                return Wait(TEXT("the game window"));
            const TSharedPtr<SWidget> Map = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMinimap"));
            if (!Map)
                return Wait(TEXT("the minimap widget"));
            if (Map->GetTickSpaceGeometry().GetLocalSize().X < 1)
                return Wait(Map->GetVisibility().IsVisible() ? TEXT("the minimap's layout") : TEXT("the hole map capture"));

            auto* Player = CastChecked<AUOpenGolfPlayerController>(World->GetFirstPlayerController());
            const TSharedPtr<SWidget> Resize = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapResize"));
            if (!Test.TestTrue(TEXT("The minimap has a resize button"), Resize.IsValid()))
                return true;
            const FVector2D MapSize = Map->GetTickSpaceGeometry().GetLocalSize();
            const FVector2D OriginalSize(SHoleMinimap::Width, SHoleMinimap::Height);
            const FVector2D DrawnSize = RenderedPlay::PointOn(*Map, {1, 1}) - RenderedPlay::PointOn(*Map, {0, 0});
            const FVector2D AimPoint = RenderedPlay::PointOn(*Map, {.9, .65});
            const auto Click = [&] { RenderedPlay::Click(Window.ToSharedRef(), AimPoint); };
            const auto ToggleSize = [&]
            {
                const float Yaw = Player->GetAimYaw();
                const double Distance = Player->GetAimTargetDistanceCm();
                RenderedPlay::Click(Window.ToSharedRef(), RenderedPlay::PointOn(*Resize));
                Test.TestEqual(TEXT("Resizing preserves the aim direction"), Player->GetAimYaw(), Yaw);
                Test.TestEqual(TEXT("Resizing preserves the aim target distance"), Player->GetAimTargetDistanceCm(), Distance);
            };
            switch (Stage)
            {
            case 0:
            {
                const AUOpenGolfRange* Range = Mode->GetRange();
                const UTextureRenderTarget2D* Capture = Range->GetHoleMapCaptureTarget();
                Test.TestTrue(TEXT("The hole map is captured at the frame's size"), Capture && Capture->SizeX == FHoleMapFrame::TextureWidth
                    && Capture->SizeY == FHoleMapFrame::TextureHeight);
                HoleMapContent::ShowsTurf(Test, Range->GetHoleMapCaptureTarget(), TEXT("Training"));
                const UTexture2D* Picture = Range->GetHoleMapTexture();
                Test.TestTrue(TEXT("The finished picture has mips for the zoomed-out view"), Picture && Picture->GetNumMips() > 1);
                Test.TestTrue(TEXT("The hole map samples the ground's height"), Range->GetHoleMapHeights().IsValid());
                const TSharedPtr<SWidget> Footer = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapFooter"));
                Test.TestTrue(TEXT("The hole map has its header and elevation footer"),
                    RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapHeader")).IsValid() && Footer.IsValid());
                const FVector2D ResizeCenter = RenderedPlay::PointOn(*Resize);
                Test.TestTrue(TEXT("The resize button is at the left of the footer"), Footer.IsValid()
                    && Footer->GetTickSpaceGeometry().IsUnderLocation(ResizeCenter) && ResizeCenter.X < RenderedPlay::PointOn(*Footer).X);
                // The hole and par are in the course heading; the header keeps the lie and its penalties.
                Test.TestTrue(TEXT("The header shows the lie's speed and spin penalties"),
                    RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapLieCut")).IsValid() && RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapSpinCut")).IsValid());
                Test.TestEqual(TEXT("The minimap starts at its original size"), MapSize, OriginalSize);
                {
                    const TSharedPtr<SWidget> GridTool = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapGreenGrid"));
                    const TSharedPtr<SWidget> HeatMapTool = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapHeatMap"));
                    if (!Test.TestTrue(TEXT("The minimap has green grid and heat map tools"), GridTool.IsValid() && HeatMapTool.IsValid()))
                        return true;
                    const FVector2D GridAt = RenderedPlay::PointOn(*GridTool), HeatMapAt = RenderedPlay::PointOn(*HeatMapTool);
                    Test.TestTrue(TEXT("The heat map tool sits under the green grid tool"),
                        HeatMapAt.Y > GridAt.Y && FMath::IsNearlyEqual(HeatMapAt.X, GridAt.X, 1.0) && Map->GetTickSpaceGeometry().IsUnderLocation(HeatMapAt));
                    const SHoleMinimap& Minimap = static_cast<const SHoleMinimap&>(*Map);
                    const bool bHeatMapWas = Minimap.IsHeatMapShown();
                    RenderedPlay::Click(Window.ToSharedRef(), HeatMapAt);
                    Test.TestEqual(TEXT("A click on the heat map tool switches the heat map"), Minimap.IsHeatMapShown(), !bHeatMapWas);
                    RenderedPlay::Click(Window.ToSharedRef(), HeatMapAt);
                    Test.TestEqual(TEXT("A second click switches it back"), Minimap.IsHeatMapShown(), bHeatMapWas);
                }
                OriginalDrawnSize = DrawnSize;
                ToggleSize();
                ++Stage;
                return false;
            }
            case 1:
            {
                if (!MapSize.Equals(OriginalSize * 1.5, .01) || DrawnSize.X <= OriginalDrawnSize.X || DrawnSize.Y <= OriginalDrawnSize.Y)
                    return Wait(TEXT("the map to grow by 50% in both layout dimensions"));
                Click();
                Test.TestTrue(TEXT("Click turns range aim right"), Player->GetAimYaw() > 5);
                const FVector Lie = Mode->GetRange()->GetTeeLocation() + FVector(6500, 1000, 0);
                Test.TestTrue(TEXT("Practice lie placed"), Mode->PlaceBallAt(Lie));
                {
                    // While placing, a click on the map puts the ball on the ground at the point it shows: here halfway
                    // from the lie to the cup, on the map as it is drawn now.
                    Player->SetPlacingBall(true);
                    const FHoleMapFrame View = StaticCastSharedPtr<SHoleMinimap>(Map)->GetView();
                    const FVector2D Spot = FMath::Lerp(FVector2D(Lie), FVector2D(Mode->GetRange()->GetOriginalCup().Position), 0.5);
                    const FVector2D SpotUV = View.ToUV(Spot);
                    Test.TestTrue(TEXT("The spot is on the map"), SpotUV.ComponentwiseAllGreaterThan(FVector2D(.02)) && SpotUV.ComponentwiseAllLessThan(FVector2D(.98)));
                    RenderedPlay::Click(Window.ToSharedRef(), RenderedPlay::PointOn(*Map, SpotUV));
                    Test.TestFalse(TEXT("A map click during placement finishes placing"), Player->IsPlacingBall());
                    // Within a couple of the map's pixels, the precision of a click.
                    Test.TestTrue(TEXT("A map click during placement puts the ball at the point the map shows"),
                        FVector2D::Distance(FVector2D(Mode->GetBall()->GetActorLocation()), Spot) < 2.0 * View.Length / MapSize.Y);

                    // With the pointer over the map, the flag's distance preview and the gamepad's A (UBallPlacementComponent::PlaceAtPointer)
                    // use the point the map shows too, not the world behind the panel.
                    Test.TestTrue(TEXT("Practice lie placed for the pointer"), Mode->PlaceBallAt(Lie));
                    Player->SetPlacingBall(true);
                    const FVector2D At = RenderedPlay::PointOn(*Map, SpotUV);
                    FSlateApplication::Get().RoutePointerMoveEvent(RenderedPlay::PathAt(Window.ToSharedRef(), At),
                        RenderedPlay::MouseAt(At, At, false, EKeys::Invalid), false);
                    FHitResult Preview;
                    Test.TestTrue(TEXT("Over the map, the placement preview is the point the map shows"), Player->GetBallPlacement()->GetPreview(Preview)
                        && FVector2D::Distance(FVector2D(Preview.ImpactPoint), Spot) < 2.0 * View.Length / MapSize.Y);
                    Test.TestTrue(TEXT("A over the map places the ball"), Player->GetBallPlacement()->PlaceAtPointer() && !Player->IsPlacingBall());
                    Test.TestTrue(TEXT("A over the map puts the ball at the point the map shows"),
                        FVector2D::Distance(FVector2D(Mode->GetBall()->GetActorLocation()), Spot) < 2.0 * View.Length / MapSize.Y);

                    // Slate sends a double-click's second click as its own event; on the map or the panel's header it
                    // stops there, where the game would read it as a press and place the ball in the world behind.
                    Test.TestTrue(TEXT("Practice lie placed for a double-click"), Mode->PlaceBallAt(Lie));
                    Player->SetPlacingBall(true);
                    const TSharedPtr<SWidget> Header = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapHeader"));
                    if (Test.TestTrue(TEXT("The hole map has a header"), Header.IsValid()))
                    {
                        for (const FVector2D Point : {At, RenderedPlay::PointOn(*Header)})
                        {
                            const FReply Reply = FSlateApplication::Get().RoutePointerDoubleClickEvent(RenderedPlay::PathAt(Window.ToSharedRef(), Point),
                                RenderedPlay::MouseAt(Point, Point, true, EKeys::LeftMouseButton));
                            Test.TestTrue(TEXT("A double-click on the hole map panel stops there"), Reply.IsEventHandled());
                        }
                    }
                    Test.TestTrue(TEXT("A double-click on the map places the ball at the point it shows"), !Player->IsPlacingBall()
                        && FVector2D::Distance(FVector2D(Mode->GetBall()->GetActorLocation()), Spot) < 2.0 * View.Length / MapSize.Y);
                }
                Test.TestTrue(TEXT("Practice lie placed again"), Mode->PlaceBallAt(Lie));
                PreviousYaw = Player->GetAimYaw();
                Player->SetPlacingBall(true);
                // Other buttons pass through the map to the game, where a right click cancels placing as anywhere else.
                const FPointerEvent RightDown(0, AimPoint, AimPoint, TSet<FKey>{EKeys::RightMouseButton}, EKeys::RightMouseButton, 0.0f, FModifierKeysState());
                const FPointerEvent RightUp(0, AimPoint, AimPoint, TSet<FKey>(), EKeys::RightMouseButton, 0.0f, FModifierKeysState());
                Test.TestFalse(TEXT("The map leaves the right button to the game"),
                    Map->OnMouseButtonDown(Map->GetTickSpaceGeometry(), RightDown).IsEventHandled());
                FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr, RightDown);
                FSlateApplication::Get().ProcessMouseButtonUpEvent(RightUp);
                CancelBy = GetCurrentRunTime() + 1;
                ++Stage;
                return false;
            }
            case 2:
                // The game reads the right click on its next input tick.
                if (Player->IsPlacingBall() && GetCurrentRunTime() < CancelBy)
                    return Wait(TEXT("the right click to cancel placing"));
                Test.TestFalse(TEXT("A right click on the map cancels placing"), Player->IsPlacingBall());
                Player->CancelPlacingBall();
                {
                    // Away from the tee the map zooms toward the ball and the cup; a click aims at the point it shows.
                    const FHoleMapFrame View = StaticCastSharedPtr<SHoleMinimap>(Map)->GetView();
                    const FVector2D Target = View.ToWorld({.9, .65});
                    const FVector2D FromBall = Target - FVector2D(Mode->GetBall()->GetActorLocation());
                    Click();
                    Test.TestTrue(TEXT("Click aims from new lie"), Player->GetAimYaw() > PreviousYaw + 5);
                    // The aim turns all the way round, so the click aims exactly at the point the zoomed map shows.
                    const double ClickDeg = FMath::RadiansToDegrees(FMath::Atan2(FromBall.Y, FromBall.X));
                    Test.TestEqual(TEXT("Click aims at the point the zoomed map shows"), FRotator::NormalizeAxis(double(Player->GetAimYaw()) - ClickDeg), 0.0, 0.5);
                    Test.TestEqual(TEXT("Click sets the target at that point"), Player->GetAimTargetDistanceCm(), FromBall.Size(), 50.0);
                }
                ToggleSize();
                ShotOrigin = Mode->GetBall()->GetActorLocation();
                CaptureAt = GetCurrentRunTime() + 1;
                ++Stage;
                return false;
            case 3:
            {
                if (GetCurrentRunTime() < CaptureAt)
                    return Wait(TEXT("the address view to settle"));
                Test.TestEqual(TEXT("Toggling again restores the original layout size"), MapSize, OriginalSize);
                Test.TestTrue(TEXT("Toggling again restores the original drawn size"), DrawnSize.Equals(OriginalDrawnSize, .01));
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("Minimap-address.png"));
                AddressLie = HeaderLie(Window.ToSharedRef());
                Test.TestFalse(TEXT("The header names the lie at address"), AddressLie.IsEmpty());
                Test.TestEqual(TEXT("A Training lie shows its speed penalty"), HeaderText(Window.ToSharedRef(), TEXT("HoleMapLieCut")),
                    OpenGolfPlay::LieCutLabel(Mode->GetLieCut()));
                Test.TestEqual(TEXT("A Training lie shows its spin penalty"), HeaderText(Window.ToSharedRef(), TEXT("HoleMapSpinCut")),
                    OpenGolfPlay::SpinCutLabel(Mode->GetLieCut()));
                FOpenGolfPermissionTestAccess::Set(World);
                Player->InjectReplayShot();
                const float MovingYaw = Player->GetAimYaw();
                RenderedPlay::Click(Window.ToSharedRef(), RenderedPlay::PointOn(*Map, {.1, .6}));
                Test.TestEqual(TEXT("Map click preserves aim in flight"), Player->GetAimYaw(), MovingYaw);
                Window->Resize(FVector2D(960, 600));
                ++Stage;
                return false;
            }
            case 4:
                // The header has ticked at least once since the launch: in the air it keeps the lie the ball was hit from.
                if (!bCheckedFlightLie && Mode->GetBall()->GetBallState() == EOpenFairwayBallState::Flight)
                {
                    const FString FlightLie = HeaderLie(Window.ToSharedRef());
                    Test.TestEqual(TEXT("In flight the header keeps the lie the ball was hit from"), FlightLie, AddressLie);
                    Test.TestFalse(TEXT("The header never says In flight"), FlightLie == TEXT("In flight"));
                    bCheckedFlightLie = true;
                }
                if (!Mode->GetBall()->GetResult().bAtRest)
                    return Wait(TEXT("the shot to come to rest"));
                Test.TestTrue(TEXT("The flight lie was checked"), bCheckedFlightLie);
                Test.TestTrue(TEXT("New lie after rollout"), FVector::Dist2D(Mode->GetBall()->GetActorLocation(), ShotOrigin) > 100);
                Test.TestTrue(TEXT("The resize button is clickable in a short window"),
                    RenderedPlay::PathAt(Window.ToSharedRef(), RenderedPlay::PointOn(*Resize)).ContainsWidget(Resize.Get()));
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("Minimap-landed.png"));
                Player->ResetBallToTee();
                ++Stage;
                return false;
            case 5:
            {
                // A course round, as Courses › Play starts one but without level travel, with the ball in the rough.
                const UGolfCourseDefinition* Course = TestCourses::LoadHunter();
                if (!Test.TestNotNull(TEXT("Hunter Ranch's course loads"), Course))
                    return true;
                if (Mode->GetBall()->IsMoving())
                    Mode->GetBall()->PlaceAt(Mode->GetBall()->GetActorLocation());
                PlayersClub = World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>()->GetClub();
                Mode->SetPlayMode(EOpenGolfPlayMode::Hole, Course);
                FVector Rough;
                if (!Test.TestTrue(TEXT("The hole has rough"), LieSearch::FindApproachRough(*Mode, Rough)))
                    return true;
                Mode->GetBall()->PlaceAt(Rough);
                CaptureAt = GetCurrentRunTime() + 1;
                ++Stage;
                return false;
            }
            case 6:
            {
                if (GetCurrentRunTime() < CaptureAt)
                    return Wait(TEXT("the course header to update"));
                // The hole and par are in the course heading; the header is the lie and what it takes off the shot.
                const FOpenGolfLieCut Cut = Mode->GetLieCut();
                Test.TestFalse(TEXT("The rough is penalised in a course round"), Cut.IsNone());
                Test.TestEqual(TEXT("The header names the rough"), HeaderLie(Window.ToSharedRef()), FString(TEXT("Rough")));
                Test.TestEqual(TEXT("The speed penalty is beside the lie"), HeaderText(Window.ToSharedRef(), TEXT("HoleMapLieCut")), OpenGolfPlay::LieCutLabel(Cut));
                Test.TestEqual(TEXT("The spin penalty is on the right"), HeaderText(Window.ToSharedRef(), TEXT("HoleMapSpinCut")), OpenGolfPlay::SpinCutLabel(Cut));
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("Minimap-course-rough.png"));
                Mode->SetPlayMode(EOpenGolfPlayMode::Range);
                World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>()->SetClub(PlayersClub);
                return true;
            }
            default:
                return true;
            }
        }

    private:
        FAutomationTestBase& Test;
        int32 Stage = 0;
        float PreviousYaw = 0;
        double CancelBy = 0, CaptureAt = 0;
        const TCHAR* WaitingFor = TEXT("Play to start");
        FVector ShotOrigin;
        FVector2D OriginalDrawnSize;
        FString AddressLie;
        bool bCheckedFlightLie = false;
        ELaunchMonitorClub PlayersClub = ELaunchMonitorClub::Driver;
    };
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHoleMapClickTest, "UOpenGolf.Minimap.RenderedClick",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FHoleMapClickTest::RunTest(const FString&)
{
    // Its last stage plays a round of Hunter Ranch, whose holes are on its own map.
    if (!FEditorFileUtils::LoadMap(TestMaps::HunterRanch, false, true))
        return false;
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<RenderedPlay::FStartInWindow>());
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FClickHoleMap>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
