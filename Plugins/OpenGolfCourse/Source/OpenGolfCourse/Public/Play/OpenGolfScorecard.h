// SPDX-License-Identifier: MIT
#pragma once
#include "Play/OpenGolfHoleRound.h"
#include "OpenFairwayTypes.h"

namespace OpenGolfPlay
{
    /** A par 4 or 5: its tee shot is a drive, counted for driving distance and fairways hit. */
    inline bool IsDrivingHole(int32 Par) { return Par == 4 || Par == 5; }

    struct FScoredHole
    {
        FOpenGolfHoleRound Score;
        FVector Lie = FVector::ZeroVector;
        /** The ball rests on the green (not the fringe); a penalty from the green keeps it there. */
        bool bOnGreen = false;
        bool bDriveAttempt = false;
        bool bFairway = false;
        TOptional<double> DriveYards;
        TOptional<double> MadePuttFeet;
    };

    struct FPlayerCard
    {
        FString Name;
        TMap<int32, FScoredHole> Holes;
    };

    struct FRoundFigures
    {
        int32 Strokes = 0, Par = 0, Putts = 0, Finished = 0;
        int32 Drives = 0, Opportunities = 0, Fairways = 0;
        double DriveSum = 0;
        TOptional<double> LongDrive, LongPutt;
        TOptional<double> AverageDrive() const { return Drives ? TOptional<double>(DriveSum / Drives) : TOptional<double>(); }
    };

    /** A hole's mark on a scorecard. */
    enum class EScoreMark : uint8
    {
        None,
        /** A birdie. */
        Circle,
        /** An eagle or better. */
        DoubleCircle,
        /** A bogey. */
        Square,
        /** A double bogey or worse. */
        DoubleSquare
    };

    /** The standard mark for a hole played in Strokes on a hole of Par; none for par. */
    OPENGOLFCOURSE_API EScoreMark ScoreMark(int32 Strokes, int32 Par);

    /** The roster is fixed during play. Its indices identify golfers even when two names match. */
    struct OPENGOLFCOURSE_API FCourseCard
    {
        TArray<FPlayerCard> Players;
        int32 Active = 0;
        void Start(const TArray<FString>& Names);
        void StartHole(int32 Number, int32 Par, FVector Tee);
        /** The active golfer's hole Number; null when it was not started. */
        FScoredHole* FindActiveHole(int32 Number);
        const FScoredHole* FindActiveHole(int32 Number) const { return const_cast<FCourseCard*>(this)->FindActiveHole(Number); }
        /** Call once after counting the stroke and before applying penalties or a conceded putt. */
        void RecordLie(int32 Number, FVector Start, FVector End, FVector Cup, EOpenFairwaySurface Surface,
            bool bFromGreen, bool bHoled, bool bPenalty, bool bMeasured);
        /**
         * The seat that plays next on hole Number: anyone yet to tee off, in roster order; then the balls off the green,
         * farthest from the cup first, so a golfer short of the green plays on until they reach it; once every unfinished
         * ball is on the green, the farthest putt. Equal distances go to the lower seat. INDEX_NONE once everyone has holed.
         */
        int32 NextPlayer(int32 Number, FVector Cup) const;
        static FRoundFigures Figures(const FPlayerCard& Player, int32 First = 1, int32 Last = MAX_int32);
    };
} // namespace OpenGolfPlay
