// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Play/OpenGolfScorecard.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenGolfScorecardTest, "UOpenGolf.Course.Play.Scorecard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOpenGolfScorecardTest::RunTest(const FString&)
{
    using namespace OpenGolfPlay;
    FCourseCard Card;
    Card.Start({TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D")});
    const FVector Tee(0), Cup(10000, 0, 0);
    Card.StartHole(12, 4, Tee);
    for (int32 I = 0; I < 4; ++I)
    {
        TestEqual(TEXT("Everyone tees first"), Card.NextPlayer(12, Cup), I);
        Card.Active = I;
        auto& Hole = Card.Players[I].Holes[12];
        Hole.Score.RecordStroke(false, false);
        Card.RecordLie(12, Tee, Cup - FVector((I + 1) * 100, 0, 0), Cup,
            I == 0 ? EOpenFairwaySurface::Green : EOpenFairwaySurface::Fairway, false, false, false, true);
    }
    // A is on the green; B, C and D are short of it. The balls off the green play first, the farthest each time.
    for (const int32 I : {3, 2, 1})
    {
        TestEqual(TEXT("Off the green plays before the green, farthest first"), Card.NextPlayer(12, Cup), I);
        Card.Active = I;
        auto& Hole = Card.Players[I].Holes[12];
        Hole.Score.RecordStroke(false, false);
        Card.RecordLie(12, Hole.Lie, Cup - FVector(I * 100, 0, 0), Cup, EOpenFairwaySurface::Green, false, false, false, true);
    }
    TestEqual(TEXT("All on green plays away"), Card.NextPlayer(12, Cup), 3);
    for (int32 I = 0; I < 4; ++I)
    {
        Card.Active = I;
        auto& Hole = Card.Players[I].Holes[12];
        Hole.Score.RecordStroke(true, true);
        Card.RecordLie(12, Hole.Lie, Cup, Cup, EOpenFairwaySurface::Green, true, true, false, true);
        const auto Stats = FCourseCard::Figures(Card.Players[I]);
        TestEqual(TEXT("Physical putt"), Stats.Putts, 1);
        TestEqual(TEXT("Fairways use the resting tee shot"), Stats.Fairways, I ? 1 : 0);
        TestTrue(TEXT("Average drive uses measured distance"), Stats.AverageDrive() == Stats.LongDrive);
        TestTrue(TEXT("The made putt is measured"), Stats.LongPutt.IsSet());
    }
    TestEqual(TEXT("Hole complete"), Card.NextPlayer(12, Cup), INDEX_NONE);

    // Two golfers: one reaches the green from the tee and waits while the other, though nearer the cup, plays on.
    FCourseCard Pair;
    Pair.Start({TEXT("A"), TEXT("B")});
    Pair.StartHole(3, 4, Tee);
    const auto Play = [&Pair, Cup](int32 Seat, FVector End, EOpenFairwaySurface Surface, bool bFromGreen, bool bPenalty)
    {
        Pair.Active = Seat;
        FScoredHole& Hole = Pair.Players[Seat].Holes[3];
        const FVector Start = Hole.Lie;
        Hole.Score.RecordStroke(bFromGreen, false);
        Pair.RecordLie(3, Start, End, Cup, Surface, bFromGreen, false, bPenalty, true);
    };
    Play(0, Cup - FVector(1500, 0, 0), EOpenFairwaySurface::Green, false, false);
    Play(1, Cup - FVector(800, 0, 0), EOpenFairwaySurface::Rough, false, false);
    TestEqual(TEXT("A ball off the green plays before a farther ball on it"), Pair.NextPlayer(3, Cup), 1);
    Play(1, Cup - FVector(300, 0, 0), EOpenFairwaySurface::Fringe, false, false);
    TestEqual(TEXT("The fringe is off the green: the same golfer plays again"), Pair.NextPlayer(3, Cup), 1);
    Play(1, Cup - FVector(200, 0, 0), EOpenFairwaySurface::Green, false, false);
    TestEqual(TEXT("Both on the green: the farther ball putts"), Pair.NextPlayer(3, Cup), 0);
    Play(0, Cup + FVector(0, 2000, 0), EOpenFairwaySurface::Rough, true, true);
    TestEqual(TEXT("A penalty from the green replays from it: still the farther putt"), Pair.NextPlayer(3, Cup), 0);
    TestTrue(TEXT("The penalty puts the ball back where it was putted from"), Pair.Players[0].Holes[3].Lie.Equals(Cup - FVector(1500, 0, 0)));

    // A hole the card was never given: nobody is up, and a shot there is not recorded on another hole.
    TestNull(TEXT("A hole that was not started is not on the card"), Pair.FindActiveHole(4));
    TestEqual(TEXT("Nobody plays a hole that was not started"), Pair.NextPlayer(4, Cup), INDEX_NONE);
    const FVector LieBefore = Pair.FindActiveHole(3)->Lie;
    Pair.RecordLie(4, Tee, Cup, Cup, EOpenFairwaySurface::Green, false, false, false, true);
    TestNull(TEXT("Recording a lie does not start the hole"), Pair.FindActiveHole(4));
    TestTrue(TEXT("The other holes keep their lies"), Pair.FindActiveHole(3)->Lie.Equals(LieBefore));

    // Scorecard marks: a circle for a birdie, two for an eagle or better; a square for a bogey, two for a double bogey or worse.
    TestEqual(TEXT("Albatross"), ScoreMark(2, 5), EScoreMark::DoubleCircle);
    TestEqual(TEXT("Eagle"), ScoreMark(2, 4), EScoreMark::DoubleCircle);
    TestEqual(TEXT("Birdie"), ScoreMark(3, 4), EScoreMark::Circle);
    TestEqual(TEXT("Par"), ScoreMark(4, 4), EScoreMark::None);
    TestEqual(TEXT("Bogey"), ScoreMark(5, 4), EScoreMark::Square);
    TestEqual(TEXT("Double bogey"), ScoreMark(6, 4), EScoreMark::DoubleSquare);
    TestEqual(TEXT("Triple bogey"), ScoreMark(7, 4), EScoreMark::DoubleSquare);
    return true;
}
#endif
