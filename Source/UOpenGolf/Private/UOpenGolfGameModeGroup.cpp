// SPDX-License-Identifier: MIT
// AUOpenGolfGameMode's course-round group: who plays, whose turn it is, and passing the turn.
#include "UOpenGolfGameMode.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "OpenFairwayBall.h"
#include "OpenGolfOnlineSubsystem.h"
#include "TimerManager.h"
#include "UOpenGolfBall.h"

namespace GameModeGroupDetail
{
    /** A golfer without a name: a round started signed out and without the Club House. */
    const TCHAR* const UnnamedGolfer = TEXT("Guest");
} // namespace GameModeGroupDetail

FOpenGolfHoleRound& AUOpenGolfGameMode::ActiveHole()
{
    OpenGolfPlay::FScoredHole* Hole = Card.FindActiveHole(GetHoleNumber());
    return Hole ? Hole->Score : PracticeHole;
}

const OpenGolfPlay::FOpenGolfRoundPlayer* AUOpenGolfGameMode::GetActiveGolfer() const
{
    return IsCourseRound() && RoundSetup.Players.IsValidIndex(Card.Active) ? &RoundSetup.Players[Card.Active] : nullptr;
}

void AUOpenGolfGameMode::StartGroup()
{
    if (RoundSetup.Players.IsEmpty())
    {
        const UGameInstance* Instance = GetGameInstance();
        const UOpenGolfOnlineSubsystem* Online = Instance ? Instance->GetSubsystem<UOpenGolfOnlineSubsystem>() : nullptr;
        OpenGolfPlay::FOpenGolfRoundPlayer Golfer;
        Golfer.Name = Online ? Online->GetDisplayName() : FString();
        if (Golfer.Name.IsEmpty())
            Golfer.Name = GameModeGroupDetail::UnnamedGolfer;
        Golfer.bAccount = true;
        RoundSetup.Players.Add(MoveTemp(Golfer));
    }
    // The card's seats follow the group's, so Card.Active is also the golfer's index in RoundSetup.Players.
    Card.Start(RoundSetup.PlayerNames());
}

bool AUOpenGolfGameMode::IsHandOffPending() const
{
    return IsGroupRound() && GetWorldTimerManager().IsTimerActive(AddressTimer);
}

bool AUOpenGolfGameMode::HandOff(bool bSelectClub)
{
    if (!IsGroupRound() || !Ball)
        return false;
    const int32 Next = Card.NextPlayer(GetHoleNumber(), GetCupLocation());
    if (Next == INDEX_NONE || Next == Card.Active)
        return false;
    GetWorldTimerManager().ClearTimer(AddressTimer);
    Card.Active = Next;
    ++CardRevision;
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
