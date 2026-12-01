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
#include "Widgets/Layout/SScrollBox.h"

namespace CourseScorecardVisualTestDetail
{
    struct FWindowCase
    {
        int32 Golfers;
        FIntPoint Size;
        int32 TextPercent;
        /** The card shows one nine at a time. */
        bool bNarrow;
        /** The holes (and the Stats columns) scroll sideways, so the tables are wider than the panel. */
        bool bSideways;
    };
    /**
     * Four golfers on a small window with large text and on a full HD window; two golfers, the usual group, on a short
     * window that the card just fits.
     */
    const FWindowCase Cases[] = {
        {4, FIntPoint(800, 600), 150, true, true}, {4, FIntPoint(1920, 1080), 100, false, false}, {2, FIntPoint(1280, 600), 100, true, false}};
    const TCHAR* const ViewNames[] = {TEXT("Card"), TEXT("Stats"), TEXT("Rankings")};
    /** Stats' column headings, left to right. */
    const TCHAR* const StatHeadings[] = {TEXT("Longest drive"), TEXT("Average drive"), TEXT("Fairways hit"), TEXT("Longest made putt"), TEXT("Putts")};

    /** How far the scorecard's view scrolls down: 0 when it fits, negative when the view's scroll box is missing. */
    float BodyOverflow(const TSharedRef<SWidget>& Card)
    {
        const TSharedPtr<SScrollBox> Body = StaticCastSharedPtr<SScrollBox>(RenderedPlay::WithTag(Card, SCourseScorecard::BodyTag));
        return Body ? Body->GetScrollOffsetOfEnd() : -1.f;
    }

    /** The desired width of the view's table (the card's board or the Stats table); negative when there is none. */
    float TableWidth(const TSharedRef<SWidget>& Card)
    {
        const TSharedPtr<SWidget> Table = RenderedPlay::WithTag(Card, SCourseScorecard::TableTag);
        return Table ? static_cast<float>(Table->GetDesiredSize().X) : -1.f;
    }
} // namespace CourseScorecardVisualTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseScorecardVisualTest, "UOpenGolf.Visual.CourseScorecard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCourseScorecardVisualTest::RunTest(const FString&)
{
    using namespace OpenGolfPlay;
    using namespace CourseScorecardVisualTestDetail;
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
    const auto Original = GolfSettings::Get();
    FWidgetRenderer* Renderer = new FWidgetRenderer(true);
    for (const FWindowCase& Case : Cases)
    {
        const FIntPoint Size = Case.Size;
        const FString Window = FString::Printf(TEXT("%dx%d with %d golfers"), Size.X, Size.Y, Case.Golfers);
        FCourseCard Group = Round;
        Group.Players.SetNum(Case.Golfers);
        auto Prefs = Original;
        Prefs.TextPercent = Case.TextPercent;
        GolfSettings::Commit(Prefs, nullptr);
        FScorecardPresentation Info;
        Info.Course = TEXT("Hunter Ranch");
        Info.Replay = FSimpleDelegate::CreateLambda([] {});
        Info.Courses = FSimpleDelegate::CreateLambda([] {});
        auto Card = SNew(SCourseScorecard, Group, Pars, 18, true).Presentation(Info);
        // The card fills the window, as it fills the game's viewport.
        auto Frame = SNew(SBorder).Padding(16).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).BorderBackgroundColor(HudStyle::LaunchTileColor())
            [SNew(SBox).WidthOverride(static_cast<float>(Size.X - 32)).HeightOverride(static_cast<float>(Size.Y - 32))[Card]];
        // A first draw lays the card out for this window (wide, or narrow with one nine at a time).
        Renderer->DrawWidget(Frame, FVector2D(Size));
        TOptional<float> CardHeight, CardOverflow, CardWidth;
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
            TestEqual(FString::Printf(TEXT("%s keeps the panel's height at %s"), ViewNames[View], *Window), Height, *CardHeight, 0.5f);
            const float Overflow = BodyOverflow(Card);
            TestTrue(TEXT("The view sits in the body's scroll box"), Overflow >= 0.f);
            TestFalse(TEXT("No round settings on the card"), RenderedPlay::HasText(Card, TEXT("Round settings")));
            TestFalse(TEXT("No Next hole"), RenderedPlay::HasText(Card, TEXT("Next hole")));
            TestTrue(TEXT("The second tab is Stats"), RenderedPlay::HasText(Card, TEXT("Stats")));
            TestFalse(TEXT("No Player stats tab"), RenderedPlay::HasText(Card, TEXT("Player stats")));
            if (View == 0)
            {
                CardOverflow = Overflow;
                CardWidth = TableWidth(Card);
                // Each nine's total and the round's, even where only one nine's holes fit.
                TestTrue(TEXT("OUT"), RenderedPlay::HasText(Card, TEXT("OUT")));
                TestTrue(TEXT("IN"), RenderedPlay::HasText(Card, TEXT("IN")));
                TestTrue(TEXT("Total"), RenderedPlay::HasText(Card, TEXT("Total")));
                TestEqual(TEXT("A narrow window shows one nine"), RenderedPlay::HasText(Card, TEXT("1")) && RenderedPlay::HasText(Card, TEXT("18")), !Case.bNarrow);
            }
            if (View > 0)
            {
                // Stats and Round rankings give the figures only, not the hole each came from.
                TestTrue(FString::Printf(TEXT("%s shows the longest drive"), ViewNames[View]), RenderedPlay::HasText(Card, TEXT(" yd"), true));
                TestFalse(FString::Printf(TEXT("%s names no holes"), ViewNames[View]), RenderedPlay::HasText(Card, TEXT("hole "), true));
            }
            if (View == 1)
            {
                // Laid out as the card: a row per golfer, a column per figure, and no score (the card's Total gives it).
                for (const FPlayerCard& Player : Group.Players)
                    TestTrue(FString::Printf(TEXT("Stats has a row for %s"), *Player.Name), RenderedPlay::HasText(Card, Player.Name));
                for (const TCHAR* const Heading : StatHeadings)
                    TestTrue(FString::Printf(TEXT("Stats has a %s column"), Heading), RenderedPlay::HasText(Card, Heading));
                TestFalse(TEXT("Stats has no Score row"), RenderedPlay::HasText(Card, TEXT("Score")));
                // Wherever the card fits, Stats fits too: no vertical scroll bar.
                if (CardOverflow && *CardOverflow < 0.5f)
                    TestTrue(FString::Printf(TEXT("Stats fits without scrolling at %s"), *Window), Overflow < 0.5f);
                // The table spans the card's width, with the same name column.
                if (!Case.bSideways && CardWidth)
                    TestEqual(FString::Printf(TEXT("Stats is as wide as the card at %s"), *Window), TableWidth(Card), *CardWidth, 1.0f);
            }
            TArray<FColor> Pixels;
            if (TestTrue(TEXT("Read the scorecard pixels"), Target && Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels)))
                RenderedPlay::SavePng(*this, Size, Pixels, FString::Printf(TEXT("Scorecard/%s-%d.png"), ViewNames[View], Size.X));
        }
    }
    // Mid-round the card offers Stats; Round rankings waits for the last hole.
    const auto MidRound = SNew(SCourseScorecard, Round, Pars, 9, false);
    TestTrue(TEXT("Stats mid-round"), RenderedPlay::WithTag(MidRound, SChoiceChips::ChipName(SCourseScorecard::TabTag, 1)).IsValid());
    TestFalse(TEXT("No rankings mid-round"), RenderedPlay::WithTag(MidRound, SChoiceChips::ChipName(SCourseScorecard::TabTag, 2)).IsValid());
    BeginCleanup(Renderer);
    GolfSettings::Commit(Original, nullptr);
    return true;
}
#endif
