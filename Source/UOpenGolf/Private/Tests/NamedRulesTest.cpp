// SPDX-License-Identifier: MIT
// Numbers the round's rules share have one name each: a tee shot on a par 4 or 5 is a drive (OpenGolfPlay::IsDrivingHole),
// and a yard is OpenFairway::MetersPerYard.
#if WITH_DEV_AUTOMATION_TESTS

#include "Course/RoundConditions.h"
#include "Misc/AutomationTest.h"
#include "OpenFairway/Units.h"
#include "Play/OpenGolfScorecard.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNamedRulesTest, "UOpenGolf.Course.Play.NamedRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FNamedRulesTest::RunTest(const FString& Parameters)
{
    TestFalse(TEXT("A par 3's tee shot is no drive"), OpenGolfPlay::IsDrivingHole(3));
    TestTrue(TEXT("A par 4's is"), OpenGolfPlay::IsDrivingHole(4));
    TestTrue(TEXT("...and a par 5's"), OpenGolfPlay::IsDrivingHole(5));
    TestFalse(TEXT("A par 6 counts no drive, as before"), OpenGolfPlay::IsDrivingHole(6));

    TestEqual(TEXT("A yard is 0.9144 m"), OpenFairway::MetersPerYard, 0.9144f);
    TestEqual(TEXT("The round's yards are the same yard"), RoundConditions::MetersPerYard, OpenFairway::MetersPerYard);
    TestEqual(TEXT("...the inverse of the display's yards per metre"), OpenFairway::MetersPerYard * OpenFairway::YardsPerMeter, 1.0f, 1e-5f);
    return true;
}

#endif
