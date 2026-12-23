// SPDX-License-Identifier: MIT
// AUOpenGolfGameMode's course-round group: whose turn it is, and passing the turn. FCourseRound keeps the group's card.
#include "UOpenGolfGameMode.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "OpenFairwayBall.h"
#include "TimerManager.h"
#include "UOpenGolfBall.h"

const OpenGolfPlay::FOpenGolfRoundPlayer* AUOpenGolfGameMode::GetActiveGolfer() const
{
    return IsCourseRound() ? Round.GetActiveGolfer() : nullptr;
}

bool AUOpenGolfGameMode::IsHandOffPending() const
{
    return IsGroupRound() && GetWorldTimerManager().IsTimerActive(AddressTimer);
}

bool AUOpenGolfGameMode::HandOff(bool bSelectClub)
{
    if (!IsGroupRound() || !Ball)
        return false;
    OpenGolfPlay::FCourseCard& Card = Round.GetCard();
    const int32 Next = Card.NextPlayer(GetHoleNumber(), GetCupLocation());
    if (Next == INDEX_NONE || Next == Card.Active)
        return false;
    GetWorldTimerManager().ClearTimer(AddressTimer);
    Card.Active = Next;
    Round.MarkCardChanged();
    // NextPlayer only names a golfer who has this hole on the card.
    const OpenGolfPlay::FScoredHole* Hole = Card.FindActiveHole(GetHoleNumber());
    if (!Hole || !Hole->Score.Strokes)
        PlaceOnTee(bSelectClub);
    else
    {
        // The last golfer's flight is theirs: the next one starts from a clean ball at their own lie.
        if (auto* PresentedBall = Cast<AUOpenGolfBall>(Ball))
            PresentedBall->ResetShotTrail();
        Ball->PlaceAt(Hole->Lie);
        ReadyForNextShot();
        if (bSelectClub)
            SelectClubForLie();
    }
    HoledTime = -1;
    return true;
}
