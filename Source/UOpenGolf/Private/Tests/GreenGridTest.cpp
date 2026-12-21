// SPDX-License-Identifier: MIT
// The green grid in Play on the range: on by default and laid on the hole's green, left out of the hole map's capture,
// not drawn from the tee (beyond 110 ft of the cup), drawn for a ball waiting 100 ft out, turned to the putt once a
// ball waits on the green and coloured as a height map of it (red low, green high),
// switched off and on there by its tool at the top of the minimap's left edge without turning the aim, left as it is
// when the ball crosses to the far side of the cup or the view turns round (the colours are the green's own), and kept
// on the green while a drill's target cup sits out on the range. The minimap's heat map of the green switches itself on
// for the ball waiting 100 ft out and has its picture; its tool, under the grid's, turns it off, and a new lie within
// 150 yd leaves it as the player set it.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Tests/RenderedPlay.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "GreenGrid/GreenGrid.h"
#include "Hole/OpenGolfCupComponent.h"
#include "OpenGolfTerrain.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"
#include "UI/Hud/HoleMinimap.h"

namespace
{
    /** A ball this far from the cup, towards the tee, waits within the distance the grid shows at (100 ft). */
    constexpr double ApproachCm = 100 * 30.48;
    /** A drill's target this far out from the tee, on the tee-to-cup line. */
    constexpr double TargetFromTeeCm = 9000;
    /** A putt from this far, this far round from the line back to the tee, so the grid has to turn to face it. */
    constexpr double PuttCm = 600;
    constexpr double PuttTurnDeg = 40;
    /** Then a putt from this far on the other side of the cup, along the same line. */
    constexpr double AcrossCm = 300;
    /** Time for the address camera to settle on the putt before the picture. */
    constexpr double SettleSeconds = 2.5;

    /** How far apart two grid directions are, in degrees; a square grid repeats every quarter turn. */
    double GridTurnDeg(FVector2D A, FVector2D B)
    {
        const double Turn = FMath::Fmod(FMath::Abs(FMath::RadiansToDegrees(FMath::Atan2(A.Y, A.X) - FMath::Atan2(B.Y, B.X))), 90.0);
        return FMath::Min(Turn, 90.0 - Turn);
    }

    /** The lines' vertex colours as drawn. */
    TArray<FColor> LineColours(const AGreenGrid& Grid)
    {
        TArray<FColor> Colours;
        if (const FProcMeshSection* Section = Grid.GetLineSection())
            for (const FProcMeshVertex& Vertex : Section->ProcVertexBuffer)
                Colours.Add(Vertex.Color);
        return Colours;
    }

    class FToggleGreenGrid : public IAutomationLatentCommand
    {
    public:
        explicit FToggleGreenGrid(FAutomationTestBase& InTest)
            : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 90)
            {
                Test.AddError(FString::Printf(TEXT("Timed out at stage %d waiting for %s"), Stage, WaitingFor));
                return true;
            }
            const auto Wait = [this](const TCHAR* For) { WaitingFor = For; return false; };
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            if (!Mode || !Mode->GetBall() || !Mode->GetRange() || !World->GetGameViewport())
                return Wait(TEXT("Play to start"));
            const TSharedPtr<SWindow> Window = World->GetGameViewport()->GetWindow();
            if (!Window)
                return Wait(TEXT("the game window"));
            const TSharedPtr<SWidget> Map = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMinimap"));
            if (!Map || Map->GetTickSpaceGeometry().GetLocalSize().X < 1)
                return Wait(TEXT("the minimap"));
            const AGreenGrid* Grid = Mode->GetGreenGrid();
            if (!Test.TestNotNull(TEXT("The game mode keeps a green grid"), Grid))
                return true;
            if (!Grid->HasGrid() || Grid->IsBuilding())
                return Wait(TEXT("the green grid's layout"));
            const TSharedPtr<SWidget> Tool = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapGreenGrid"));
            if (!Test.TestTrue(TEXT("The minimap has a green grid tool"), Tool.IsValid()))
                return true;
            const TSharedPtr<SWidget> HeatMapTool = RenderedPlay::WithTag(Window.ToSharedRef(), TEXT("HoleMapHeatMap"));
            if (!Test.TestTrue(TEXT("The minimap has a heat map tool"), HeatMapTool.IsValid()))
                return true;
            const SHoleMinimap& Minimap = static_cast<const SHoleMinimap&>(*Map);
            auto* Player = CastChecked<AUOpenGolfPlayerController>(World->GetFirstPlayerController());
            AUOpenGolfRange* Range = Mode->GetRange();
            const bool bDrawn = Grid->GetLineMesh()->IsVisible() && Grid->GetGlowMesh()->IsVisible();
            const double CameraToCupCm = Player->PlayerCameraManager
                ? FVector::Dist(Player->PlayerCameraManager->GetCameraLocation(), Range->GetOriginalCup().Position)
                : 0.0;
            switch (Stage)
            {
            case 0:
            {
                Test.TestTrue(TEXT("The grid is on by default"), Mode->IsGreenGridShown() && Grid->IsShown());
                Test.TestTrue(TEXT("The grid is laid out for the hole's cup"),
                    Grid->GetPublishedCup().Equals(Range->GetOriginalCup().Position, 1.0));
                Test.TestTrue(TEXT("The green's slopes give glows edges to run down"), Grid->GetGlowCount() > 0);
                Test.TestTrue(TEXT("The hole map's capture leaves the grid out"),
                    Grid->GetLineMesh()->bHiddenInSceneCapture && Grid->GetGlowMesh()->bHiddenInSceneCapture);
                Test.TestTrue(TEXT("The tee view is beyond the grid's fade, 110 ft from the cup"),
                    CameraToCupCm > GreenGridLook::ShowWithinCm + GreenGridLook::ShowFadeCm);
                Test.TestFalse(TEXT("From the tee the grid is not drawn"), Grid->GetLineMesh()->IsVisible() || Grid->GetGlowMesh()->IsVisible());
                const FVector2D ToolCenter = RenderedPlay::PointOn(*Tool);
                const FVector2D MapTopLeft = RenderedPlay::PointOn(*Map, {0, 0});
                const FVector2D MapBottomRight = RenderedPlay::PointOn(*Map, {1, 1});
                Test.TestTrue(TEXT("The tool sits at the top of the map's left edge"),
                    Map->GetTickSpaceGeometry().IsUnderLocation(ToolCenter) && ToolCenter.X < FMath::Lerp(MapTopLeft.X, MapBottomRight.X, 0.2)
                        && ToolCenter.Y < FMath::Lerp(MapTopLeft.Y, MapBottomRight.Y, 0.15));
                Test.TestTrue(TEXT("The tool takes its own clicks"),
                    RenderedPlay::PathAt(Window.ToSharedRef(), ToolCenter).ContainsWidget(Tool.Get()));
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("GreenGrid-tee.png"));
                const FVector Cup = Range->GetOriginalCup().Position;
                const FVector ToTee = (Range->GetTeeLocation() - Cup).GetSafeNormal2D();
                if (!Test.TestTrue(TEXT("A ball can be placed 100 ft from the cup"), Mode->PlaceBallAt(Cup + ToTee * ApproachCm)))
                    return true;
                ++Stage;
                return false;
            }
            case 1:
            {
                if (!Mode->IsBallAtAddress())
                    return Wait(TEXT("the ball at address 100 ft out"));
                if (CheckAt == 0)
                    CheckAt = GetCurrentRunTime() + SettleSeconds;
                if (GetCurrentRunTime() < CheckAt)
                    return Wait(TEXT("the address camera to settle 100 ft out"));
                if (Minimap.IsHeatMapShown() && !Minimap.GetHeatMap().GetBrush())
                    return Wait(TEXT("the heat map's picture of the green"));
                Test.TestTrue(TEXT("A ball waiting 100 ft out switched the heat map on"), Minimap.IsHeatMapShown());
                Test.TestNotNull(TEXT("The heat map has a picture of the green"), Minimap.GetHeatMap().GetBrush());
                const double BallToCupCm = FVector::Dist2D(Mode->GetBall()->GetActorLocation(), Range->GetOriginalCup().Position);
                Test.TestTrue(TEXT("The ball waits about 100 ft from the cup"), FMath::Abs(BallToCupCm - ApproachCm) < 30.0);
                Test.TestTrue(TEXT("With the ball 100 ft out the grid's lines and glows are drawn"), bDrawn);
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("GreenGrid-100ft.png"));
                const FVector Cup = Range->GetOriginalCup().Position;
                const FVector Back = (Range->GetTeeLocation() - Cup).GetSafeNormal2D().RotateAngleAxis(PuttTurnDeg, FVector::UpVector);
                if (!Test.TestTrue(TEXT("A ball can be placed on the green"), Mode->PlaceBallAt(Cup + Back * PuttCm)))
                    return true;
                CheckAt = 0;
                ++Stage;
                return false;
            }
            case 2:
            {
                if (!Mode->IsBallAtAddress())
                    return Wait(TEXT("the ball at address on the green"));
                const FVector2D ToCup = FVector2D(Range->GetOriginalCup().Position - Mode->GetBall()->GetActorLocation()).GetSafeNormal();
                if (GridTurnDeg(Grid->GetPublishedAxis(), ToCup) > AGreenGrid::RealignDeg)
                    return Wait(TEXT("the grid to turn to the putt"));
                if (CheckAt == 0)
                    CheckAt = GetCurrentRunTime() + SettleSeconds;
                if (GetCurrentRunTime() < CheckAt)
                    return Wait(TEXT("the address camera to settle"));
                Test.TestTrue(TEXT("The putt's view is within 100 ft of the cup"), CameraToCupCm < GreenGridLook::ShowWithinCm);
                Test.TestTrue(TEXT("Within 100 ft the grid's lines and glows are drawn"), bDrawn);
                const TArray<FColor> Colours = LineColours(*Grid);
                Test.TestEqual(TEXT("Every line vertex has a colour"), Colours.Num(), Grid->GetLineVertexCount());
                // Linear values, as the vertex colours are stored: red on the green's low ground, green on its high ground.
                Test.TestTrue(TEXT("The lines are red on low ground and green on high ground"),
                    Colours.ContainsByPredicate([](FColor C) { return C.R > C.G + 40; })
                        && Colours.ContainsByPredicate([](FColor C) { return C.G > C.R + 40; }));
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("GreenGrid-putt.png"));
                Yaw = Player->GetAimYaw();
                Distance = Player->GetAimTargetDistanceCm();
                LinesBefore = Grid->GetPublishedAxis();
                ColoursBefore = Colours;
                PublishesBefore = Grid->GetPublishCount();
                RenderedPlay::Click(Window.ToSharedRef(), RenderedPlay::PointOn(*Tool));
                ++Stage;
                return false;
            }
            case 3:
                Test.TestFalse(TEXT("A click turns the grid off"), Mode->IsGreenGridShown() || Grid->IsShown());
                Test.TestFalse(TEXT("A hidden grid draws nothing"), Grid->GetLineMesh()->IsVisible() || Grid->GetGlowMesh()->IsVisible());
                Test.TestEqual(TEXT("The click leaves the aim direction"), Player->GetAimYaw(), Yaw);
                Test.TestEqual(TEXT("The click leaves the aim target"), Player->GetAimTargetDistanceCm(), Distance);
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("GreenGrid-off.png"));
                RenderedPlay::Click(Window.ToSharedRef(), RenderedPlay::PointOn(*Tool));
                RenderedPlay::Click(Window.ToSharedRef(), RenderedPlay::PointOn(*HeatMapTool));
                ++Stage;
                return false;
            case 4:
            {
                Test.TestTrue(TEXT("A second click turns it on again"), Mode->IsGreenGridShown() && Grid->IsShown() && bDrawn);
                Test.TestFalse(TEXT("A click on its tool turns the heat map off"), Minimap.IsHeatMapShown());
                const FVector Cup = Range->GetOriginalCup().Position;
                const FVector Back = (Range->GetTeeLocation() - Cup).GetSafeNormal2D().RotateAngleAxis(PuttTurnDeg, FVector::UpVector);
                if (!Test.TestTrue(TEXT("A ball can be placed across the cup"), Mode->PlaceBallAt(Cup - Back * AcrossCm)))
                    return true;
                CheckAt = 0;
                ++Stage;
                return false;
            }
            case 5:
            {
                if (!Mode->IsBallAtAddress())
                    return Wait(TEXT("the ball at address across the cup"));
                if (CheckAt == 0)
                    CheckAt = GetCurrentRunTime() + SettleSeconds;
                if (GetCurrentRunTime() < CheckAt)
                    return Wait(TEXT("the address camera to settle across the cup"));
                Test.TestTrue(TEXT("Across the cup the lines keep their direction"), Grid->GetPublishedAxis().Equals(LinesBefore, 1e-9));
                Test.TestTrue(TEXT("Across the cup the grid keeps its layout"), Grid->GetPublishCount() == PublishesBefore && !Grid->IsBuilding());
                Test.TestTrue(TEXT("Across the cup the lines keep their colours"), LineColours(*Grid) == ColoursBefore);
                Test.TestTrue(TEXT("Across the cup the grid is drawn"), bDrawn);
                Test.TestFalse(TEXT("A new lie within 150 yd leaves the heat map off, as the player set it"), Minimap.IsHeatMapShown());
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("GreenGrid-putt-across.png"));
                RenderedPlay::Click(Window.ToSharedRef(), RenderedPlay::PointOn(*HeatMapTool));
                Test.TestTrue(TEXT("Its tool turns the heat map on again"), Minimap.IsHeatMapShown());
                // Turn the view round, as looking back down the green from the ball.
                if (!Test.TestTrue(TEXT("The aim can turn round"), Player->SetAimYaw(Player->GetAimYaw() + 180.f)))
                    return true;
                CheckAt = GetCurrentRunTime() + SettleSeconds;
                ++Stage;
                return false;
            }
            case 6:
                if (GetCurrentRunTime() < CheckAt)
                    return Wait(TEXT("the address camera to turn round"));
                Test.TestTrue(TEXT("Turning the view round keeps the layout"), Grid->GetPublishCount() == PublishesBefore && !Grid->IsBuilding());
                Test.TestTrue(TEXT("Turning the view round keeps the colours: they are the green's heights"),
                    LineColours(*Grid) == ColoursBefore);
                Test.TestTrue(TEXT("Turned round, the grid is drawn"), bDrawn);
                RenderedPlay::SaveWindowPng(Test, Window.ToSharedRef(), TEXT("GreenGrid-turned.png"));
                ++Stage;
                return false;
            case 7:
            {
                // A target drill moves the cup out onto the range, as UTargetDrill does.
                const FVector Tee = Range->GetTeeLocation();
                const FVector Line = (Range->GetOriginalCup().Position - Tee).GetSafeNormal2D();
                FVector Ground = FVector::ZeroVector, Normal = FVector::UpVector;
                if (!Test.TestTrue(TEXT("The range has ground for a drill target"),
                        Range->Terrain && Range->Terrain->GroundAt(Tee + Line * TargetFromTeeCm, Ground, Normal, AUOpenGolfBall::ContactChannel)))
                    return true;
                Range->GetCup()->PlaceOnSurface({Ground, Normal}, Range->GetFlagstick());
                CheckAt = GetCurrentRunTime() + 0.5;
                ++Stage;
                return false;
            }
            case 8:
                if (GetCurrentRunTime() < CheckAt)
                    return Wait(TEXT("a few grid updates with the target out on the range"));
                Test.TestTrue(TEXT("A drill target leaves the grid on the hole's green"),
                    Grid->GetPublishedCup().Equals(Range->GetOriginalCup().Position, 1.0) && bDrawn);
                Range->GetCup()->PlaceOnSurface(Range->GetOriginalCup(), Range->GetFlagstick());
                return true;
            default:
                return true;
            }
        }

    private:
        FAutomationTestBase& Test;
        int32 Stage = 0;
        float Yaw = 0;
        double Distance = 0, CheckAt = 0;
        /** The lines' direction, colours and layouts published from the first putt, before the ball crossed the cup. */
        FVector2D LinesBefore = FVector2D::ZeroVector;
        TArray<FColor> ColoursBefore;
        uint32 PublishesBefore = 0;
        const TCHAR* WaitingFor = TEXT("Play to start");
    };
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGreenGridPlayTest, "UOpenGolf.GreenGrid.Play",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FGreenGridPlayTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<RenderedPlay::FStartInWindow>());
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FToggleGreenGrid>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
