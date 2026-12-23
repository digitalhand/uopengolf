// SPDX-License-Identifier: MIT
#include "Play/CourseRound.h"

#include "Course/RoundConditions.h"
#include "GolfCourseDefinition.h"
#include "UOpenGolfRange.h"

namespace CourseRoundDetail
{
    /** A golfer without a name: a round started signed out and without the Club House. */
    const TCHAR* const UnnamedGolfer = TEXT("Guest");
}

void FCourseRound::Reset(const UGolfCourseDefinition* InCourse)
{
    Course = InCourse;
    Setup = {};
    Card = {};
    HoleOrder.Reset();
    OrderPosition = 0;
    HoleIndex = 0;
    TeeIndex = 0;
    TeeSet = NAME_None;
    CompletedHoles.Reset();
    CompletedHoleNumbers.Reset();
}

void FCourseRound::Start(const UGolfCourseDefinition& InCourse, const OpenGolfPlay::FOpenGolfRoundSetup& InSetup, const FString& GolferName,
    TArray<int32> Order)
{
    Reset(&InCourse);
    Setup = InSetup;
    if (Setup.Players.IsEmpty())
    {
        OpenGolfPlay::FOpenGolfRoundPlayer Golfer;
        Golfer.Name = GolferName.IsEmpty() ? FString(CourseRoundDetail::UnnamedGolfer) : GolferName;
        Golfer.bAccount = true;
        Setup.Players.Add(MoveTemp(Golfer));
    }
    // The card's seats follow the group's, so Card.Active is also the golfer's index in Setup.Players.
    Card.Start(Setup.PlayerNames());
    TeeIndex = Setup.TeeIndex;
    TeeSet = RoundConditions::TeeSetName(InCourse, TeeIndex);
    HoleOrder = Order.IsEmpty() ? RoundConditions::HoleOrder(Setup, InCourse) : MoveTemp(Order);
    HoleIndex = HoleOrder.IsEmpty() ? 0 : HoleOrder[0];
    Card.StartHole(GetHoleNumber(), GetPar(), FVector::ZeroVector);
}

void FCourseRound::SetGimmie(int32 Feet)
{
    Setup = Setup.WithGimmie(Feet);
}

int32 FCourseRound::GetHoleNumber() const
{
    return Course ? Course->ScorecardNumber(HoleIndex) : HoleIndex + 1;
}

int32 FCourseRound::GetFirstHoleNumber() const
{
    const int32 First = HoleOrder.IsEmpty() ? 0 : HoleOrder[0];
    return Course ? Course->ScorecardNumber(First) : First + 1;
}

int32 FCourseRound::GetPar() const
{
    if (const FGolfCourseHole* Hole = GetHole())
        return Hole->Par;
    return Course ? Course->Par : AUOpenGolfRange::Par;
}

float FCourseRound::GetHoleLengthM() const
{
    if (const FGolfCourseHole* Hole = GetHole())
        if (const FGolfCourseTee* Tee = Hole->FindTee(TeeSet))
            return Tee->PublishedYards * RoundConditions::MetersPerYard;
    return Course ? Course->LengthM : AUOpenGolfRange::HoleDistanceM;
}

const FGolfCourseHole* FCourseRound::GetHole() const
{
    return Course && Course->Layout.IsValidIndex(HoleIndex) ? &Course->Layout[HoleIndex] : nullptr;
}

const FGolfCourseHole* FCourseRound::GetNextHole() const
{
    if (!Course || !HoleOrder.IsValidIndex(OrderPosition + 1) || !Course->Layout.IsValidIndex(HoleOrder[OrderPosition + 1]))
        return nullptr;
    return &Course->Layout[HoleOrder[OrderPosition + 1]];
}

const OpenGolfPlay::FOpenGolfRoundPlayer* FCourseRound::GetActiveGolfer() const
{
    return Setup.Players.IsValidIndex(Card.Active) ? &Setup.Players[Card.Active] : nullptr;
}

FOpenGolfHoleRound& FCourseRound::ActiveHole()
{
    OpenGolfPlay::FScoredHole* Hole = Card.FindActiveHole(GetHoleNumber());
    return Hole ? Hole->Score : PracticeHole;
}

const FOpenGolfHoleRound& FCourseRound::ActiveHole() const
{
    return const_cast<FCourseRound*>(this)->ActiveHole();
}

void FCourseRound::StartHole(FVector TeeCm)
{
    Card.StartHole(GetHoleNumber(), GetPar(), TeeCm);
}

bool FCourseRound::IsHoleToFinish() const
{
    return ActiveHole().bHoled && CompletedHoles.Num() == OrderPosition;
}

void FCourseRound::FinishHole()
{
    const OpenGolfPlay::FScoredHole* FirstGolfer = Card.Players.IsEmpty() ? nullptr : Card.Players[0].Holes.Find(GetHoleNumber());
    CompletedHoles.Add(FirstGolfer ? FirstGolfer->Score : ActiveHole());
    CompletedHoleNumbers.Add(GetHoleNumber());
}

bool FCourseRound::AdvanceHole()
{
    if (!HoleOrder.IsValidIndex(OrderPosition + 1))
        return false;
    HoleIndex = HoleOrder[++OrderPosition];
    return true;
}

bool FCourseRound::IsComplete() const
{
    return ActiveHole().bHoled && CompletedHoles.Num() == FMath::Max(HoleOrder.Num(), 1);
}
