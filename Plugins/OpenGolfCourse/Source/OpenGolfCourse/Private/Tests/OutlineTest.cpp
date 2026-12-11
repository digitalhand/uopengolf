// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Algo/Reverse.h"
#include "OpenGolfOutline.h"
#include "OpenFairway/Polygon.h"
#include "Components/SplineComponent.h"
#include "UObject/Package.h"

// Named, not anonymous: in a unity build an anonymous namespace's Square and L clash with other tests' names.
namespace OutlineTestDetail
{
    const TArray<FVector2D> Square = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    // An L: the notch at (5..10, 5..10) is outside.
    const TArray<FVector2D> L = {{0, 0}, {10, 0}, {10, 5}, {5, 5}, {5, 10}, {0, 10}};
    // A kidney: concave on one side, as ponds often are.
    const TArray<FVector2D> Kidney = {{0, 0}, {6, -2}, {12, 0}, {14, 5}, {12, 10}, {8, 8}, {6, 6}, {4, 8}, {0, 10}, {-2, 5}};

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutlineSampleTest, "UOpenGolf.Course.Outline.Sample",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOutlineSampleTest::RunTest(const FString& Parameters)
{
    auto* Spline = NewObject<USplineComponent>(GetTransientPackage());
    Spline->ClearSplinePoints(false);
    for (int32 I = 0; I < 4; ++I)
    {
        const double Angle = I * UE_HALF_PI;
        Spline->AddSplinePoint(FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * 1000, ESplineCoordinateSpace::World, false);
    }
    Spline->SetClosedLoop(true, false);
    Spline->UpdateSpline();
    constexpr double Tolerance = 5;
    const TArray<FVector2D> Points = OpenGolfOutline::SampleSpline(*Spline, Tolerance);
    TestTrue(TEXT("The curve between the four points is subdivided"), Points.Num() > 8);
    TestFalse(TEXT("A closed loop does not repeat its first point"), Points[0].Equals(Points.Last(), 0.01));
    TestTrue(TEXT("The first spline point starts the polygon"), Points[0].Equals(FVector2D(1000, 0), 0.01));
    double Worst = 0;
    for (int32 I = 0; I < Points.Num(); ++I)
    {
        const FVector2D Mid = (Points[I] + Points[(I + 1) % Points.Num()]) / 2;
        const FVector OnSpline = Spline->FindLocationClosestToWorldLocation(FVector(Mid, 0), ESplineCoordinateSpace::World);
        Worst = FMath::Max(Worst, FVector2D::Distance(Mid, FVector2D(OnSpline)));
    }
    TestTrue(FString::Printf(TEXT("Every chord stays within the tolerance of the curve (worst %.2f cm)"), Worst), Worst <= Tolerance * 1.5);
    TestTrue(TEXT("Points wind as the spline does: anticlockwise"), OpenGolfOutline::SignedArea(Points) > 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutlineOffsetTest, "UOpenGolf.Course.Outline.Offset",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOutlineOffsetTest::RunTest(const FString& Parameters)
{
    using namespace OutlineTestDetail;
    TestEqual(TEXT("A square grown by 1 is 12 a side"), OpenGolfOutline::SignedArea(OpenGolfOutline::Offset(Square, 1)), 144.0, 1e-9);
    TestEqual(TEXT("A square shrunk by 1 is 8 a side"), OpenGolfOutline::SignedArea(OpenGolfOutline::Offset(Square, -1)), 64.0, 1e-9);
    TArray<FVector2D> Clockwise = Square;
    Algo::Reverse(Clockwise);
    TestEqual(TEXT("Winding does not change which way is out"), OpenGolfOutline::SignedArea(OpenGolfOutline::Offset(Clockwise, 1)), -144.0, 1e-9);
    TestTrue(TEXT("A zero offset is the outline"), OpenGolfOutline::Offset(L, 0) == L);

    for (const TArray<FVector2D>* Shape : {&L, &Kidney})
    {
        const TArray<FVector2D> Grown = OpenGolfOutline::Offset(*Shape, 0.5);
        TestTrue(TEXT("A concave outline grows"), OpenGolfOutline::SignedArea(Grown) > OpenGolfOutline::SignedArea(*Shape));
        bool bAllInside = true;
        for (const FVector2D& Point : *Shape)
            bAllInside &= OpenFairway::Polygon::Contains(Grown, Point) && OpenFairway::Polygon::DistanceToOutline(Grown, Point) > 0.49;
        TestTrue(TEXT("Every original point sits half a unit inside the grown outline"), bAllInside);
    }

    TestTrue(TEXT("A kidney is a simple outline"), OpenGolfOutline::IsSimple(Kidney));
    TestFalse(TEXT("A bow tie crosses itself"), OpenGolfOutline::IsSimple({{0, 0}, {10, 10}, {10, 0}, {0, 10}}));

    // A needle: its tip's mitre would run far out without the limit.
    const TArray<FVector2D> Needle = {{0, 0}, {100, 1}, {0, 2}};
    const TArray<FVector2D> Grown = OpenGolfOutline::Offset(Needle, 1, 3);
    TestTrue(TEXT("A sharp corner's mitre is held to three offsets"), FVector2D::Distance(Grown[1], Needle[1]) <= 3 + 1e-9);
    return true;
}

#endif
