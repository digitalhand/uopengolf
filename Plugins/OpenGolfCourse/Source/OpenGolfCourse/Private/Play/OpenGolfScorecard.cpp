// SPDX-License-Identifier: MIT
#include "Play/OpenGolfScorecard.h"

namespace OpenGolfPlay
{
    EScoreMark ScoreMark(int32 Strokes, int32 Par)
    {
        const int32 Delta = Strokes - Par;
        if (Delta == 0)
            return EScoreMark::None;
        if (Delta < 0)
            return Delta == -1 ? EScoreMark::Circle : EScoreMark::DoubleCircle;
        return Delta == 1 ? EScoreMark::Square : EScoreMark::DoubleSquare;
    }

    void FCourseCard::Start(const TArray<FString>& Names)
    {
        Players.Reset();
        for (const FString& Name : Names)
            Players.Add({Name, {}});
        if (Players.IsEmpty())
            Players.Add({TEXT("Guest"), {}});
        Active = 0;
    }

    void FCourseCard::StartHole(int32 Number, int32 Par, FVector Tee)
    {
        Active = 0;
        GreenSequence = 0;
        for (FPlayerCard& Player : Players)
        {
            FScoredHole& Hole = Player.Holes.Add(Number);
            Hole.Score.Start(Par);
            Hole.Lie = Tee;
        }
    }

    void FCourseCard::RecordLie(int32 Number, FVector Start, FVector End, FVector Cup, EOpenFairwaySurface Surface,
        bool bFromGreen, bool bHoled, bool bPenalty, bool bMeasured)
    {
        FScoredHole& Hole = Players[Active].Holes.FindChecked(Number);
        Hole.Lie = bPenalty ? Start : End;
        if (!bPenalty && Surface == EOpenFairwaySurface::Green)
        {
            if (Hole.GreenArrival == INDEX_NONE)
                Hole.GreenArrival = ++GreenSequence;
        }
        else if (!bPenalty || !bFromGreen)
            Hole.GreenArrival = INDEX_NONE;
        if (Hole.Score.Strokes == 1 && (Hole.Score.Par == 4 || Hole.Score.Par == 5))
        {
            Hole.bDriveAttempt = true;
            Hole.bFairway = !bPenalty && bMeasured && Surface == EOpenFairwaySurface::Fairway;
            if (!bPenalty && bMeasured)
                Hole.DriveYards = FVector::Dist2D(Start, End) / 91.44;
        }
        if (bHoled && bFromGreen && bMeasured)
            Hole.MadePuttFeet = FVector::Dist2D(Start, Cup) / 30.48;
    }

    int32 FCourseCard::NextPlayer(int32 Number, FVector Cup) const
    {
        int32 Away = INDEX_NONE, Green = INDEX_NONE, FirstArrival = MAX_int32;
        double Farthest = -1;
        bool bOffGreen = false;
        for (int32 I = 0; I < Players.Num(); ++I)
        {
            const FScoredHole& Hole = Players[I].Holes.FindChecked(Number);
            if (Hole.Score.bHoled)
                continue;
            if (!Hole.Score.Strokes)
                return I;
            const double Distance = FVector::DistSquared2D(Hole.Lie, Cup);
            if (Distance > Farthest)
            {
                Farthest = Distance;
                Away = I;
            }
            if (Hole.GreenArrival == INDEX_NONE)
                bOffGreen = true;
            else if (Hole.GreenArrival < FirstArrival)
            {
                FirstArrival = Hole.GreenArrival;
                Green = I;
            }
        }
        return bOffGreen && Green != INDEX_NONE ? Green : Away;
    }

    FRoundFigures FCourseCard::Figures(const FPlayerCard& Player, int32 First, int32 Last)
    {
        FRoundFigures Result;
        for (const auto& [Number, Hole] : Player.Holes)
        {
            if (Number < First || Number > Last)
                continue;
            if (Hole.Score.bHoled)
            {
                ++Result.Finished;
                Result.Strokes += Hole.Score.Strokes;
                Result.Par += Hole.Score.Par;
                Result.Putts += Hole.Score.Putts;
            }
            Result.Opportunities += Hole.bDriveAttempt;
            Result.Fairways += Hole.bFairway;
            if (Hole.DriveYards)
            {
                ++Result.Drives;
                Result.DriveSum += *Hole.DriveYards;
                if (!Result.LongDrive || *Hole.DriveYards > *Result.LongDrive)
                    Result.LongDrive = Hole.DriveYards;
            }
            if (Hole.MadePuttFeet && (!Result.LongPutt || *Hole.MadePuttFeet > *Result.LongPutt))
                Result.LongPutt = Hole.MadePuttFeet;
        }
        return Result;
    }
} // namespace OpenGolfPlay
