// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Hole/OpenGolfCupComponent.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfFlagstickComponent.h"
#include "OpenGolfTerrain.h"
#include "Tests/AutomationCommon.h"
#include "UOpenGolfRange.h"

namespace PracticeRangeTestDetail
{
    const FVector Green(-1600, 5600, 0);
    /** A map whose tee pad, 20 x 60 m, ends 26 m from the cup. */
    AOpenGolfTerrainArea* SpawnTerrain(UWorld& World)
    {
        auto* Definition = NewObject<UOpenGolfTerrainDefinition>();
        Definition->DefaultSurface = NewObject<UOpenGolfSurfacePreset>();
        auto* Tee = NewObject<UOpenGolfSurfacePreset>();
        Tee->Surface = EOpenFairwaySurface::Fairway;
        Tee->bKeepVegetationOff = true;
        FOpenGolfTerrainRegion Region;
        Region.Surface = Tee;
        Region.OutlineM = {{-10, -30}, {10, -30}, {10, 40}, {-10, 40}};
        Definition->Regions.Add(Region);
        auto* Area = World.SpawnActor<AOpenGolfTerrainArea>();
        Area->Definition = Definition;
        return Area;
    }

    int32 Flags(UWorld& World)
    {
        int32 Count = 0;
        for (TActorIterator<AActor> It(&World); It; ++It)
            Count += It->FindComponentByClass<UOpenGolfFlagstickComponent>() ? 1 : 0;
        return Count;
    }

    /** A range in play: its flag on the putting green when TargetLineM is set, else 240 m down the target line. */
    AUOpenGolfRange* SpawnRange(UWorld& World, float TargetLineM, UMaterialParameterCollection* Mowing)
    {
        auto* Range = World.SpawnActor<AUOpenGolfRange>();
        Range->Terrain = SpawnTerrain(World);
        Range->TargetLineM = TargetLineM;
        Range->TurfMowing = Mowing;
        Range->BuildDefaultLayout();
        Range->GetFlagstick()->SetWorldLocation(TargetLineM > 0 ? Green : FVector(24000, 0, 0));
        Range->DispatchBeginPlay();
        return Range;
    }
} // namespace PracticeRangeTestDetail

// A practice range's own flag stands on its putting green, so the range is open until a game places a target.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPracticeRangeFlagsTest, "UOpenGolf.Range.Practice.Flags",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPracticeRangeFlagsTest::RunTest(const FString& Parameters)
{
    using namespace PracticeRangeTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::Game))
        return false;
    UWorld& World = *Wrapper.GetTestWorld();
    auto* Mowing = NewObject<UMaterialParameterCollection>(GetTransientPackage());
    FCollectionVectorParameter Direction;
    Direction.ParameterName = TEXT("MowingDirection");
    Mowing->VectorParameters.Add(Direction);
    AUOpenGolfRange* Range = SpawnRange(World, 240, Mowing);

    TestTrue(TEXT("The flag stands on the putting green"), Range->GetCupLocation().Equals(Green, .1));
    TestTrue(TEXT("The target line runs straight down the range"), Range->GetTargetLineEnd().Equals(FVector(24000, 0, 0), .1));
    FLinearColor Mown(0, 0, 0, 0);
    World.GetParameterCollectionInstance(Mowing)->GetVectorParameterValue(TEXT("MowingDirection"), Mown);
    TestTrue(TEXT("The range is mown along the target line, not toward the green"), FVector2D(Mown.R, Mown.G).Equals(FVector2D(1, 0), 1e-3));

    TestNull(TEXT("No cup is in play from the tee"), Range->GetCupInPlay(FVector::ZeroVector));
    TestNull(TEXT("No cup is in play out on the range"), Range->GetCupInPlay(FVector(20000, 1000, 0)));
    TestNull(TEXT("The tee's near end still plays down the range"), Range->GetCupInPlay(FVector(0, 3900, 0)));
    TestNotNull(TEXT("The putting cup is in play on its green"), Range->GetCupInPlay(Green + FVector(900, 300, 0)));
    TestNotNull(TEXT("...and for a chip from beside it"), Range->GetCupInPlay(FVector(0, 4100, 0)));
    TestNull(TEXT("...but not from over 30 yd"), Range->GetCupInPlay(Green + FVector(-2800, 0, 0)));

    const FVector Target(9144, 0, 0);
    Range->PlaceTarget({Target, FVector::UpVector});
    TestEqual(TEXT("A game's target has a flag of its own"), Flags(World), 2);
    TestTrue(TEXT("The game plays to its target"), Range->GetCupLocation().Equals(Target, .1) &&
        Range->GetFlagstick()->GetComponentLocation().Equals(Target, .1));
    TestTrue(TEXT("The target is in play from the tee"), Range->GetCupInPlay(FVector::ZeroVector) == Range->GetCup());
    TestTrue(TEXT("The green keeps its cup"), Range->GetOriginalCup().Position.Equals(Green, .1));
    Range->PlaceTarget({Target * 2, FVector::UpVector});
    TestEqual(TEXT("Moving the target adds no flag"), Flags(World), 2);
    TestTrue(TEXT("The target moved"), Range->GetCupLocation().Equals(Target * 2, .1));

    Range->ClearTarget();
    TestEqual(TEXT("Leaving the game takes its flag away"), Flags(World), 1);
    TestTrue(TEXT("The flag on the green never moved"), Range->GetFlagstick()->GetComponentLocation().Equals(Green, .1) &&
        Range->GetCupLocation().Equals(Green, .1));
    TestNull(TEXT("The range is open again"), Range->GetCupInPlay(FVector::ZeroVector));
    Wrapper.DestroyTestWorld(false);
    return true;
}

// A map whose flag ends its hole plays to that one flag, and a game moves it and puts it back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPracticeRangeSingleFlagTest, "UOpenGolf.Range.Practice.SingleFlag",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPracticeRangeSingleFlagTest::RunTest(const FString& Parameters)
{
    using namespace PracticeRangeTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::Game))
        return false;
    UWorld& World = *Wrapper.GetTestWorld();
    AUOpenGolfRange* Range = SpawnRange(World, 0, nullptr);
    const FVector Flag(24000, 0, 0), Target(9144, 0, 0);
    TestTrue(TEXT("The target line ends at the flag"), Range->GetTargetLineEnd().Equals(Flag, .1));
    TestTrue(TEXT("The flag's cup is in play from anywhere"), Range->GetCupInPlay(FVector::ZeroVector) == Range->GetCup());
    Range->PlaceTarget({Target, FVector::UpVector});
    TestEqual(TEXT("A game uses the same flag"), Flags(World), 1);
    TestTrue(TEXT("The game moves it"), Range->GetCupLocation().Equals(Target, .1));
    TestTrue(TEXT("The target line stays the hole's"), Range->GetTargetLineEnd().Equals(Flag, .1));
    Range->ClearTarget();
    TestTrue(TEXT("Leaving the game puts it back"), Range->GetFlagstick()->GetComponentLocation().Equals(Flag, .1));
    Wrapper.DestroyTestWorld(false);
    return true;
}
#endif
