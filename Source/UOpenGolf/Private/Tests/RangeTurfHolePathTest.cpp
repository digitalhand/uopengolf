// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfTurfStreamer.h"
#include "Tests/AutomationCommon.h"
#include "UOpenGolfRange.h"

// Turf placed while playing follows the hole being played: moving the range to a hole gives the turf streamer that
// hole's line, tee through its aim points to the cup, so its squares are placed first. Only games stream turf.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRangeTurfHolePathTest, "UOpenGolf.Range.TurfHolePath",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRangeTurfHolePathTest::RunTest(const FString& Parameters)
{
    {
        FTestWorldWrapper Editor;
        if (!Editor.CreateTestWorld(EWorldType::EditorPreview))
            return false;
        TestNull(TEXT("An editor world streams no turf"), Editor.GetTestWorld()->GetSubsystem<UOpenGolfTurfStreamerSubsystem>());
        Editor.DestroyTestWorld(false);
    }
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::Game))
        return false;
    UWorld& World = *Wrapper.GetTestWorld();
    const UOpenGolfTurfStreamerSubsystem* Turf = World.GetSubsystem<UOpenGolfTurfStreamerSubsystem>();
    auto* Range = World.SpawnActor<AUOpenGolfRange>();
    if (!TestNotNull(TEXT("A game streams turf"), Turf) || !TestNotNull(TEXT("Range spawned"), Range))
    {
        Wrapper.DestroyTestWorld(false);
        return false;
    }
    Range->BuildDefaultLayout();
    const FVector Tee(5000, -2000, 0), Aim(5000, 18000, 0), Cup(9000, 30000, 0);
    Range->SetCourseHole(Tee, Cup, {Aim});
    const TArray<FVector> Path(Turf->GetHolePath());
    TestEqual(TEXT("The hole's line has its tee, aim point and cup"), Path.Num(), 3);
    if (Path.Num() == 3)
        TestTrue(TEXT("...in order"), Path[0].Equals(Tee, 0.01) && Path[1].Equals(Aim, 0.01) && Path[2].Equals(Range->GetCupLocation(), 0.01));
    Wrapper.DestroyTestWorld(false);
    return true;
}
#endif
