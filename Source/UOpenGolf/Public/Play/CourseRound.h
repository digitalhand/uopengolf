// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Play/OpenGolfHoleRound.h"
#include "Play/OpenGolfRoundSetup.h"
#include "Play/OpenGolfScorecard.h"
#include "CourseRound.generated.h"

class UGolfCourseDefinition;
struct FGolfCourseHole;

/**
 * A course round's progress, apart from the world it is played in: the course and the setup it plays, its holes in play
 * order and how far through them it is, the tee set, the group's card and the holes done. AUOpenGolfGameMode keeps one;
 * Training's has no course and plays a single practice hole.
 */
USTRUCT()
struct UOPENGOLF_API FCourseRound
{
    GENERATED_BODY()

    /**
     * No round: Training, or a hole played without a course. InCourse is the course a round is about to start on, which
     * GetCourse names until then. The card's revision keeps counting.
     */
    void Reset(const UGolfCourseDefinition* InCourse = nullptr);
    /**
     * Starts a round of InCourse played with InSetup, which the caller has checked against the course. Without golfers in
     * the setup, one named GolferName (Guest when it is empty) plays. A non-empty Order replaces the setup's holes, as
     * layout indices in play order.
     */
    void Start(const UGolfCourseDefinition& InCourse, const OpenGolfPlay::FOpenGolfRoundSetup& InSetup, const FString& GolferName,
        TArray<int32> Order = {});

    const UGolfCourseDefinition* GetCourse() const { return Course; }
    /** The setup the round plays (its conditions, holes and group). */
    const OpenGolfPlay::FOpenGolfRoundSetup& GetSetup() const { return Setup; }
    /** The setup's Gimmie from now on. */
    void SetGimmie(int32 Feet);

    /** The layout index of the hole being played. */
    int32 GetHoleLayoutIndex() const { return HoleIndex; }
    /** The hole being played, from 1: its number on the course's scorecard. */
    int32 GetHoleNumber() const;
    /** The number of the round's first hole. */
    int32 GetFirstHoleNumber() const;
    /** Par for the hole: the course's for a course without a layout, the range's in Training. */
    int32 GetPar() const;
    /** The hole's length from the round's tees; the course's, or the range's in Training, without a layout. */
    float GetHoleLengthM() const;
    int32 GetTeeIndex() const { return TeeIndex; }
    /** The name of the round's tee set (RoundConditions::TeeSetName). */
    FName GetTeeSet() const { return TeeSet; }
    /** The layout of the hole being played; null without one. */
    const FGolfCourseHole* GetHole() const;
    /** The layout of the hole after this one; null after the last. */
    const FGolfCourseHole* GetNextHole() const;

    /** Each golfer's holes, and whose turn it is (FCourseCard::Active). */
    const OpenGolfPlay::FCourseCard& GetCard() const { return Card; }
    OpenGolfPlay::FCourseCard& GetCard() { return Card; }
    /** Changes whenever the card does: a stroke, a hand-off or a new hole (MarkCardChanged). */
    int32 GetCardRevision() const { return CardRevision; }
    void MarkCardChanged() { ++CardRevision; }
    /** More than one golfer: they take turns. */
    bool IsGroup() const { return Card.Players.Num() > 1; }
    /** The golfer whose turn it is, from the setup's group; null without one. */
    const OpenGolfPlay::FOpenGolfRoundPlayer* GetActiveGolfer() const;

    /** The active golfer's score for the hole being played; the practice hole's when the card has no such hole. */
    FOpenGolfHoleRound& ActiveHole();
    const FOpenGolfHoleRound& ActiveHole() const;
    /** Puts the hole being played on the card afresh, every golfer's lie at TeeCm. */
    void StartHole(FVector TeeCm);

    /** The hole being played is holed out and is not yet among the completed holes. */
    bool IsHoleToFinish() const;
    /** Adds the hole being played to the completed holes, with the first golfer's score. */
    void FinishHole();
    /** Moves on to the next hole in play order; false after the last. */
    bool AdvanceHole();
    /** Every hole is holed out and completed; a course without a layout, or no course, plays one. */
    bool IsComplete() const;
    const TArray<FOpenGolfHoleRound>& GetCompletedHoles() const { return CompletedHoles; }
    /** The hole number of each completed hole, in the order of GetCompletedHoles. */
    const TArray<int32>& GetCompletedHoleNumbers() const { return CompletedHoleNumbers; }

private:
    /** Kept loaded for the round. */
    UPROPERTY(Transient)
    TObjectPtr<const UGolfCourseDefinition> Course;
    OpenGolfPlay::FOpenGolfRoundSetup Setup;
    OpenGolfPlay::FCourseCard Card;
    /** Layout indices in play order; empty for a course without a layout. */
    TArray<int32> HoleOrder;
    /** How far through HoleOrder the round is. */
    int32 OrderPosition = 0;
    int32 HoleIndex = 0;
    int32 TeeIndex = 0;
    FName TeeSet;
    TArray<FOpenGolfHoleRound> CompletedHoles;
    TArray<int32> CompletedHoleNumbers;
    FOpenGolfHoleRound PracticeHole;
    int32 CardRevision = 0;
};
