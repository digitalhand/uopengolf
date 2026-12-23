// SPDX-License-Identifier: MIT
// A course round's progress without a world (FCourseRound): the holes in the setup's order and their numbers, pars and
// lengths, the group's card and whose score a finished hole keeps, and Training's single practice hole.
#if WITH_DEV_AUTOMATION_TESTS

#include "Course/RoundConditions.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "Play/CourseRound.h"
#include "UOpenGolfRange.h"

namespace CourseRoundTestDetail
{
    FGolfCourseHole Hole(int32 Par, int32 DisplayNumber, int32 BlackYards, int32 BlueYards)
    {
        FGolfCourseHole Result;
        Result.Par = Par;
        Result.DisplayNumber = DisplayNumber;
        Result.CupCm = FVector(BlackYards * 90.0, 0, 0);
        FGolfCourseTee Black;
        Black.SetName = TEXT("Black");
        Black.PublishedYards = BlackYards;
        FGolfCourseTee Blue;
        Blue.SetName = TEXT("Blue");
        Blue.PublishedYards = BlueYards;
        Blue.PositionCm = FVector(0, 500, 0);
        Result.Tees = {Black, Blue};
        return Result;
    }

    /** Holes 10, 11 and 12 of a back nine: par 3, 4 and 5. */
    UGolfCourseDefinition* BackNine()
    {
        auto* Course = NewObject<UGolfCourseDefinition>();
        Course->Par = 12;
        Course->LengthM = 900;
        Course->Layout = {Hole(3, 10, 180, 160), Hole(4, 11, 400, 380), Hole(5, 12, 540, 510)};
        return Course;
    }

    OpenGolfPlay::FOpenGolfRoundSetup Setup(TArray<FString> Names, int32 TeeIndex = 0)
    {
        OpenGolfPlay::FOpenGolfRoundSetup Result;
        Result.Holes = {1, 2, 3};
        Result.TeeIndex = TeeIndex;
        for (FString& Name : Names)
        {
            OpenGolfPlay::FOpenGolfRoundPlayer Player;
            Player.Name = MoveTemp(Name);
            Result.Players.Add(MoveTemp(Player));
        }
        return Result;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseRoundTest, "UOpenGolf.Course.Play.CourseRound",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCourseRoundTest::RunTest(const FString& Parameters)
{
    using namespace CourseRoundTestDetail;

    // Training: no course and one practice hole, the range's.
    FCourseRound Training;
    Training.Reset();
    TestNull(TEXT("Training has no course"), Training.GetCourse());
    TestEqual(TEXT("Training plays hole 1"), Training.GetHoleNumber(), 1);
    TestEqual(TEXT("...at the range's par"), Training.GetPar(), AUOpenGolfRange::Par);
    TestEqual(TEXT("...and the range's length"), Training.GetHoleLengthM(), AUOpenGolfRange::HoleDistanceM);
    TestTrue(TEXT("...with nobody on the card"), Training.GetCard().Players.IsEmpty());
    Training.ActiveHole().Strokes = 2;
    TestEqual(TEXT("Its score is the practice hole's"), Training.ActiveHole().Strokes, 2);
    TestFalse(TEXT("A single hole is not done before it is holed"), Training.IsComplete());
    Training.ActiveHole().bHoled = true;
    TestTrue(TEXT("Holed, it is to be finished"), Training.IsHoleToFinish());
    Training.FinishHole();
    TestTrue(TEXT("Finished, the single hole completes the round"), Training.IsComplete());
    TestEqual(TEXT("...with the practice hole's score"), Training.GetCompletedHoles().Num() == 1 ? Training.GetCompletedHoles()[0].Strokes : -1, 2);
    TestFalse(TEXT("There is no hole after it"), Training.AdvanceHole());

    // A round of the back nine from the second tees, alone and unnamed.
    UGolfCourseDefinition* Course = BackNine();
    FCourseRound Round;
    Round.Start(*Course, Setup({}, 1), FString());
    TestTrue(TEXT("The round plays the course"), Round.GetCourse() == Course);
    TestEqual(TEXT("A golfer is added when the setup has none"), Round.GetCard().Players.Num(), 1);
    TestEqual(TEXT("...named Guest without a name"), Round.GetSetup().Players.Num() == 1 ? Round.GetSetup().Players[0].Name : FString(), FString(TEXT("Guest")));
    TestFalse(TEXT("One golfer is not a group"), Round.IsGroup());
    TestEqual(TEXT("The setup's tees"), Round.GetTeeIndex(), 1);
    TestTrue(TEXT("...are the second set"), Round.GetTeeSet() == FName(TEXT("Blue")));
    TestEqual(TEXT("The first hole's scorecard number"), Round.GetHoleNumber(), 10);
    TestEqual(TEXT("...is the round's first"), Round.GetFirstHoleNumber(), 10);
    TestEqual(TEXT("...its par"), Round.GetPar(), 3);
    TestEqual(TEXT("...its length from the round's tees"), Round.GetHoleLengthM(), 160 * RoundConditions::MetersPerYard);
    TestNotNull(TEXT("The first hole is on the card"), Round.GetCard().FindActiveHole(10));
    TestTrue(TEXT("The hole after it is the second"), Round.GetNextHole() == &Course->Layout[1]);

    // Through the holes.
    const int32 Revision = Round.GetCardRevision();
    Round.MarkCardChanged();
    TestTrue(TEXT("A change to the card is counted"), Round.GetCardRevision() > Revision);
    TestFalse(TEXT("A hole in play is not to be finished"), Round.IsHoleToFinish());
    Round.ActiveHole().Strokes = 3;
    Round.ActiveHole().bHoled = true;
    TestTrue(TEXT("Holed out, it is"), Round.IsHoleToFinish());
    Round.FinishHole();
    TestFalse(TEXT("...once"), Round.IsHoleToFinish());
    TestFalse(TEXT("The round goes on"), Round.IsComplete());
    TestTrue(TEXT("The finished hole's number is kept"), Round.GetCompletedHoleNumbers() == TArray<int32>{10});
    TestTrue(TEXT("The round moves on"), Round.AdvanceHole());
    TestEqual(TEXT("...to hole 11"), Round.GetHoleNumber(), 11);
    TestEqual(TEXT("...at its par"), Round.GetPar(), 4);
    Round.StartHole(FVector(1, 2, 3));
    TestEqual(TEXT("A started hole is on the card with its tee"), Round.GetCard().FindActiveHole(11) ? Round.GetCard().FindActiveHole(11)->Lie : FVector::ZeroVector, FVector(1, 2, 3));
    for (int32 Index = 0; Index < 2; ++Index)
    {
        Round.ActiveHole().bHoled = true;
        Round.FinishHole();
        if (Index == 0)
            TestTrue(TEXT("...and to hole 12"), Round.AdvanceHole() && Round.GetHoleNumber() == 12);
    }
    TestNull(TEXT("There is no hole after the last"), Round.GetNextHole());
    TestFalse(TEXT("...and the round does not move past it"), Round.AdvanceHole());
    TestTrue(TEXT("Every hole finished completes the round"), Round.IsComplete());
    TestTrue(TEXT("...with each hole's number in order"), Round.GetCompletedHoleNumbers() == TArray<int32>({10, 11, 12}));

    // A group plays the holes the caller orders; a finished hole keeps the first golfer's score.
    FCourseRound Group;
    Group.Start(*Course, Setup({TEXT("Ana"), TEXT("Ben")}), TEXT("Signed in"), {2, 0});
    TestTrue(TEXT("Two golfers are a group"), Group.IsGroup());
    TestEqual(TEXT("...named as the setup names them"), Group.GetSetup().Players.Num(), 2);
    TestEqual(TEXT("The order given starts at hole 12"), Group.GetHoleNumber(), 12);
    TestEqual(TEXT("...and the round's first hole is 12"), Group.GetFirstHoleNumber(), 12);
    TestEqual(TEXT("The first tees by default"), Group.GetHoleLengthM(), 540 * RoundConditions::MetersPerYard);
    Group.GetCard().Players[0].Holes.FindOrAdd(12).Score.Strokes = 6;
    Group.GetCard().Active = 1;
    TestEqual(TEXT("The active golfer's score is the second's"), Group.GetActiveGolfer() ? Group.GetActiveGolfer()->Name : FString(), FString(TEXT("Ben")));
    Group.ActiveHole().Strokes = 4;
    Group.ActiveHole().bHoled = true;
    Group.FinishHole();
    TestEqual(TEXT("A finished hole keeps the first golfer's score"), Group.GetCompletedHoles().Num() == 1 ? Group.GetCompletedHoles()[0].Strokes : -1, 6);
    TestTrue(TEXT("The order given goes on to hole 10"), Group.AdvanceHole() && Group.GetHoleNumber() == 10);

    // The Gimmie, and a new round of the same course.
    Group.SetGimmie(3);
    TestEqual(TEXT("The setup takes the Gimmie"), Group.GetSetup().AppliedGimmieFeet(), Group.GetSetup().WithGimmie(3).AppliedGimmieFeet());
    const int32 Before = Group.GetCardRevision();
    Group.Reset();
    TestNull(TEXT("A reset leaves no course"), Group.GetCourse());
    TestTrue(TEXT("...no completed holes"), Group.GetCompletedHoles().IsEmpty() && Group.GetCompletedHoleNumbers().IsEmpty());
    TestTrue(TEXT("...and an empty card"), Group.GetCard().Players.IsEmpty());
    TestEqual(TEXT("...while the card's changes are still counted from before"), Group.GetCardRevision(), Before);
    return true;
}

#endif
