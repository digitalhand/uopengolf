// SPDX-License-Identifier: MIT
// Club Campestre from the course picker: all 18 holes, par 71, and a round from 1 to 18 in which every hole's tees and cup
// sit on playable ground, dry and in bounds (CourseRoundChecks.h).
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Course/CourseLoadingSubsystem.h"
#include "Course/GolfCourseSubsystem.h"
#include "CourseRoundChecks.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenGolfTerrain.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

namespace CampestreRoundTest
{
    const TCHAR* const CoursePath = TEXT("/CampestreSanJose/Course/DA_CampestreSanJose.DA_CampestreSanJose");

    /** Picks Club Campestre in the installed course picker and travels to it for a round of all 18 holes. */
    class FTravel : public IAutomationLatentCommand
    {
    public:
        explicit FTravel(FAutomationTestBase& InTest) : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 120)
            {
                Test.AddError(TEXT("Timed out waiting for the course picker."));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            if (!World || !World->HasBegunPlay())
                return false;
            auto* Player = Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController());
            auto* Browser = World->GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>();
            if (!Player || !Browser->IsLoaded()) return false;
            const auto* Found = Browser->GetCourses().FindByPredicate([](const auto& Entry)
                { return Entry && Entry->GetFName() == TEXT("DA_CampestreSanJose"); });
            if (!Test.TestNotNull(TEXT("Campestre appears in the installed course picker"), Found)) return true;
            const UGolfCourseDefinition& Course = **Found;
            Test.TestNotNull(TEXT("The picker has a preview"), Course.Preview.LoadSynchronous());
            if (!Test.TestEqual(TEXT("All 18 holes are playable"), Course.Layout.Num(), 18)) return true;
            int32 Par = 0;
            for (const FGolfCourseHole& Hole : Course.Layout)
                Par += Hole.Par;
            Test.TestEqual(TEXT("The course is a par 71, as the scorecard"), Par, 71);
            Test.TestEqual(TEXT("Hole 17 is the par five of the trial"), Course.Layout[16].Par, 5);
            auto Setup = Browser->LastSetup(Course);
            Setup.Holes.Reset();
            for (int32 Slot = 1; Slot <= Course.Layout.Num(); ++Slot)
                Setup.Holes.Add(Slot);
            Setup.TeeIndex = FMath::Max(0, Course.Layout[0].Tees.Num() - 1);
            Test.TestEqual(TEXT("Course loading starts at hole 1"), UCourseLoadingSubsystem::MakeInfo(Course, Setup).FirstHole, 1);
            Player->StartCourse(Course, Setup);
            return true;
        }

    private:
        FAutomationTestBase& Test;
    };

    /** On the course: the mapped bunkers play as sand. */
    class FCheckSand : public IAutomationLatentCommand
    {
    public:
        explicit FCheckSand(FAutomationTestBase& InTest) : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 120)
            {
                Test.AddError(TEXT("Timed out waiting for the Campestre course to load."));
                return true;
            }
            const AUOpenGolfGameMode* Mode = CourseRoundChecks::PlayingMode();
            if (!Mode || !Mode->GetCourse() || Mode->GetCourse()->GetFName() != TEXT("DA_CampestreSanJose")) return false;
            const UOpenGolfTerrainDefinition* Definition = Mode->GetRange()->Terrain->Definition;
            int32 Sand = 0;
            for (const auto& Region : Definition ? Definition->Regions : TArray<FOpenGolfTerrainRegion>())
                Sand += Region.Surface && Region.Surface->Surface == EOpenFairwaySurface::Sand;
            Test.TestTrue(FString::Printf(TEXT("The mapped bunkers play as sand (%d)"), Sand), Sand >= 30);
            return true;
        }

    private:
        FAutomationTestBase& Test;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCampestreRoundTest, "UOpenGolf.Course.CampestreSanJose.Round",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCampestreRoundTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true)) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<CampestreRoundTest::FTravel>(*this));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<CampestreRoundTest::FCheckSand>(*this));
    FAutomationTestFramework::Get().EnqueueLatentCommand(
        MakeShared<CourseRoundChecks::FPlayRound>(*this, CampestreRoundTest::CoursePath, 4, false, 300));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
