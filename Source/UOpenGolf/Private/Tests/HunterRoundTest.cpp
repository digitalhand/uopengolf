// SPDX-License-Identifier: MIT
// Hunter Ranch in Play: every hole's tees and cup sit on playable ground in bounds, a round runs 1 to 18 (CourseRoundChecks.h),
// and a ball hit into the lake (a water body) costs a penalty stroke and is replayed from where it was hit.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "CourseRoundChecks.h"
#include "Editor.h"
#include "OpenFairway/Polygon.h"
#include "TestMaps.h"
#include "FileHelpers.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfWaterBody.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Play/OpenGolfPlayRules.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/PermissionTestAccess.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"

namespace HunterRoundTestDetail
{
    const TCHAR* const CoursePath = TEXT("/HunterRanch/Course/DA_HunterRanch.DA_HunterRanch");
    const TCHAR* const MapPath = TestMaps::HunterRanch;

    using CourseRoundChecks::PlayingMode;

    /** A dry, level spot beside the lake (a water body) and a point well inside it, straight across the lake's edge. */
    bool FindLakeShot(const UWorld& World, const UGolfCourseDefinition& Course, const AOpenGolfTerrainArea& Terrain, FVector& From,
        FVector& Into)
    {
        TActorIterator<AOpenGolfWaterBody> Body(&World);
        if (!Body)
            return false;
        const TArray<FVector2D> Lake = Body->GetOutlineCm();
        // In bounds, and in or out of the lake's line.
        const auto PenaltyAt = [&](FVector2D Point)
        {
            if (OpenGolfPlay::PenaltyAt(&World, &Course, 0, FOpenFairwayShotResult(), FVector(Point, 0)) == EGolfPenalty::OutOfBounds)
                return EGolfPenalty::OutOfBounds;
            return OpenFairway::Polygon::Contains(Lake, Point) ? EGolfPenalty::Water : EGolfPenalty::None;
        };
        FVector2D Centre = FVector2D::ZeroVector;
        for (const FVector2D& P : Lake)
            Centre += P / Lake.Num();
        for (const FVector2D& Edge : Lake)
        {
            const FVector2D Out = (Edge - Centre).GetSafeNormal();
            const FVector Dry(Edge + Out * 400, 0), Wet(Edge - Out * 500, 0);
            FVector Ground, Normal;
            if (PenaltyAt(FVector2D(Dry)) == EGolfPenalty::None && PenaltyAt(FVector2D(Wet)) == EGolfPenalty::Water &&
                PenaltyAt(Edge + Out * 1000) == EGolfPenalty::None &&
                Terrain.GroundAt(Dry, Ground, Normal) && Normal.Z > 0.985)
            {
                From = Ground;
                Into = Wet;
                return true;
            }
        }
        return false;
    }

    class FCheckLakePenalty : public IAutomationLatentCommand
    {
    public:
        explicit FCheckLakePenalty(FAutomationTestBase* InTest) : Test(InTest) {}
        virtual bool Update() override
        {
            if (GetCurrentRunTime() > 120)
            {
                Test->AddError(FString::Printf(TEXT("Timed out at step %d of the lake penalty."), Step));
                return true;
            }
            AUOpenGolfGameMode* Mode = PlayingMode();
            if (!Mode) return false;
            AOpenFairwayBall* Ball = Mode->GetBall();
            UWorld* World = Mode->GetWorld();
            if (Step == 0)
            {
                const auto* Course = LoadObject<UGolfCourseDefinition>(nullptr, CoursePath);
                if (!Test->TestNotNull(TEXT("Course loads"), Course)) return true;
                Mode->SetPlayMode(EOpenGolfPlayMode::Hole, Course);
                if (!Test->TestTrue(TEXT("A dry spot beside the lake"), FindLakeShot(*World, *Course, *Mode->GetRange()->Terrain, From, Into)))
                    return true;
                Ball->PlaceAt(From + FVector::UpVector * 2.15);
                Ball->AimYawDeg = OpenGolfPlay::BearingDeg(From, Into, 0);
                ++Step;
                return false;
            }
            if (Step == 1)
            {
                StrokesBefore = Mode->GetHoleRound().Strokes;
                FOpenGolfPermissionTestAccess::Set(World);
                // A soft chip that carries about 9 m into the lake, where it sinks to the bed.
                auto* Monitor = World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>();
                Test->TestTrue(TEXT("The chip is accepted"), Monitor->InjectCustomShot(11.0f, 30.0f, 0.0f, 4000, 0.0f));
                ShotNumber = Ball->GetShotNumber();
                ++Step;
                return false;
            }
            FOpenFairwayShotResult Result;
            if (!Ball->GetShotResult(Result) || Result.ShotNumber != ShotNumber || !Result.bAtRest || Mode->GetRecentPenalty() == EGolfPenalty::None)
                return false;
            Test->TestEqual(TEXT("The lake is the reason"), Mode->GetRecentPenalty(), EGolfPenalty::Water);
            Test->TestTrue(TEXT("The chip went into the water"), Result.bInWater);
            Test->TestEqual(TEXT("The chip and one penalty stroke count"), Mode->GetHoleRound().Strokes, StrokesBefore + 2);
            Test->TestTrue(FString::Printf(TEXT("The ball is replayed from where it was hit (%.1f cm away)"),
                FVector::Dist2D(Ball->GetActorLocation(), From)), FVector::Dist2D(Ball->GetActorLocation(), From) < 5);
            return true;
        }
    private:
        FAutomationTestBase* Test;
        int32 Step = 0;
        int32 StrokesBefore = 0;
        int32 ShotNumber = 0;
        FVector From = FVector::ZeroVector, Into = FVector::ZeroVector;
    };
} // namespace HunterRoundTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHunterRoundTest, "UOpenGolf.Course.HunterRanch.Round",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHunterRoundTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(HunterRoundTestDetail::MapPath, false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(
        MakeShared<CourseRoundChecks::FPlayRound>(*this, HunterRoundTestDetail::CoursePath, 5, true));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHunterWaterTest, "UOpenGolf.Course.HunterRanch.Water",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FHunterWaterTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(HunterRoundTestDetail::MapPath, false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<HunterRoundTestDetail::FCheckLakePenalty>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
