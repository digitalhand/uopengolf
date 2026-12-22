// SPDX-License-Identifier: MIT
// Checks shared by the course tests (Hunter Ranch, Club Campestre): every hole's tees and cup sit on playable ground,
// dry and in bounds, and a round plays every hole in order with one holed stroke each.
#pragma once
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "Engine/World.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTurfStreamer.h"
#include "Play/OpenGolfPlayRules.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"

namespace CourseRoundChecks
{
    /** The play world's game mode once its ball, range and terrain are ready. */
    inline AUOpenGolfGameMode* PlayingMode()
    {
        UWorld* World = GEditor->PlayWorld;
        auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        return Mode && Mode->GetBall() && Mode->GetRange() && Mode->GetRange()->Terrain ? Mode : nullptr;
    }

    /** The region the terrain draws at PointM, named "<surface>|<source id>"; a later region is drawn over an earlier one. */
    inline FString RegionAt(const UOpenGolfTerrainDefinition& Definition, FVector2D PointM)
    {
        for (int32 I = Definition.Regions.Num() - 1; I >= 0; --I)
            if (UOpenGolfTerrainDefinition::Contains(Definition.Regions[I].OutlineM, PointM))
                return Definition.Regions[I].Name.ToString();
        return TEXT("rough");
    }

    /** Ground and surface checks for the cup and every tee set of hole Number (1 for the course's first). */
    inline void CheckHole(FAutomationTestBase& Test, const AUOpenGolfGameMode& Mode, int32 Number)
    {
        const UGolfCourseDefinition& Course = *Mode.GetCourse();
        const FGolfCourseHole& Hole = Course.Layout[Number - 1];
        const AOpenGolfTerrainArea& Terrain = *Mode.GetRange()->Terrain;
        const FString Name = FString::Printf(TEXT("Hole %d"), Number);
        const UOpenGolfSurfacePreset* CupSurface = Terrain.Definition->SurfaceAt(FVector2D(Hole.CupCm) / 100);
        Test.TestTrue(Name + TEXT(": cup is on the green"), CupSurface && CupSurface->Surface == EOpenFairwaySurface::Green);
        FVector Ground, Normal;
        Test.TestTrue(Name + TEXT(": ground under the cup"), Terrain.GroundAt(Hole.CupCm, Ground, Normal));
        // In bounds by the course's out-of-bounds lines, or by its boundary where no line is played on the hole.
        Test.TestEqual(Name + TEXT(": the cup is in bounds"),
            OpenGolfPlay::PenaltyAt(Mode.GetWorld(), &Course, Number, FOpenFairwayShotResult(), Hole.CupCm), EGolfPenalty::None);
        for (const FGolfCourseTee& Tee : Hole.Tees)
        {
            const FString TeeName = FString::Printf(TEXT("%s %s tee"), *Name, *Tee.SetName.ToString());
            Test.TestEqual(TeeName + TEXT(" is dry and in bounds"),
                OpenGolfPlay::PenaltyAt(Mode.GetWorld(), &Course, Number, FOpenFairwayShotResult(), Tee.PositionCm), EGolfPenalty::None);
            Test.TestTrue(TeeName + TEXT(" has ground"), Terrain.GroundAt(Tee.PositionCm, Ground, Normal));
            const FString Region = RegionAt(*Terrain.Definition, FVector2D(Tee.PositionCm) / 100);
            Test.TestTrue(FString::Printf(TEXT("%s is on a tee pad, not %s"), *TeeName, *Region), Region.StartsWith(TEXT("tee|")));
        }
        const FVector Aim = Hole.RoutingCm.IsEmpty() ? Hole.CupCm : Hole.RoutingCm[0];
        const FGolfCourseTee* Active = Hole.Tees.FindByPredicate([&](const FGolfCourseTee& T)
            { return FVector::Dist2D(T.PositionCm, Mode.GetRange()->GetTeeLocation()) < 1; });
        if (Test.TestNotNull(Name + TEXT(": ball tees off from a mapped tee"), Active))
            Test.TestEqual(Name + TEXT(": opening aim follows the route"), Mode.GetOpeningAimDeg(),
                OpenGolfPlay::BearingDeg(Active->PositionCm, Aim, 0), 0.01f);
    }

    /**
     * Plays a round of the course at CoursePath hole by hole, checking each hole (CheckHole) and holing it in one stroke.
     * bStartRound sets the course's hole play on the open map; otherwise the round must already be on the course, as after
     * travel from the course picker.
     */
    class FPlayRound : public IAutomationLatentCommand
    {
    public:
        FPlayRound(FAutomationTestBase& InTest, const TCHAR* InCoursePath, int32 InTeeSets, bool bInStartRound, double InTimeoutS = 200)
            : Test(InTest), CoursePath(InCoursePath), TeeSets(InTeeSets), bStartRound(bInStartRound), TimeoutS(InTimeoutS) {}

        virtual bool Update() override
        {
            if (GetCurrentRunTime() > TimeoutS)
            {
                Test.AddError(FString::Printf(TEXT("Timed out after %d holes of the round on %s."), Submitted, *CoursePath));
                return true;
            }
            AUOpenGolfGameMode* Mode = PlayingMode();
            if (!Mode) return false;
            const auto* Course = LoadObject<UGolfCourseDefinition>(nullptr, *CoursePath);
            if (!Test.TestNotNull(TEXT("Course loads"), Course)) return true;
            const int32 Count = Course->Layout.Num();
            if (!Submitted)
            {
                if (bStartRound)
                    Mode->SetPlayMode(EOpenGolfPlayMode::Hole, Course);
                else if (Mode->GetCourse() != Course)
                    return false;
            }
            if (Submitted == Count && Mode->GetCompletedHoles().Num() < Count)
            {
                // The last hole is holed, but its score joins the card only after the hole-out pause.
                Test.TestFalse(TEXT("The round completes only once the last hole is on the card"), Mode->IsRoundComplete());
                return false;
            }
            if (Submitted == Count)
            {
                Test.TestTrue(TEXT("Last cup ends the round"), Mode->IsRoundComplete());
                for (const auto& Score : Mode->GetCompletedHoles())
                    Test.TestEqual(TEXT("A duplicate rest adds no stroke"), Score.Strokes, 1);
                return true;
            }
            if (Mode->GetHoleNumber() != Course->ScorecardNumber(Submitted)) return false;
            const auto& Hole = Mode->GetCourse()->Layout[Submitted];
            Test.TestEqual(TEXT("Active par"), Mode->GetPar(), Hole.Par);
            Test.TestEqual(TEXT("All published tee sets are present"), Hole.Tees.Num(), TeeSets);
            Test.TestTrue(TEXT("Ball starts on the mapped tee"), Mode->IsBallOnTee());
            Test.TestTrue(TEXT("Cup follows the active green"), FVector::Dist2D(Mode->GetCupLocation(), Hole.CupCm) < 1);
            Test.TestTrue(TEXT("Round is open before hole out"), !Mode->IsRoundComplete());
            CheckHole(Test, *Mode, Submitted + 1);
            // The set the round plays: the one whose tee the ball starts on (the range sets it on the ground).
            const FGolfCourseTee* Playing = nullptr;
            for (const FGolfCourseTee& Tee : Hole.Tees)
                if (FVector::Dist2D(Tee.PositionCm, Mode->GetRange()->GetTeeLocation()) < 100
                    && (!Playing || FVector::Dist2D(Tee.PositionCm, Mode->GetRange()->GetTeeLocation()) < FVector::Dist2D(Playing->PositionCm, Mode->GetRange()->GetTeeLocation())))
                    Playing = &Tee;
            FOpenFairwayShotResult Rest;
            Rest.ShotNumber = ++Submitted;
            Rest.bHoled = true;
            Mode->GetBall()->OnBallAtRest.Broadcast(Rest);
            Mode->GetBall()->OnBallAtRest.Broadcast(Rest);
            // Holed, play moves to the next hole's tee once the banner has shown: its turf is placed meanwhile.
            const UOpenGolfTurfStreamerSubsystem* Turf = Mode->GetWorld()->GetSubsystem<UOpenGolfTurfStreamerSubsystem>();
            if (Submitted < Count && Test.TestNotNull(TEXT("The game streams turf"), Turf) && Test.TestNotNull(TEXT("The round's tee set"), Playing))
            {
                const FGolfCourseTee* Next = Course->Layout[Submitted].FindTee(Playing->SetName);
                Test.TestTrue(FString::Printf(TEXT("Holing out on hole %d readies the next hole's tee"), Submitted),
                    Next && Turf->GetNextTee().IsSet() && FVector::Dist2D(*Turf->GetNextTee(), Next->PositionCm) < 1.0);
            }
            return false;
        }

    private:
        FAutomationTestBase& Test;
        FString CoursePath;
        int32 TeeSets;
        bool bStartRound;
        double TimeoutS;
        int32 Submitted = 0;
    };
}
#endif
