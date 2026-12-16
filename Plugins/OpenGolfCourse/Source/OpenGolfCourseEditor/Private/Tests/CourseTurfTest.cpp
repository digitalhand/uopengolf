// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTerrainBuilder.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseTurfTest, "UOpenGolf.Course.Terrain.CourseTurf",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCourseTurfBuildingGroundTest, "UOpenGolf.Course.Terrain.CourseTurfBuildingGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace CourseTurfTestDetail
{
    // Three squares in a row: a round fairway with a tee pad in the first, nothing within reach of the other two.
    const FVector2D FairwayCenterM(30, 32);
    constexpr double FairwayRadiusM = 10;
    const FBox2D TeeM(FVector2D(28, 30), FVector2D(32, 34));

    UStaticMesh* EngineMesh(const TCHAR* Name)
    {
        return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Name, Name));
    }

    UOpenGolfSurfacePreset* Surface(EOpenFairwaySurface Kind, bool bKeepVegetationOff = false)
    {
        auto* Result = NewObject<UOpenGolfSurfacePreset>();
        Result->Surface = Kind;
        Result->bKeepVegetationOff = bKeepVegetationOff;
        return Result;
    }

    UOpenGolfTerrainDefinition* Course(UObject* Outer)
    {
        auto* D = NewObject<UOpenGolfTerrainDefinition>(Outer);
        D->DefaultSurface = Surface(EOpenFairwaySurface::Rough);
        D->MinimumM = FVector2D(0, 0);
        D->MaximumM = FVector2D(3 * UOpenGolfTerrainDefinition::SquareM, UOpenGolfTerrainDefinition::SquareM);
        FOpenGolfTerrainRegion Fairway;
        Fairway.Name = TEXT("fairway|1");
        Fairway.Surface = Surface(EOpenFairwaySurface::Fairway);
        for (int32 I = 0; I < 48; ++I)
            Fairway.OutlineM.Add(FairwayCenterM + FVector2D(FMath::Cos(2 * PI * I / 48), FMath::Sin(2 * PI * I / 48)) * FairwayRadiusM);
        FOpenGolfTerrainRegion Tee;
        Tee.Name = TEXT("tee|2");
        Tee.Surface = Surface(EOpenFairwaySurface::Fairway, true);
        Tee.OutlineM = {TeeM.Min, FVector2D(TeeM.Max.X, TeeM.Min.Y), TeeM.Max, FVector2D(TeeM.Min.X, TeeM.Max.Y)};
        D->Regions = {Fairway, Tee};
        return D;
    }

    /** Fairway blades in 1, 0.5 and 0.25 m tiles, each size its own engine mesh. */
    UOpenGolfVegetationPreset* FairwayBlades()
    {
        auto* P = NewObject<UOpenGolfVegetationPreset>();
        P->PlacementPattern = EOpenGolfPlacementPattern::Tiled;
        P->Surface = EOpenFairwaySurface::Fairway;
        P->BoundaryClearanceM = 0.3f;
        P->CullDistanceM = 10;
        const TCHAR* Meshes[] = {TEXT("Cube"), TEXT("Sphere"), TEXT("Cylinder")};
        for (int32 I = 0; I < 3; ++I)
        {
            FOpenGolfGrassTile Tile;
            Tile.SizeM = 1.0 / (1 << I);
            Tile.Meshes.Add(EngineMesh(Meshes[I]));
            P->Tiles.Add(Tile);
        }
        return P;
    }

    /** A level slab of Mesh (a cube by default) whose top is at Z = 0, under the whole course of a terrain area standing at OriginCm. */
    AStaticMeshActor* AddGround(UWorld& World, const UOpenGolfTerrainDefinition& D, const FVector& OriginCm, UStaticMesh* Mesh = nullptr)
    {
        const FVector2D Center = (D.MinimumM + D.MaximumM) * 0.5, Size = D.MaximumM - D.MinimumM;
        const FTransform Transform(FRotator::ZeroRotator, OriginCm + FVector(Center.X * 100, Center.Y * 100, -50), FVector(Size.X, Size.Y, 1));
        auto* Actor = World.SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Transform);
        Actor->GetStaticMeshComponent()->SetStaticMesh(Mesh ? Mesh : EngineMesh(TEXT("Cube")));
        Actor->GetStaticMeshComponent()->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
        return Actor;
    }

    TArray<AActor*> TurfInWorld(UWorld& World)
    {
        TArray<AActor*> Result;
        for (TActorIterator<AActor> It(&World); It; ++It)
            if (It->ActorHasTag(UOpenGolfTerrainBuilder::CourseTurfTag))
                Result.Add(*It);
        return Result;
    }

    int32 TurfInArea(const AOpenGolfTerrainArea& Area)
    {
        return Area.GeneratedActors.FilterByPredicate([](const AActor* Actor)
            { return IsValid(Actor) && Actor->ActorHasTag(UOpenGolfTerrainBuilder::CourseTurfTag); }).Num();
    }
} // namespace CourseTurfTestDetail

// Baked course turf: one actor per square with blades, owned and listed by the area as ground cover so the 3D grass
// switch hides it, clear of tee pads, replaced whole by a second bake, kept by a failed one, and removed on request.
bool FCourseTurfTest::RunTest(const FString& Parameters)
{
    using namespace CourseTurfTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    // Off the origin, so blades that lost their terrain transform would land off their square.
    const FVector OriginCm(5000, -3000, 0);
    auto* Area = World.SpawnActor<AOpenGolfTerrainArea>(OriginCm, FRotator::ZeroRotator);
    Area->Definition = Course(Area);
    AddGround(World, *Area->Definition, OriginCm);
    // The wrapper destroys the world when the test ends. One tick lets the ground answer scene queries.
    Wrapper.TickTestWorld(1.0f / 60.0f);

    UOpenGolfVegetationPreset* Blades = FairwayBlades();
    // The cube's own material is swapped for the course's.
    UMaterialInterface* Shared = EngineMesh(TEXT("Cube"))->GetMaterial(0);
    UMaterialInterface* CourseMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
    const TMap<UMaterialInterface*, UMaterialInterface*> Remap = {{Shared, CourseMaterial}};
    int32 Instances = 0, Actors = 0;
    FString Error;
    if (!TestTrue(TEXT("Course turf is placed"), UOpenGolfTerrainBuilder::PlaceCourseTurf(Area, {Blades}, Remap, TEXT("Terrain/CourseTurf"),
            Instances, Actors, Error)))
    {
        AddError(Error);
        return false;
    }
    TestEqual(TEXT("Only the square with play gets an actor"), Actors, 1);
    TestTrue(FString::Printf(TEXT("The fairway is covered (%d blades)"), Instances), Instances > 200);
    const TArray<AActor*> Turf = TurfInWorld(World);
    TestEqual(TEXT("The world holds the placed actors"), Turf.Num(), Actors);
    TestEqual(TEXT("The area lists them"), TurfInArea(*Area), Actors);

    int32 Counted = 0, OnTee = 0, OutsideSquare = 0, Remapped = 0, Components = 0;
    const FBox2D Square = FBox2D(FVector2D(0, 0), FVector2D(UOpenGolfTerrainDefinition::SquareM)).ExpandBy(0.01);
    for (const AActor* Actor : Turf)
    {
        TestEqual(TEXT("The area owns the turf"), Actor->GetOwner(), static_cast<AActor*>(Area));
        TestTrue(TEXT("The turf is ground cover, hidden by the 3D grass switch"), Actor->ActorHasTag(AOpenGolfTerrainArea::VegetationTag));
        TestTrue(TEXT("The turf is generated"), Actor->ActorHasTag(AOpenGolfTerrainArea::GeneratedTag));
        TestEqual(TEXT("The turf is labelled by its square"), Actor->GetActorLabel(), FString(TEXT("CourseTurf_Tile_0_0")));
        TArray<UInstancedStaticMeshComponent*> Grass;
        Actor->GetComponents(Grass);
        for (const UInstancedStaticMeshComponent* Component : Grass)
        {
            ++Components;
            TestEqual(TEXT("Blades are attached to the actor's root"), Component->GetAttachParent(), Actor->GetRootComponent());
            TestEqual(TEXT("Blades never collide"), Component->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
            TestFalse(TEXT("Blades cast no shadow"), Component->CastShadow);
            // Millions of blades must not each become a distance-field object or a ray-tracing instance.
            TestFalse(TEXT("Blades stay out of distance-field lighting"), Component->bAffectDistanceFieldLighting);
            TestFalse(TEXT("Blades stay out of ray tracing"), Component->bVisibleInRayTracing);
            if (Component->GetStaticMesh() == EngineMesh(TEXT("Cube")))
                Remapped += Component->GetMaterial(0) == CourseMaterial;
            for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
            {
                FTransform Transform;
                Component->GetInstanceTransform(I, Transform, true);
                const FVector2D XY = FVector2D(Area->GetActorTransform().InverseTransformPosition(Transform.GetLocation())) / 100;
                ++Counted;
                OnTee += TeeM.IsInside(XY);
                OutsideSquare += !Square.IsInside(XY);
            }
        }
    }
    TestEqual(TEXT("One component per tile mesh"), Components, 3);
    TestEqual(TEXT("Every placed blade is in a component"), Counted, Instances);
    TestEqual(TEXT("No blade stands on the tee pad"), OnTee, 0);
    TestEqual(TEXT("Every blade stands in its actor's square"), OutsideSquare, 0);
    TestEqual(TEXT("The shared material is swapped for the course's"), Remapped, 1);

    // A second bake replaces the first.
    int32 Again = 0, AgainActors = 0;
    TestTrue(TEXT("Course turf is placed again"), UOpenGolfTerrainBuilder::PlaceCourseTurf(Area, {Blades}, Remap, TEXT("Terrain/CourseTurf"),
        Again, AgainActors, Error));
    TestEqual(TEXT("Placing again gives the same blades"), Again, Instances);
    TestEqual(TEXT("Placing again leaves no duplicate actors"), TurfInWorld(World).Num(), AgainActors);
    TestEqual(TEXT("The area lists only the new actors"), TurfInArea(*Area), AgainActors);

    // A failed bake keeps what was there.
    auto* Broken = NewObject<UOpenGolfVegetationPreset>();
    Broken->Surface = EOpenFairwaySurface::Fairway;
    Broken->Meshes.Add(EngineMesh(TEXT("Cube")));
    Broken->MinimumDistanceFromPlayM = -1;
    int32 Failed = 0, FailedActors = 0;
    TestFalse(TEXT("A preset that can't be scattered fails the bake"),
        UOpenGolfTerrainBuilder::PlaceCourseTurf(Area, {Blades, Broken}, Remap, TEXT("Terrain/CourseTurf"), Failed, FailedActors, Error));
    TestFalse(TEXT("It says why"), Error.IsEmpty());
    TestEqual(TEXT("A failed bake places nothing"), FailedActors, 0);
    TestEqual(TEXT("A failed bake keeps the previous turf"), TurfInWorld(World).Num(), AgainActors);
    TestEqual(TEXT("And the area still lists it"), TurfInArea(*Area), AgainActors);

    // A course whose ground answers no trace places nothing, and says so rather than replacing turf with nothing.
    auto* Floating = World.SpawnActor<AOpenGolfTerrainArea>(OriginCm + FVector(100000, 0, 0), FRotator::ZeroRotator);
    Floating->Definition = Course(Floating);
    int32 Ungrounded = 0, UngroundedActors = 0;
    TestFalse(TEXT("A course with no ground fails the bake"), UOpenGolfTerrainBuilder::PlaceCourseTurf(Floating, {Blades}, Remap,
        TEXT("Terrain/CourseTurf"), Ungrounded, UngroundedActors, Error));
    TestTrue(TEXT("It says the blades found no ground"), Error.Contains(TEXT("ground")));
    TestEqual(TEXT("It places no actors"), UngroundedActors, 0);
    TestEqual(TEXT("The other area's turf is untouched"), TurfInWorld(World).Num(), AgainActors);

    TestEqual(TEXT("Removing returns the actors removed"), UOpenGolfTerrainBuilder::RemoveCourseTurf(Area), AgainActors);
    TestEqual(TEXT("No turf is left in the world"), TurfInWorld(World).Num(), 0);
    TestEqual(TEXT("No turf is left in the area's list"), TurfInArea(*Area), 0);
    TestEqual(TEXT("Removing again removes nothing"), UOpenGolfTerrainBuilder::RemoveCourseTurf(Area), 0);
    return true;
}

// Ground whose mesh is still building when the bake starts, as a map's squares are when it opens on a cold cache, still
// takes its blades. The build finishes on a worker, but its components get their collision only when the game thread
// finishes the mesh; a bake that holds the game thread without doing so traces through that ground.
bool FCourseTurfBuildingGroundTest::RunTest(const FString& Parameters)
{
    using namespace CourseTurfTestDetail;
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    // The ground stands on its mesh, as a map's squares do when it opens; then the mesh builds again.
    UStaticMesh* Building = DuplicateObject<UStaticMesh>(EngineMesh(TEXT("Cube")), GetTransientPackage());
    const FVector OriginCm(5000, -3000, 0);
    auto* Area = World.SpawnActor<AOpenGolfTerrainArea>(OriginCm, FRotator::ZeroRotator);
    Area->Definition = Course(Area);
    UStaticMeshComponent* Ground = AddGround(World, *Area->Definition, OriginCm, Building)->GetStaticMeshComponent();
    Wrapper.TickTestWorld(1.0f / 60.0f);
    Building->Build();
    // As in a map just opened: a component whose mesh is building has no collision yet.
    Ground->RecreatePhysicsState();
    if (!TestTrue(TEXT("The ground's mesh is still building"), Building->IsCompiling()) ||
        !TestFalse(TEXT("The ground has no collision while it builds"), Ground->GetBodyInstance()->IsValidBodyInstance()))
        return false;

    int32 Instances = 0, Actors = 0;
    FString Error;
    const bool bPlaced = UOpenGolfTerrainBuilder::PlaceCourseTurf(Area, {FairwayBlades()}, {}, TEXT("Terrain/CourseTurf"), Instances,
        Actors, Error);
    if (!TestTrue(TEXT("Course turf is placed on ground still building"), bPlaced))
        AddError(Error);
    TestEqual(TEXT("The square with play gets its actor"), Actors, 1);
    TestTrue(FString::Printf(TEXT("The fairway is covered (%d blades)"), Instances), Instances > 200);
    return true;
}
#endif
