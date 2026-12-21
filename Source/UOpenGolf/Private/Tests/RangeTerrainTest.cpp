// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RangeTestMap.h"
#include "FileHelpers.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "OpenGolfTerrain.h"
#include "OpenFairwayBall.h"
#include "OpenFairwayPhysicalMaterial.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfRange.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRangeTerrainContactTest, "UOpenGolf.Range.Terrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRangeTerrainContactTest::RunTest(const FString& Parameters)
{
    if (!FEditorFileUtils::LoadMap(GetRangeTestMap(), false, true))
        return false;
    UWorld* World = GEditor->GetEditorWorldContext().World();
    AOpenGolfTerrainArea* Area = nullptr;
    for (TActorIterator<AOpenGolfTerrainArea> It(World); It; ++It)
        Area = *It;
    if (!TestNotNull(TEXT("Saved range has a terrain area"), Area))
        return false;
    TActorIterator<AUOpenGolfRange> Range(World);
    if (!TestTrue(TEXT("Saved map has a range"), bool(Range)))
        return false;
    if (TestTrue(TEXT("Saved range has an assigned mowing collection"), Range->TurfMowing != nullptr))
    {
        FLinearColor Direction;
        const FVector Expected = (Range->GetTargetLineEnd() - Range->GetTeeLocation()).GetSafeNormal2D();
        auto* Collection = World->GetParameterCollectionInstance(Range->TurfMowing);
        if (TestTrue(TEXT("Mowing direction is available before Play"),
                Collection->GetVectorParameterValue(TEXT("MowingDirection"), Direction)))
            TestTrue(TEXT("Editor mowing follows the line of play"),
                FVector(Direction.R, Direction.G, 0).Equals(Expected, 0.001));
    }
    FVector2D BunkerCenter = FVector2D::ZeroVector;
    if (!TestTrue(TEXT("Saved range has a bunker probe inside its sand outline"), Area->Definition && FindRangeBunkerCenter(*Area->Definition, BunkerCenter)))
        return false;
    struct FProbe
    {
        FVector2D Position;
        EOpenFairwaySurface Surface;
    };
    const FVector2D Tee = FVector2D(Area->GetActorTransform().InverseTransformPosition(Range->GetTeeLocation())) / 100;
    const FVector2D Cup = FVector2D(Area->GetActorTransform().InverseTransformPosition(Range->GetCupLocation())) / 100;
    TArray<FProbe> Probes = {{Tee, EOpenFairwaySurface::Fairway}, {Cup, EOpenFairwaySurface::Green}, {BunkerCenter, EOpenFairwaySurface::Sand}};
    // And a grid over the range's fairway and the putting green, wherever one surface reaches half a metre each way. Its
    // lines run along the ground squares' seams too. The hills round the range are no part of it.
    const FVector2D DownRange = FVector2D(Area->GetActorTransform().InverseTransformPosition(Range->GetTargetLineEnd())) / 100;
    auto RegionAt = [Area](EOpenFairwaySurface Surface, FVector2D Point)
    {
        return Area->Definition->Regions.FindByPredicate([Surface, Point](const FOpenGolfTerrainRegion& Region)
            { return Region.Surface && Region.Surface->Surface == Surface && UOpenGolfTerrainDefinition::Contains(Region.OutlineM, Point); });
    };
    const FOpenGolfTerrainRegion* Fairway = RegionAt(EOpenFairwaySurface::Fairway, FMath::Lerp(Tee, DownRange, .5));
    const FOpenGolfTerrainRegion* PuttingGreen = RegionAt(EOpenFairwaySurface::Green, Cup);
    if (!TestNotNull(TEXT("The range has a fairway"), Fairway) || !TestNotNull(TEXT("The putting green has an outline"), PuttingGreen))
        return false;
    TSet<EOpenFairwaySurface> Seen;
    for (double X = -40; X <= 264; X += 8)
        for (double Y = -64; Y <= 80; Y += 8)
        {
            const FVector2D Point = FVector2D(FMath::GridSnap(Tee.X, 8.), FMath::GridSnap(Tee.Y, 8.)) + FVector2D(X, Y);
            const UOpenGolfSurfacePreset* Surface = Area->Definition->SurfaceAt(Point);
            bool bOneSurface = Surface != nullptr;
            for (const FVector2D& Side : {FVector2D(.5, 0), FVector2D(-.5, 0), FVector2D(0, .5), FVector2D(0, -.5)})
                bOneSurface = bOneSurface && Area->Definition->SurfaceAt(Point + Side) == Surface;
            if (!bOneSurface || !(UOpenGolfTerrainDefinition::Contains(Fairway->OutlineM, Point) ||
                    UOpenGolfTerrainDefinition::Contains(PuttingGreen->OutlineM, Point)))
                continue;
            Probes.Add({Point, Surface->Surface});
            Seen.Add(Surface->Surface);
        }
    TestTrue(FString::Printf(TEXT("The grid covers the range (%d probes)"), Probes.Num()), Probes.Num() > 250);
    TestTrue(TEXT("The grid meets fairway, green and rough"),
        Seen.Contains(EOpenFairwaySurface::Fairway) && Seen.Contains(EOpenFairwaySurface::Green) && Seen.Contains(EOpenFairwaySurface::Rough));
    double Widest = 0;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(RangeTerrainContact), false);
    Query.bReturnPhysicalMaterial = true;
    for (const auto& Probe : Probes)
    {
        // Swept through the ground's own height: the range falls more than 10 m from its tee.
        const double Expected = Area->Definition->HeightAt(Probe.Position) * 100 + Area->GetActorLocation().Z;
        const FVector Position = Area->GetActorTransform().TransformPosition(FVector(Probe.Position.X * 100, Probe.Position.Y * 100, 0)) * FVector(1, 1, 0) +
            FVector(0, 0, Expected);
        FHitResult Hit;
        const FString Label = Probe.Position.ToString();
        if (!TestTrue(Label + TEXT(" ball sphere hits ground"), World->SweepSingleByChannel(Hit,
                                                                    Position + FVector(0, 0, 1000), Position - FVector(0, 0, 1000), FQuat::Identity,
                                                                    AUOpenGolfBall::ContactChannel, FCollisionShape::MakeSphere(2.135f), Query)))
            continue;
        // A course's own trees can stand on the grid.
        if (AOpenFairwayBall::IsObstacle(Hit.GetComponent()))
            continue;
        const auto* Physical = Cast<UOpenFairwayPhysicalMaterial>(Hit.PhysMaterial.Get());
        if (TestNotNull(Label + TEXT(" physical material"), Physical))
            TestTrue(Label + TEXT(" correct surface"), Physical->Surface == Probe.Surface);
        // The ground mesh is flat between its points, the sampled height curved: 4 cm where the range falls away at its end.
        const double ToleranceCm = Probe.Surface == EOpenFairwaySurface::Rough ? 10 : 4;
        if (!TestTrue(Label + TEXT(" contact matches sampled height"), FMath::Abs(Hit.ImpactPoint.Z - Expected) < ToleranceCm))
            AddInfo(FString::Printf(TEXT("%s: contact %.1f cm off the sampled height, on %s"), *Label, Hit.ImpactPoint.Z - Expected,
                *GetNameSafe(Hit.GetComponent())));
        Widest = FMath::Max(Widest, FMath::Abs(Hit.ImpactPoint.Z - Expected));
        TestTrue(Label + TEXT(" upward contact normal"), Hit.ImpactNormal.Z > 0.95);
    }
    AddInfo(FString::Printf(TEXT("%d probes; widest height difference %.3f cm"), Probes.Num(), Widest));
    int32 Instances = 0, Trees = 0, Colliders = 0, Canopies = 0;
    for (AActor* Actor : Area->GeneratedActors)
    {
        if (!IsValid(Actor))
            continue;
        const bool bGround = Actor->ActorHasTag(AOpenGolfTerrainArea::VegetationTag);
        const bool bTrees = Actor->ActorHasTag(AOpenGolfTerrainArea::TreesTag);
        const bool bColliders = Actor->ActorHasTag(AOpenGolfTerrainArea::TreeCollidersTag);
        TArray<UInstancedStaticMeshComponent*> Components;
        Actor->GetComponents(Components);
        for (auto* Component : Components)
        {
            if (bGround || bTrees)
            {
                (bGround ? Instances : Trees) += Component->GetInstanceCount();
                TestTrue(TEXT("Grass and tree meshes do not collide with the ball"), Component->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
            }
            else if (bColliders)
            {
                Colliders += Component->GetInstanceCount();
                TestTrue(TEXT("Trunk colliders are ball obstacles"), AOpenFairwayBall::IsObstacle(Component));
                TestTrue(TEXT("Trunk colliders block the ball's channel"), Component->GetCollisionResponseToChannel(AUOpenGolfBall::ContactChannel) == ECR_Block);
                TestFalse(TEXT("Trunk colliders are hidden"), Component->IsVisible());
            }
            else if (Actor->ActorHasTag(AOpenGolfTerrainArea::TreeCanopyTag))
            {
                Canopies += Component->GetInstanceCount();
                TestTrue(TEXT("Canopy volumes are ball canopy"), AOpenFairwayBall::IsCanopy(Component));
                TestEqual(TEXT("Canopy volumes overlap the ball's channel, never block it"),
                    Component->GetCollisionResponseToChannel(AUOpenGolfBall::ContactChannel), ECR_Overlap);
                TestFalse(TEXT("Canopy volumes are hidden"), Component->IsVisible());
            }
        }
    }
    TestTrue(TEXT("Saved range contains baked vegetation"), Instances > 100);
    TestEqual(TEXT("Every tree has one trunk collider"), Colliders, Trees);
    // A vegetation rebuild from presets without a canopy mesh once dropped these silently.
    TestEqual(TEXT("Every tree has one canopy volume"), Canopies, Trees);
    AddInfo(FString::Printf(TEXT("Baked vegetation instances: %d; trees: %d; trunk colliders: %d; canopy volumes: %d"), Instances, Trees, Colliders, Canopies));

    // The ball's channel (Config/DefaultEngine.ini) answers like Visibility: ground and trunks block it, canopy
    // volumes overlap it, so the ball's sweeps and probes pass through them; 3D UI never stops the ball.
    const TPair<FName, ECollisionResponse> Profiles[] = {{UCollisionProfile::BlockAll_ProfileName, ECR_Block},
        {TEXT("OverlapAll"), ECR_Overlap}, {UCollisionProfile::NoCollision_ProfileName, ECR_Ignore}, {TEXT("UI"), ECR_Ignore}};
    for (const auto& [Name, Expected] : Profiles)
    {
        FCollisionResponseTemplate Template;
        if (TestTrue(Name.ToString() + TEXT(" profile exists"), UCollisionProfile::Get()->GetProfileTemplate(Name, Template)))
            TestEqual(Name.ToString() + TEXT(" answers the ball's channel"), Template.ResponseToChannels.GetResponse(AUOpenGolfBall::ContactChannel), Expected);
    }
    return true;
}
#endif
