// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Algo/Reverse.h"
#include "OpenFairway/Polygon.h"

using namespace OpenFairway;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenFairwayPolygonTest, "UOpenGolf.Physics.Polygon",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenFairwayPolygonTest::RunTest(const FString& Parameters)
{
    const TArray<FVector2D> Square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    TArray<FVector2D> Clockwise = Square;
    Algo::Reverse(Clockwise);
    // An L: the notch at (5..10, 5..10) is outside.
    const TArray<FVector2D> L = {{0, 0}, {10, 0}, {10, 5}, {5, 5}, {5, 10}, {0, 10}};

    TestTrue(TEXT("Inside the square"), Polygon::Contains(Square, {5, 5}));
    TestTrue(TEXT("Either winding"), Polygon::Contains(Clockwise, {5, 5}));
    TestTrue(TEXT("On the edge counts as inside"), Polygon::Contains(Square, {10, 5}));
    TestFalse(TEXT("Outside the square"), Polygon::Contains(Square, {11, 5}));
    TestFalse(TEXT("The L's notch is outside"), Polygon::Contains(L, {7.5, 7.5}));
    TestTrue(TEXT("The L's arm is inside"), Polygon::Contains(L, {2.5, 7.5}));
    TestFalse(TEXT("Two points enclose nothing"), Polygon::Contains({{0, 0}, {10, 10}}, {5, 5}));

    TestEqual(TEXT("Distance to the nearest edge from inside"), Polygon::DistanceToOutline(Square, {3, 5}), 3.0, 1e-9);
    TestEqual(TEXT("Distance to a corner from outside"), Polygon::DistanceToOutline(Square, {13, 14}), 5.0, 1e-9);
    TestEqual(TEXT("Inside is zero from the outline"), Polygon::DistanceFromOutline(Square, {3, 5}), 0.0);
    TestEqual(TEXT("Outside is the edge distance"), Polygon::DistanceFromOutline(L, {7.5, 7.5}), 2.5, 1e-9);

    TestEqual(TEXT("Anticlockwise area is positive"), Polygon::SignedArea(Square), 100.0, 1e-9);
    TestEqual(TEXT("Clockwise area is negative"), Polygon::SignedArea(Clockwise), -100.0, 1e-9);
    TestEqual(TEXT("The L's area"), Polygon::SignedArea(L), 75.0, 1e-9);
    return true;
}

#endif
