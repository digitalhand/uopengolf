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
    TestEqual(TEXT("First green has priority"), Card.NextPlayer(12, Cup), 0);
    for (int32 I = 1; I < 4; ++I)
    {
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
