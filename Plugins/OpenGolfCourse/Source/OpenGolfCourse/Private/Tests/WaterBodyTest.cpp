// SPDX-License-Identifier: MIT
// A water body on test ground with a hole in it: its outline, fitting its level to the banks, the water filling the hole
// (past an outline drawn small, and no further than the bank), the Water plugin lakes and zone that draw it, and its
// registration with the ball's water physics while playing.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayWater.h"
#include "OpenGolfAssetNames.h"
#include "OpenGolfOutline.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfWaterBody.h"
#include "EngineUtils.h"
#include "Tests/AutomationCommon.h"
#include "WaterBodyComponent.h"
#include "WaterBodyLakeActor.h"
#include "WaterMeshComponent.h"
#include "WaterSplineComponent.h"
#include "WaterZoneActor.h"

namespace WaterBodyTestDetail
{
    /** A block of ground: its middle in plan, its size in metres, its top at TopCm and a metre deep. */
    void AddBlock(UWorld& World, const FVector2D& MiddleCm, const FVector2D& SizeM, double TopCm)
    {
        const FTransform Transform(FRotator::ZeroRotator, FVector(MiddleCm, TopCm - 50.0), FVector(SizeM, 1));
        auto* Actor = World.SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Transform);
        UStaticMeshComponent* Ground = Actor->GetStaticMeshComponent();
        Ground->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
        Ground->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
    }

    /**
     * Ground with a hole 18 m square in it, centred on the origin, its floor 1.5 m down. The banks around it are at 0,
     * except to the east, a metre higher.
     */
    void AddHole(UWorld& World)
    {
        AddBlock(World, FVector2D(0, 0), FVector2D(40, 40), -150.0);
        AddBlock(World, FVector2D(-2950, 0), FVector2D(41, 100), 0.0);
        AddBlock(World, FVector2D(2950, 0), FVector2D(41, 100), 100.0);
        AddBlock(World, FVector2D(0, 2950), FVector2D(18, 41), 0.0);
        AddBlock(World, FVector2D(0, -2950), FVector2D(18, 41), 0.0);
    }

    /** A water body over a square HalfCm either side of the origin, with straight sides. */
    AOpenGolfWaterBody* AddPond(UWorld& World, double LevelCm, double HalfCm)
    {
        auto* Body = World.SpawnActor<AOpenGolfWaterBody>(FVector(0, 0, LevelCm), FRotator::ZeroRotator);
        const TArray<FVector> Corners = {{-HalfCm, -HalfCm, LevelCm}, {HalfCm, -HalfCm, LevelCm}, {HalfCm, HalfCm, LevelCm}, {-HalfCm, HalfCm, LevelCm}};
        Body->Outline->SetSplinePoints(Corners, ESplineCoordinateSpace::World, false);
        for (int32 I = 0; I < Corners.Num(); ++I)
            Body->Outline->SetSplinePointType(I, ESplinePointType::Linear, false);
        Body->Outline->UpdateSpline();
        return Body;
    }

    FBox2D EdgeBounds(const AOpenGolfWaterBody& Body)
    {
        FBox2D Box(ForceInit);
        for (const FOpenGolfWaterEdge& Edge : Body.GetFilledEdges())
            for (const FVector2D& Point : Edge.PointsCm)
                Box += Point;
        return Box;
    }

    /** The filled water reaches the hole's sides (9 m out) and runs on under the bank by about its skirt, no more. */
    bool FillsTheHole(const FBox2D& Box)
    {
        auto Within = [](double Value) { return FMath::Abs(Value) > 940.0 && FMath::Abs(Value) < 1100.0; };
        return Box.bIsValid && Within(Box.Min.X) && Within(Box.Max.X) && Within(Box.Min.Y) && Within(Box.Max.Y);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterBodyTest, "UOpenGolf.Course.Water.Body",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterBodyTest::RunTest(const FString& Parameters)
{
    using namespace WaterBodyTestDetail;
    TestEqual(TEXT("A water body's label"), OpenGolfAssetNames::WaterBodyLabel(TEXT("training pond")), FString(TEXT("Water_TrainingPond")));

    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    // Actors spawned from here are initialised as in play, so ending play reaches them.
    World.InitializeActorsForPlay(FURL());
    AddHole(World);
    Wrapper.TickTestWorld(1.0f / 60.0f);

    // Drawn on the banks a metre outside the hole, 20 m across.
    AOpenGolfWaterBody* Body = AddPond(World, 500.0, 1000.0);
    TestTrue(TEXT("A water body is tagged as water"), Body->ActorHasTag(AOpenGolfWaterBody::WaterTag));
    const TArray<FVector2D> Outline = Body->GetOutlineCm();
    TestEqual(TEXT("The outline encloses the square"), FMath::Abs(OpenGolfOutline::SignedArea(Outline)), 4.0e6, 4.0e6 * 0.001);

    // Fitting the level: just under the lowest bank, with the outline laid on the surface.
    Body->FitLevelToBanks();
    TestEqual(TEXT("The level sits the freeboard under the lowest bank"), Body->GetLevelCm(), -static_cast<double>(Body->FreeboardCm), 0.5);
    bool bPointsOnSurface = true;
    for (int32 I = 0; I < Body->Outline->GetNumberOfSplinePoints(); ++I)
        bPointsOnSurface &= FMath::IsNearlyEqual(Body->Outline->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::World).Z, Body->GetLevelCm(), 0.5);
    TestTrue(TEXT("Its points are laid on the surface"), bPointsOnSurface);
    TestEqual(TEXT("Fitting keeps the outline in plan"), FMath::Abs(OpenGolfOutline::SignedArea(Body->GetOutlineCm())), 4.0e6, 4.0e6 * 0.001);

    // The water fills the hole: its edge runs a metre on under the banks, and it is one body of water.
    TestTrue(TEXT("The surface was filled"), Body->IsFilled());
    TestEqual(TEXT("One body of water"), Body->GetFilledEdges().Num(), 1);
    const FBox2D Filled = EdgeBounds(*Body);
    AddInfo(FString::Printf(TEXT("Filled edge from (%.0f, %.0f) to (%.0f, %.0f) cm."), Filled.Min.X, Filled.Min.Y, Filled.Max.X, Filled.Max.Y));
    TestTrue(TEXT("It fills the hole and runs on a metre under the banks"), FillsTheHole(Filled));
    TestTrue(TEXT("It holds water over the hole"), Body->HoldsWaterAt(FVector2D(0, 0)));
    TestFalse(TEXT("Not over the banks beyond"), Body->HoldsWaterAt(FVector2D(1200, 0)));
    double EdgeArea = 0;
    for (const FOpenGolfWaterEdge& Edge : Body->GetFilledEdges())
        EdgeArea += OpenGolfOutline::SignedArea(Edge.PointsCm);

    // The Water plugin draws it: one lake per body of water, its spline the filled edge at the level, in a zone.
    if (TestEqual(TEXT("One lake draws each body of water"), Body->GetLakes().Num(), Body->GetFilledEdges().Num()) && Body->GetLakes().Num() > 0)
    {
        AWaterBodyLake* Lake = Body->GetLakes()[0];
        if (TestNotNull(TEXT("The lake exists"), Lake))
        {
            const UWaterSplineComponent* Spline = Lake->GetWaterSpline();
            const TArray<FVector2D>& Edge = Body->GetFilledEdges()[0].PointsCm;
            TestEqual(TEXT("Its spline has the edge's points"), Spline->GetNumberOfSplinePoints(), Edge.Num());
            bool bOnEdge = true, bLevel = true;
            TArray<FVector2D> Drawn;
            for (int32 I = 0; I < Spline->GetNumberOfSplinePoints(); ++I)
            {
                const FVector Point = Spline->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::World);
                Drawn.Add(FVector2D(Point));
                bLevel &= FMath::IsNearlyEqual(Point.Z, Body->GetLevelCm(), 0.5);
                bOnEdge &= Edge.ContainsByPredicate([&](const FVector2D& E) { return E.Equals(FVector2D(Point), 0.5); });
            }
            TestTrue(TEXT("On the filled edge"), bOnEdge);
            TestTrue(TEXT("At the level"), bLevel);
            TestTrue(TEXT("Anticlockwise, as the plugin fills it"), OpenGolfOutline::SignedArea(Drawn) > 0);
            const UWaterBodyComponent* Water = Lake->GetWaterBodyComponent();
            TestFalse(TEXT("It leaves the terrain to carve its own bed"), Water->bAffectsLandscape);
            TestNotNull(TEXT("It has a water material"), Water->GetWaterMaterial());
            TestNotNull(TEXT("And an underwater view"), Water->UnderwaterPostProcessMaterial.Get());
            TestTrue(TEXT("Its collision reaches the bed, to find a camera under the water"),
                Water->CurveSettings.ChannelDepth >= Body->GetLevelCm() - Body->GetFloorCm());
            Body->RebuildWater();
            TestTrue(TEXT("Rebuilding reuses the lake"), Body->GetLakes().Num() == 1 && Body->GetLakes()[0] == Lake);
        }
    }
    int32 Zones = 0;
    for (TActorIterator<AWaterZone> It(&World); It; ++It)
    {
        ++Zones;
        const FBox2D Covered(FVector2D(It->GetActorLocation()) - It->GetZoneExtent() / 2, FVector2D(It->GetActorLocation()) + It->GetZoneExtent() / 2);
        TestTrue(TEXT("The zone covers the water"), Covered.IsInside(Filled));
        const UWaterMeshComponent* Mesh = It->GetWaterMeshComponent();
        TestTrue(TEXT("A zone over lakes alone draws no far sea"), Mesh && !Mesh->FarDistanceMaterial && Mesh->FarDistanceMeshExtent == 0.0f);
    }
    TestEqual(TEXT("One water zone"), Zones, 1);

    // Drawn small in the middle of the hole, the water still fills all of it; deleting the pond deletes its lakes.
    {
        AOpenGolfWaterBody* Small = AddPond(World, Body->GetLevelCm(), 400.0);
        Small->RebuildWater();
        TestTrue(TEXT("An outline drawn small still fills the whole hole"), FillsTheHole(EdgeBounds(*Small)));
        const TWeakObjectPtr<AWaterBodyLake> SmallLake = Small->GetLakes().IsEmpty() ? nullptr : Small->GetLakes()[0].Get();
        TestTrue(TEXT("It has its own lake"), SmallLake.IsValid() && SmallLake.Get() != Body->GetLakes()[0]);
        Small->Destroy();
        TestTrue(TEXT("Deleted, its lake goes with it"), !SmallLake.IsValid() || SmallLake->IsActorBeingDestroyed());
    }

    // Its bed in a terrain area's metres: an area 10 m east of the origin and 1 m up.
    {
        auto* Area = World.SpawnActor<AOpenGolfTerrainArea>(FVector(1000, 0, 100), FRotator::ZeroRotator);
        Area->Definition = NewObject<UOpenGolfTerrainDefinition>(Area);
        const TArray<FOpenGolfWaterBed> Beds = AOpenGolfWaterBody::CollectBeds(*Area);
        if (TestEqual(TEXT("The level's one water body has a bed"), Beds.Num(), 1))
        {
            const FOpenGolfWaterBed& Bed = Beds[0];
            TestEqual(TEXT("At the level, in the area's metres"), Bed.LevelM, (Body->GetLevelCm() - 100.0) / 100.0, 1e-6);
            TestEqual(TEXT("With the body's depth"), Bed.DepthM, Body->BedDepthCm / 100.0, 1e-6);
            TestEqual(TEXT("And bank"), Bed.BankWidthM, Body->BankWidthCm / 100.0, 1e-6);
            TestTrue(TEXT("Its outline moved into the area's frame"), Bed.BoundsM.bIsValid &&
                Bed.BoundsM.Min.Equals(FVector2D(-20, -10), 0.01) && Bed.BoundsM.Max.Equals(FVector2D(0, 10), 0.01));
        }
        const FString Before = Body->BedFingerprint();
        TestFalse(TEXT("Natural bank requires opting in"), Body->bNaturalBank);
        Body->bNaturalBank = true;
        TestTrue(TEXT("The terrain bed receives the natural bank"), Body->MakeBed(*Area).bNaturalBank);
        TestNotEqual(TEXT("Changing the bank style triggers regeneration"), Body->BedFingerprint(), Before);
        Body->bNaturalBank = false;
        Body->BankWidthCm += 100.0f;
        TestNotEqual(TEXT("A changed bank changes the bed's fingerprint"), Body->BedFingerprint(), Before);
        Body->BankWidthCm -= 100.0f;
        Body->ShoreMinWidthCm = 100.0f;
        Body->ShoreMaxWidthCm = 400.0f;
        TestNotEqual(TEXT("A bare shore changes it too"), Body->BedFingerprint(), Before);
        if (const TArray<FOpenGolfWaterBed> Shored = AOpenGolfWaterBody::CollectBeds(*Area); Shored.Num() == 1)
            TestTrue(TEXT("And its widths reach the bed, in metres"),
                FMath::IsNearlyEqual(Shored[0].ShoreMinWidthM, 1.0) && FMath::IsNearlyEqual(Shored[0].ShoreMaxWidthM, 4.0));
        Body->ShoreMinWidthCm = Body->ShoreMaxWidthCm = 0.0f;
        TestEqual(TEXT("Without one it is as before"), Body->BedFingerprint(), Before);
        // A refined or edited outline can land inside the previously baked cut.
        Area->Definition->MinimumM = FVector2D(-50, -50);
        Area->Definition->MaximumM = FVector2D(50, 50);
        Area->Definition->WaterBeds = Beds;
        AOpenGolfWaterBody* Edited = AddPond(World, Body->GetLevelCm(), 900.0);
        Edited->bNaturalBank = true;
        Edited->FreeboardCm = 10.0f;
        Edited->FitLevelToBanks();
        TestEqual(TEXT("The natural bank fits the designed 100 cm ground above the old cut"), Edited->GetLevelCm(), 90.0, 0.01);
        // A natural bank's face is laid down from the level, which still sits the freeboard under the ground as designed;
        // the face runs its width from the waterline to the top of a bank the freeboard tall, and its edge stands the
        // face's height over the water.
        const FString Level = Edited->BedFingerprint();
        Edited->BankSlopeWidthCm = 30.0f;
        Edited->BankFaceMinCm = 3.0f;
        Edited->BankFaceMaxCm = 16.0f;
        TestNotEqual(TEXT("A face changes the bed's fingerprint"), Edited->BedFingerprint(), Level);
        const FOpenGolfWaterBed Sloped = Edited->MakeBed(*Area);
        TestEqual(TEXT("The face reaches the bed, in metres"), Sloped.BankSlopeWidthM, 0.3, 1e-6);
        TestEqual(TEXT("On a bank the freeboard tall"), Sloped.BankHeightM, 0.1, 1e-6);
        TestTrue(TEXT("So the bed has a face"), Sloped.BankCurvature() > 0 && Sloped.CrestReachM() > 0.3);
        TestEqual(TEXT("Its edge stands from the lowest face"), Sloped.EdgeHeightMinM, 0.03, 1e-6);
        TestEqual(TEXT("Up to the tallest"), Sloped.EdgeHeightMaxM, 0.16, 1e-6);
        const FString Face = Edited->BedFingerprint();
        Edited->FreeboardCm = 20.0f;
        TestNotEqual(TEXT("The freeboard shapes the face, so it changes the fingerprint too"), Edited->BedFingerprint(), Face);
        Edited->FreeboardCm = 10.0f;
        Edited->FitLevelToBanks();
        TestEqual(TEXT("The level still fits the designed ground"), Edited->GetLevelCm(), 90.0, 0.01);
        Edited->BankFaceMinCm = 20.0f;
        TestTrue(TEXT("Faces given the wrong way round are taken in order"),
            FMath::IsNearlyEqual(Edited->MakeBed(*Area).EdgeHeightMinM, 0.16, 1e-6) && FMath::IsNearlyEqual(Edited->MakeBed(*Area).EdgeHeightMaxM, 0.2, 1e-6));
        Edited->bNaturalBank = false;
        TestEqual(TEXT("Without a natural bank there is no face"), Edited->MakeBed(*Area).CrestReachM(), 0.0);
        Edited->Destroy();
        Area->Definition->MinimumM = FVector2D(100, 100);
        Area->Definition->MaximumM = FVector2D(200, 200);
        TestEqual(TEXT("Water off an area's terrain carves nothing in it"), AOpenGolfWaterBody::CollectBeds(*Area).Num(), 0);
        Area->Destroy();
    }

    // Playing, the ball's physics sees it; gone, it does not.
    UOpenFairwayWaterSubsystem* Water = World.GetSubsystem<UOpenFairwayWaterSubsystem>();
    if (TestNotNull(TEXT("Preview worlds have the water registry"), Water))
    {
        TestFalse(TEXT("Nothing is registered before play"), Water->HasVolumes());
        Body->DispatchBeginPlay();
        const FOpenFairwayWaterVolume* Volume = Water->VolumeAt(FVector(0, 0, 0));
        if (TestNotNull(TEXT("Playing, the water is registered"), Volume))
        {
            TestEqual(TEXT("At its level"), Volume->LevelCm, Body->GetLevelCm(), 0.01);
            TestEqual(TEXT("With its depth"), Volume->MaxDepthCm, static_cast<double>(Body->MaxDepthCm), 0.01);
            TestTrue(TEXT("Owned by the body"), Volume->Owner.Get() == Body);
            TestTrue(TEXT("Its outline is the filled water's edge"), Volume->OutlineCm == Body->GetFilledEdges()[0].PointsCm);
        }
        TestEqual(TEXT("One volume for each body of water"), Water->GetVolumes().Num(), Body->GetFilledEdges().Num());
        TestNull(TEXT("Beyond the edge is not its water"), Water->VolumeAt(FVector(1200, 0, Body->GetLevelCm() - 10.0)));
        // The edge runs on under the bank, but a ball there is on the ground above the level: dry. Into the hole, wet.
        const double Radius = 2.1335;
        TestFalse(TEXT("A ball on the bank inside the edge stays dry"),
            Water->FindEntry(FVector(-950, 0, Radius + 5.0), FVector(-950, 0, Radius), Radius).IsSet());
        TestTrue(TEXT("A ball dropping into the hole gets wet"),
            Water->FindEntry(FVector(0, 0, Body->GetLevelCm() + 50.0), FVector(0, 0, Body->GetLevelCm() - 50.0), Radius).IsSet());
        Body->Destroy();
        TestFalse(TEXT("Destroyed, it is gone from the registry"), Water->HasVolumes());
    }
    Wrapper.DestroyTestWorld(false);
    return true;
}

#endif
