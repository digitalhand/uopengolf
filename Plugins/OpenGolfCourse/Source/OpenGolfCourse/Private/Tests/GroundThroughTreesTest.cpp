// SPDX-License-Identifier: MIT
// The ground under a point is found through the trunk colliders of the area's trees, which the ball hits but which are
// not ground, and only through those: the area's other generated actors are the ground itself.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfTerrain.h"
#include "Tests/AutomationCommon.h"

namespace GroundThroughTreesTestDetail
{
    /** A block MiddleCm in plan, SizeM across and a metre deep, its top at TopCm, that blocks every trace. */
    AStaticMeshActor* AddBlock(UWorld& World, const FVector2D& MiddleCm, const FVector2D& SizeM, double TopCm)
    {
        const FTransform Transform(FRotator::ZeroRotator, FVector(MiddleCm, TopCm - 50.0), FVector(SizeM, 1));
        auto* Actor = World.SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Transform);
        UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
        Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        Mesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
        return Actor;
    }

    /** The height of the ground the area finds under Point, or NaN when it finds none. */
    double GroundZ(const AOpenGolfTerrainArea& Area, const FVector2D& Point)
    {
        FHitResult Hit;
        return Area.GroundHitAt(FVector(Point, 0), Hit, ECC_WorldStatic) ? Hit.ImpactPoint.Z : NAN;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGroundThroughTreesTest, "UOpenGolf.Course.Terrain.GroundThroughTrees",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGroundThroughTreesTest::RunTest(const FString& Parameters)
{
    using namespace GroundThroughTreesTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::Game))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    World.InitializeActorsForPlay(FURL());
    auto* Area = World.SpawnActor<AOpenGolfTerrainArea>();
    AddBlock(World, FVector2D::ZeroVector, FVector2D(60, 20), 0.0);
    AStaticMeshActor* Trunk = AddBlock(World, FVector2D(0, 0), FVector2D(1, 1), 300.0);
    Trunk->Tags.Add(AOpenGolfTerrainArea::TreeCollidersTag);
    AStaticMeshActor* Square = AddBlock(World, FVector2D(1000, 0), FVector2D(1, 1), 40.0);
    Area->GeneratedActors.Append({Trunk, Square});
    Wrapper.TickTestWorld(1.0f / 60.0f);

    TestEqual(TEXT("The ground is found under a tree's trunk"), GroundZ(*Area, FVector2D(0, 0)), 0.0, 0.01);
    TestEqual(TEXT("A generated ground square is ground"), GroundZ(*Area, FVector2D(1000, 0)), 40.0, 0.01);

    AStaticMeshActor* Planted = AddBlock(World, FVector2D(-1000, 0), FVector2D(1, 1), 300.0);
    Planted->Tags.Add(AOpenGolfTerrainArea::TreeCollidersTag);
    Area->GeneratedActors.Add(Planted);
    Wrapper.TickTestWorld(1.0f / 60.0f);
    TestEqual(TEXT("A tree the area gains later is looked through too"), GroundZ(*Area, FVector2D(-1000, 0)), 0.0, 0.01);
    Area->GeneratedActors.Remove(Trunk);
    TestEqual(TEXT("A trunk the area no longer owns is not"), GroundZ(*Area, FVector2D(0, 0)), 300.0, 0.01);
    Area->GeneratedActors.Add(Trunk);

    // A course has thousands of generated actors: the time a query takes with them, for comparison between builds.
    for (int32 I = 0; I < 4000; ++I)
        Area->GeneratedActors.Add(NewObject<AActor>(GetTransientPackage()));
    constexpr int32 Queries = 2000;
    const double Start = FPlatformTime::Seconds();
    for (int32 I = 0; I < Queries; ++I)
        GroundZ(*Area, FVector2D(I % 50, 0));
    AddInfo(FString::Printf(TEXT("GROUND_QUERY_US %.2f per query with %d generated actors"),
        (FPlatformTime::Seconds() - Start) * 1e6 / Queries, Area->GeneratedActors.Num()));
    TestEqual(TEXT("With them, the ground is still found under the trunk"), GroundZ(*Area, FVector2D(0, 0)), 0.0, 0.01);
    return true;
}

#endif
