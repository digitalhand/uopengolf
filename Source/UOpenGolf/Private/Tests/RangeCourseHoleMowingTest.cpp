// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UOpenGolfRange.h"

namespace RangeCourseHoleMowingTestDetail
{
    FVector2D WrittenDirection(UWorld& World, const UMaterialParameterCollection& Collection)
    {
        FLinearColor Value(0, 0, 0, 0);
        World.GetParameterCollectionInstance(&Collection)->GetVectorParameterValue(TEXT("MowingDirection"), Value);
        return FVector2D(Value.R, Value.G);
    }
} // namespace RangeCourseHoleMowingTestDetail

// A course mows each fairway along its own hole: moving the range to a hole turns the passes to that hole's
// tee-to-cup line, as the Training range's saved tee and flag do.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRangeCourseHoleMowingTest, "UOpenGolf.Range.CourseHoleMowing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRangeCourseHoleMowingTest::RunTest(const FString& Parameters)
{
    using namespace RangeCourseHoleMowingTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
        return false;
    UWorld& World = *Wrapper.GetTestWorld();
    auto* Collection = NewObject<UMaterialParameterCollection>(GetTransientPackage());
    FCollectionVectorParameter Direction;
    Direction.ParameterName = TEXT("MowingDirection");
    Collection->VectorParameters.Add(Direction);
    auto* Range = World.SpawnActor<AUOpenGolfRange>();
    if (!TestNotNull(TEXT("Range spawned"), Range))
    {
        Wrapper.DestroyTestWorld(false);
        return false;
    }
    Range->TurfMowing = Collection;
    // The flagstick a course hole moves; no game mode runs here, so nothing else writes the collection.
    Range->BuildDefaultLayout();
    const FVector Tee(5000, -2000, 0);
    for (const FVector Cup : {FVector(5000, 28000, 0), FVector(-25000, -2000, 0)})
    {
        Range->SetCourseHole(Tee, Cup, {});
        const FVector2D HoleLine = FVector2D((Cup - Tee).GetSafeNormal2D());
        const FVector2D Written = WrittenDirection(World, *Collection);
        TestTrue(FString::Printf(TEXT("The hole's cup is at %s"), *Cup.ToString()), Range->GetCupLocation().Equals(Cup, 0.01));
        TestTrue(FString::Printf(TEXT("Hole to %s mows along its tee-to-cup line %s, not %s"), *Cup.ToString(),
                     *HoleLine.ToString(), *Written.ToString()),
            Written.Equals(HoleLine, 1e-3));
    }
    Wrapper.DestroyTestWorld(false);
    return true;
}
#endif
