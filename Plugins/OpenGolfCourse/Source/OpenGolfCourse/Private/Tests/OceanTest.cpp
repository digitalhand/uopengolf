// SPDX-License-Identifier: MIT
// The sea beside a course (AOpenGolfOcean): the Water plugin ocean it fits to the land, its onshore swell, and the Water
// Zone that holds it and draws the far sea beyond. The plugin only ever triangulates the finished, straight outline.
// Rebuilding keeps the ocean; deleting the sea deletes it.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GerstnerWaterWaves.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "OpenGolfOcean.h"
#include "Tests/AutomationCommon.h"
#include "WaterBodyComponent.h"
#include "WaterBodyOceanActor.h"
#include "WaterMeshComponent.h"
#include "WaterSplineComponent.h"
#include "WaterZoneActor.h"

namespace OceanTest
{
    /** The Water plugin's warnings while it is attached to the log. */
    struct FWaterWarnings : FOutputDevice
    {
        FCriticalSection Lock;
        TArray<FString> Lines;
        virtual bool CanBeUsedOnAnyThread() const override { return true; }
        virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
        virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type Verbosity, const FName& Category) override
        {
            if (Category == TEXT("LogWater") && Verbosity <= ELogVerbosity::Warning)
            {
                FScopeLock Scope(&Lock);
                Lines.Add(Text);
            }
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOceanTest, "UOpenGolf.Course.Water.Ocean",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOceanTest::RunTest(const FString& Parameters)
{
    FTestWorldWrapper Wrapper;
    if (!Wrapper.CreateTestWorld(EWorldType::EditorPreview))
    {
        Wrapper.ForwardErrorMessages(this);
        return false;
    }
    UWorld& World = *Wrapper.GetTestWorld();
    World.InitializeActorsForPlay(FURL());

    // A 400 m zone: land on its west side with a headland, the sea to the east, the level 50 m under the datum, and the
    // swell running west, ashore.
    const FVector2D ZoneMin(-20000, -20000), ZoneMax(20000, 20000);
    const TArray<FVector2D> Land = {{-19800, -19800}, {0, -19800}, {6000, 0}, {0, 19800}, {-19800, 19800}};
    auto* Sea = World.SpawnActor<AOpenGolfOcean>();
    Sea->SetShore(Land, ZoneMin, ZoneMax, -5000, 180);
    TestTrue(TEXT("The sea is tagged as the ocean"), Sea->ActorHasTag(AOpenGolfOcean::OceanTag));
    AWaterBodyOcean* Ocean = Sea->GetOcean();
    if (!TestNotNull(TEXT("The Water plugin draws the sea"), Ocean))
        return false;
    TestEqual(TEXT("At the level"), Ocean->GetActorLocation().Z, -5000.0, 0.5);

    const UWaterSplineComponent* Spline = Ocean->GetWaterSpline();
    TestEqual(TEXT("Its island is the land's outline"), Spline->GetNumberOfSplinePoints(), Land.Num());
    bool bOnLand = true;
    for (int32 I = 0; I < Spline->GetNumberOfSplinePoints(); ++I)
    {
        const FVector Point = Spline->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::World);
        bOnLand &= Land.ContainsByPredicate([&](const FVector2D& L) { return L.Equals(FVector2D(Point), 0.5); }) &&
            FMath::IsNearlyEqual(Point.Z, -5000.0, 0.5);
    }
    TestTrue(TEXT("Each island point is a land point at the level"), bOnLand);

    const UWaterBodyComponent* Body = Ocean->GetWaterBodyComponent();
    TestFalse(TEXT("It leaves the terrain alone"), Body->bAffectsLandscape);
    TestEqual(TEXT("The sea is out of play: nothing collides with it"), Body->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
    TestNotNull(TEXT("It has an ocean surface"), Body->GetWaterMaterial());
    const FBox Bounds = Body->Bounds.GetBox();
    TestTrue(TEXT("It fills the zone"), FVector2D(Bounds.GetSize()).Equals(ZoneMax - ZoneMin, 1.0) &&
        FVector2D(Bounds.GetCenter()).Equals((ZoneMin + ZoneMax) / 2, 1.0));

    const auto* Waves = Cast<UGerstnerWaterWaves>(Ocean->GetWaterWaves());
    const auto* Generator = Waves ? Cast<UGerstnerWaterWaveGeneratorSimple>(Waves->GerstnerWaveGenerator) : nullptr;
    if (TestNotNull(TEXT("It has its own Gerstner swell"), Generator))
    {
        TestEqual(TEXT("With the swell's wave trains"), Waves->GetGerstnerWaves().Num(), Sea->Swell.Waves);
        TestEqual(TEXT("Running ashore"), double(FRotator::NormalizeAxis(Generator->WindAngleDeg)), 180.0, 0.01);
        TestEqual(TEXT("Up to the largest amplitude"), double(Generator->MaxAmplitude), double(Sea->Swell.MaxAmplitudeCm), 0.001);
        TestEqual(TEXT("Over the longest wavelength"), double(Generator->MaxWavelength), double(Sea->Swell.MaxWavelengthCm), 0.001);
    }

    int32 Zones = 0;
    for (TActorIterator<AWaterZone> It(&World); It; ++It)
    {
        ++Zones;
        const FVector2D Middle(It->GetActorLocation());
        TestTrue(TEXT("The zone is the ocean's"), It->GetZoneExtent().Equals(ZoneMax - ZoneMin, 1.0) &&
            Middle.Equals((ZoneMin + ZoneMax) / 2, 1.0));
        const UWaterMeshComponent* Mesh = It->GetWaterMeshComponent();
        TestTrue(TEXT("It draws the far sea past its edge"), Mesh && Mesh->FarDistanceMaterial && Mesh->FarDistanceMeshExtent == Sea->FarExtentCm);
    }
    TestEqual(TEXT("One water zone"), Zones, 1);

    // A coast that steps 6 m beside a 250 m straight. Drawn as a curve through its points, as a fresh spline is, it loops
    // at the step, and the plugin fails to triangulate it; it must only ever see the finished, straight outline. The
    // plugin builds no mesh without a renderer (ue.ps1 Test -Rendered).
    if (FApp::CanEverRender())
    {
        const TArray<FVector2D> Stepped = {{-19800, -19800}, {5000, -19800}, {5000, -19200}, {6000, 0}, {0, 19800}, {-19800, 19800}};
        OceanTest::FWaterWarnings Warnings;
        GLog->AddOutputDevice(&Warnings);
        Sea->SetShore(Stepped, ZoneMin, ZoneMax, -5000, 180);
        GLog->Flush();
        GLog->RemoveOutputDevice(&Warnings);
        const int32 Failures = Warnings.Lines.FilterByPredicate([](const FString& Line)
            { return Line.Contains(TEXT("Failed to triangulate Ocean mesh")); }).Num();
        TestEqual(TEXT("The plugin triangulates only the finished outline"), Failures, 0);
        TestEqual(TEXT("Which is the stepped coast"), Ocean->GetWaterSpline()->GetNumberOfSplinePoints(), Stepped.Num());
    }
    else
        AddInfo(TEXT("No renderer: the plugin builds no ocean mesh, so its triangulation is not checked here"));

    Sea->RebuildOcean();
    TestTrue(TEXT("Rebuilding keeps the ocean"), Sea->GetOcean() == Ocean);
    const TWeakObjectPtr<AWaterBodyOcean> Kept(Ocean);
    Sea->Destroy();
    TestTrue(TEXT("Deleting the sea deletes its ocean"), !Kept.IsValid() || Kept->IsActorBeingDestroyed());
    return true;
}
#endif
