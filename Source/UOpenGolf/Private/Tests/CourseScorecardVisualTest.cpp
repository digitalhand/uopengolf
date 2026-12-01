// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Tests/RenderedPlay.h"
#include "UI/Common/ChoiceChips.h"
#include "UI/Menu/CourseScorecard.h"
#include "UI/Common/HudStyle.h"
#include "Slate/WidgetRenderer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseScorecardVisualTest, "UOpenGolf.Visual.CourseScorecard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCourseScorecardVisualTest::RunTest(const FString&)
{
    using namespace OpenGolfPlay;
    FCourseCard Round;
    Round.Start({TEXT("Alexandra Morrison"), TEXT("Benjamin Chen-Williams"), TEXT("Christopher Fernandes"), TEXT("Dominique Anderson")});
    TMap<int32, int32> Pars;
    for (int32 N = 1; N <= 18; ++N)
    {
        Pars.Add(N, 4);
        Round.StartHole(N, 4, FVector::ZeroVector);
        for (int32 I = 0; I < 4; ++I)
        {
            auto& Hole = Round.Players[I].Holes[N];
            Hole.Score.Strokes = 3 + (N + I) % 4;
            Hole.Score.Putts = 1 + (N * I) % 3;
            Hole.Score.bHoled = true;
            Hole.DriveYards = 200 + I * N;
            Hole.bDriveAttempt = true;
            Hole.bFairway = N % 3 != 0;
            Hole.MadePuttFeet = 5 + N + I;
        }
    }
    const TCHAR* const ViewNames[] = {TEXT("Card"), TEXT("Stats"), TEXT("Rankings")};
    const auto Original = GolfSettings::Get();
    FWidgetRenderer* Renderer = new FWidgetRenderer(true);
    for (FIntPoint Size : {FIntPoint(800, 600), FIntPoint(1920, 1080)})
    {
        auto Prefs = Original;
        Prefs.TextPercent = Size.X == 800 ? 150 : 100;
        GolfSettings::Commit(Prefs, nullptr);
        FScorecardPresentation Info;
        Info.Course = TEXT("Hunter Ranch");
        Info.Replay = FSimpleDelegate::CreateLambda([] {});
        Info.Courses = FSimpleDelegate::CreateLambda([] {});
        auto Card = SNew(SCourseScorecard, Round, Pars, 18, true).Presentation(Info);
        // The card fills the window, as it fills the game's viewport.
        auto Frame = SNew(SBorder).Padding(16).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(HudStyle::LaunchTileColor())
            [SNew(SBox).WidthOverride(static_cast<float>(Size.X - 32)).HeightOverride(static_cast<float>(Size.Y - 32))[Card]];
        // A first draw lays the card out for this window (wide, or narrow with one nine at a time).
        Renderer->DrawWidget(Frame, FVector2D(Size));
        const bool bNarrow = Size.X == 800;
        TOptional<float> CardHeight;
        for (int32 View = 0; View < static_cast<int32>(UE_ARRAY_COUNT(ViewNames)); ++View)
        {
            if (View > 0)
            {
                // The views are tabs: pick each one as a player would.
                const auto Tab = StaticCastSharedPtr<SButton>(RenderedPlay::WithTag(Card, SChoiceChips::ChipName(SCourseScorecard::TabTag, View)));
                if (!TestTrue(FString::Printf(TEXT("The %s tab is offered after the last hole"), ViewNames[View]), Tab.IsValid()))
                    break;
                Tab->SimulateClick();
                TestEqual(TEXT("The tab shows its view"), static_cast<int32>(Card->GetView()), View);
            }
            UTextureRenderTarget2D* Target = Renderer->DrawWidget(Frame, FVector2D(Size));
            // Every tab keeps the panel's height.
            Card->SlatePrepass(1.0f);
            const float Height = Card->GetDesiredSize().Y;
            if (!CardHeight)
                CardHeight = Height;
            TestEqual(FString::Printf(TEXT("%s keeps the panel's height at %d px"), ViewNames[View], Size.X), Height, *CardHeight, 0.5f);
            TestFalse(TEXT("No round settings on the card"), RenderedPlay::HasText(Card, TEXT("Round settings")));
            TestFalse(TEXT("No Next hole"), RenderedPlay::HasText(Card, TEXT("Next hole")));
            if (View == 0)
            {
                // Each nine's total and the round's, even where only one nine's holes fit.
                TestTrue(TEXT("OUT"), RenderedPlay::HasText(Card, TEXT("OUT")));
                TestTrue(TEXT("IN"), RenderedPlay::HasText(Card, TEXT("IN")));
                TestTrue(TEXT("Total"), RenderedPlay::HasText(Card, TEXT("Total")));
                TestEqual(TEXT("A narrow window shows one nine"), RenderedPlay::HasText(Card, TEXT("1")) && RenderedPlay::HasText(Card, TEXT("18")), !bNarrow);
            }
            if (View > 0)
            {
                // Player stats and Round rankings give the figures only, not the hole each came from.
                TestTrue(FString::Printf(TEXT("%s shows the longest drive"), ViewNames[View]), RenderedPlay::HasText(Card, TEXT(" yd"), true));
                TestFalse(FString::Printf(TEXT("%s names no holes"), ViewNames[View]), RenderedPlay::HasText(Card, TEXT("hole "), true));
            }
            if (View == 1)
            {
                for (const FPlayerCard& Player : Round.Players)
                    TestTrue(FString::Printf(TEXT("Player stats has a column for %s"), *Player.Name), RenderedPlay::HasText(Card, Player.Name));
                TestTrue(TEXT("A row per stat"), RenderedPlay::HasText(Card, TEXT("Score")) && RenderedPlay::HasText(Card, TEXT("Longest drive")) &&
                    RenderedPlay::HasText(Card, TEXT("Putts")));
            }
            TArray<FColor> Pixels;
            if (TestTrue(TEXT("Read the scorecard pixels"), Target && Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels)))
                RenderedPlay::SavePng(*this, Size, Pixels, FString::Printf(TEXT("Scorecard/%s-%d.png"), ViewNames[View], Size.X));
        }
    }
    // Mid-round the card offers Player stats; Round rankings waits for the last hole.
    const auto MidRound = SNew(SCourseScorecard, Round, Pars, 9, false);
    TestTrue(TEXT("Player stats mid-round"), RenderedPlay::WithTag(MidRound, SChoiceChips::ChipName(SCourseScorecard::TabTag, 1)).IsValid());
    TestFalse(TEXT("No rankings mid-round"), RenderedPlay::WithTag(MidRound, SChoiceChips::ChipName(SCourseScorecard::TabTag, 2)).IsValid());
    BeginCleanup(Renderer);
    GolfSettings::Commit(Original, nullptr);
    return true;
}
#endif
