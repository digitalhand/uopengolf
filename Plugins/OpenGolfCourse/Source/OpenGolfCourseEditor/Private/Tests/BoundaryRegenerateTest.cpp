// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Components/SplineComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "OpenGolfBoundaryEditorSubsystem.h"
#include "OpenGolfSurfaceBoundary.h"
#include "OpenGolfTerrain.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoundaryRegenerateTest, "UOpenGolf.Course.BoundaryRegenerate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoundaryRebuildButtonTest, "UOpenGolf.Course.BoundaryRebuildButton",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace BoundaryRegenerateTestDetail
{
    /** A closed ring of Count points round CenterCm, RadiusCm out. */
    void Ring(AOpenGolfSurfaceBoundary& Boundary, FVector CenterCm, double RadiusCm, int32 Count)
    {
        USplineComponent& Spline = *Boundary.Outline;
        Spline.ClearSplinePoints(false);
        for (int32 I = 0; I < Count; ++I)
        {
            const double Angle = 2 * PI * I / Count;
            Spline.AddSplinePoint(CenterCm + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * RadiusCm, ESplineCoordinateSpace::World, false);
        }
        Spline.SetClosedLoop(true, false);
        Spline.UpdateSpline();
    }

    double MeanRadius(const AOpenGolfSurfaceBoundary& Boundary, FVector CenterCm)
    {
        const USplineComponent& Spline = *Boundary.Outline;
        double Sum = 0;
        for (int32 I = 0; I < Spline.GetNumberOfSplinePoints(); ++I)
            Sum += (Spline.GetLocationAtSplinePoint(I, ESplineCoordinateSpace::World) - CenterCm).Size2D();
        return Sum / FMath::Max(1, Spline.GetNumberOfSplinePoints());
    }
}

bool FBoundaryRegenerateTest::RunTest(const FString& Parameters)
{
    using namespace BoundaryRegenerateTestDetail;
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("BoundaryRegenerateTest")), nullptr, true,
        ERHIFeatureLevel::Num, &Settings);
    const FVector Center(1000, -500, 0);

    // No boundaries: nothing to regenerate.
    auto* Area = World->SpawnActor<AOpenGolfTerrainArea>();
    Area->Definition = NewObject<UOpenGolfTerrainDefinition>(Area);
    TestNull(TEXT("A world without boundaries has no boundary area"), UOpenGolfBoundaryEditorSubsystem::BoundaryArea(World));
    TestFalse(TEXT("A world without boundaries is never stale"), UOpenGolfBoundaryEditorSubsystem::IsStale(World));
    TestTrue(TEXT("A world without boundaries has an empty state"), AOpenGolfSurfaceBoundary::StateFingerprint(World).IsEmpty());

    auto* Green = World->SpawnActor<AOpenGolfSurfaceBoundary>(Center, FRotator::ZeroRotator);
    Green->SurfaceKind = EOpenGolfBoundaryKind::Green;
    Ring(*Green, Center, 800, 8);
    TestEqual(TEXT("The boundary area is the terrain area"), UOpenGolfBoundaryEditorSubsystem::BoundaryArea(World), Area);

    // Every kind of edit changes the outline's fingerprint, and putting it back restores it.
    USplineComponent& Spline = *Green->Outline;
    const FString Drawn = Green->OutlineFingerprint();
    TestEqual(TEXT("The fingerprint is stable"), Green->OutlineFingerprint(), Drawn);
    const FVector Point = Spline.GetLocationAtSplinePoint(2, ESplineCoordinateSpace::Local);
    Spline.SetLocationAtSplinePoint(2, Point + FVector(30, 0, 0), ESplineCoordinateSpace::Local);
    TestNotEqual(TEXT("Moving a point changes it"), Green->OutlineFingerprint(), Drawn);
    Spline.SetLocationAtSplinePoint(2, Point, ESplineCoordinateSpace::Local);
    TestEqual(TEXT("Moving the point back restores it"), Green->OutlineFingerprint(), Drawn);
    Spline.AddSplinePointAtIndex(Point + FVector(0, 40, 0), 3, ESplineCoordinateSpace::Local);
    TestNotEqual(TEXT("Adding a point changes it"), Green->OutlineFingerprint(), Drawn);
    Spline.RemoveSplinePoint(3);
    TestEqual(TEXT("Deleting it again restores it"), Green->OutlineFingerprint(), Drawn);
    const FVector Arrive = Spline.GetArriveTangentAtSplinePoint(1, ESplineCoordinateSpace::Local);
    const FVector Leave = Spline.GetLeaveTangentAtSplinePoint(1, ESplineCoordinateSpace::Local);
    Spline.SetTangentsAtSplinePoint(1, Arrive * 1.5, Leave * 1.5, ESplineCoordinateSpace::Local);
    TestNotEqual(TEXT("Changing a tangent changes it"), Green->OutlineFingerprint(), Drawn);
    Spline.SetTangentsAtSplinePoint(1, Arrive, Leave, ESplineCoordinateSpace::Local);
    Spline.SetSplinePointType(1, ESplinePointType::Linear);
    TestNotEqual(TEXT("Changing a point's type changes it"), Green->OutlineFingerprint(), Drawn);
    Spline.SetSplinePointType(1, ESplinePointType::Curve);
    Spline.SetTangentsAtSplinePoint(1, Arrive, Leave, ESplineCoordinateSpace::Local);
    const FString Restored = Green->OutlineFingerprint();
    const FTransform Placed = Green->GetActorTransform();
    Green->SetActorLocation(Placed.GetLocation() + FVector(0, 120, 0));
    TestNotEqual(TEXT("Moving the actor changes it"), Green->OutlineFingerprint(), Restored);
    Green->SetActorTransform(Placed);
    Green->SetActorRotation(FRotator(0, 25, 0));
    TestNotEqual(TEXT("Turning the actor changes it"), Green->OutlineFingerprint(), Restored);
    Green->SetActorTransform(Placed);
    Green->SetActorScale3D(FVector(1.2, 0.8, 1));
    TestNotEqual(TEXT("Stretching the actor changes it"), Green->OutlineFingerprint(), Restored);
    Green->SetActorTransform(Placed);
    TestEqual(TEXT("Restoring the transform restores it"), Green->OutlineFingerprint(), Restored);

    // The state covers every boundary: a stale turf is noticed, a matching one is not.
    TestTrue(TEXT("Turf never drawn from these boundaries is stale"), UOpenGolfBoundaryEditorSubsystem::IsStale(World));
    const FString State = AOpenGolfSurfaceBoundary::StateFingerprint(World);
    Area->BoundaryStateFingerprint = State;
    TestTrue(TEXT("A definition saved from other boundaries is stale"), UOpenGolfBoundaryEditorSubsystem::IsStale(World));
    Area->StampBoundaryState(State);
    TestEqual(TEXT("Stamping records the state on the definition too"), Area->Definition->BoundaryStateFingerprint, State);
    FString Why;
    TestFalse(TEXT("Turf drawn from these boundaries is current"), UOpenGolfBoundaryEditorSubsystem::IsStale(World, &Why));
    TestTrue(TEXT("Current turf has no reason to regenerate"), Why.IsEmpty());
    auto* Copy = World->SpawnActor<AOpenGolfSurfaceBoundary>(Center + FVector(3000, 0, 0), FRotator::ZeroRotator);
    Copy->SurfaceKind = EOpenGolfBoundaryKind::FairwayBunker;
    Ring(*Copy, Center + FVector(3000, 0, 0), 300, 6);
    TestTrue(TEXT("A duplicated boundary makes the turf stale"), UOpenGolfBoundaryEditorSubsystem::IsStale(World, &Why));
    TestFalse(TEXT("It says why"), Why.IsEmpty());
    Copy->Destroy();
    TestEqual(TEXT("Deleting it restores the state"), AOpenGolfSurfaceBoundary::StateFingerprint(World), State);
    Green->SurfaceKind = EOpenGolfBoundaryKind::TeeBox;
    TestNotEqual(TEXT("Changing a boundary's kind changes the state"), AOpenGolfSurfaceBoundary::StateFingerprint(World), State);
    Green->SurfaceKind = EOpenGolfBoundaryKind::Green;
    TestEqual(TEXT("The tee box tag"), AOpenGolfSurfaceBoundary::KindTag(EOpenGolfBoundaryKind::TeeBox), FName(TEXT("teebox")));

    // A collar follows the standard until edited by hand; undoing the edit follows it again.
    auto* Collar = World->SpawnActor<AOpenGolfSurfaceBoundary>(Center, FRotator::ZeroRotator);
    Collar->SurfaceKind = EOpenGolfBoundaryKind::Collar;
    Ring(*Collar, Center, 1000, 8);
    TestTrue(TEXT("A new collar follows the standard"), Collar->FollowsStandard());
    Collar->MarkDrawnFromStandard();
    TestTrue(TEXT("A collar the standard drew follows it"), Collar->FollowsStandard());
    const FString Following = AOpenGolfSurfaceBoundary::StateFingerprint(World);
    const FVector CollarPoint = Collar->Outline->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::Local);
    Collar->Outline->SetLocationAtSplinePoint(0, CollarPoint + FVector(50, 0, 0), ESplineCoordinateSpace::Local);
    TestFalse(TEXT("A collar edited by hand keeps its shape"), Collar->FollowsStandard());
    Collar->Outline->SetLocationAtSplinePoint(0, CollarPoint, ESplineCoordinateSpace::Local);
    TestTrue(TEXT("Undoing the edit follows the standard again"), Collar->FollowsStandard());
    TestEqual(TEXT("And restores the state"), AOpenGolfSurfaceBoundary::StateFingerprint(World), Following);
    Collar->bFollowStandard = false;
    TestFalse(TEXT("Follow Standard cleared keeps the ring"), Collar->FollowsStandard());
    TestNotEqual(TEXT("Which changes the state"), AOpenGolfSurfaceBoundary::StateFingerprint(World), Following);
    TestFalse(TEXT("A drawn kind never follows the standard"), Green->FollowsStandard());

    // Grow and shrink move every point square to the outline, and undo each other.
    auto* Bunker = World->SpawnActor<AOpenGolfSurfaceBoundary>(Center, FRotator::ZeroRotator);
    Bunker->SurfaceKind = EOpenGolfBoundaryKind::Bunker;
    Ring(*Bunker, Center, 500, 12);
    Bunker->OffsetOutline(0.5f);
    TestEqual(TEXT("Growing moves the points 0.5 m out"), MeanRadius(*Bunker, Center), 550.0, 1.0);
    Bunker->ShrinkOutline();
    TestEqual(TEXT("Shrinking moves them back"), MeanRadius(*Bunker, Center), 500.0, 1.0);
    // A clockwise ring grows outwards too.
    USplineComponent& Reversed = *Bunker->Outline;
    TArray<FVector> Points;
    for (int32 I = Reversed.GetNumberOfSplinePoints() - 1; I >= 0; --I)
        Points.Add(Reversed.GetLocationAtSplinePoint(I, ESplineCoordinateSpace::World));
    Reversed.SetSplinePoints(Points, ESplineCoordinateSpace::World);
    Bunker->GrowByM = 1;
    Bunker->GrowOutline();
    TestEqual(TEXT("A clockwise ring grows outwards"), MeanRadius(*Bunker, Center), 600.0, 1.0);

    World->DestroyWorld(false);
    return true;
}

bool FBoundaryRebuildButtonTest::RunTest(const FString& Parameters)
{
    // The course plugin is shared by every course, so the project names the script that redraws a level's turf.
    const FString Script = GetDefault<UOpenGolfBoundaryEditorSubsystem>()->GetRegenerationScript();
    TestEqual(TEXT("The project names Training's regeneration script"), FPaths::GetCleanFilename(Script), FString(TEXT("TrainingSplines.py")));
    TestTrue(TEXT("and it exists"), FPaths::FileExists(Script));

    // Rebuild Training Surfaces asks the editor; a boundary outside the editor's level starts no rebuild there.
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("BoundaryRebuildButtonTest")), nullptr, true,
        ERHIFeatureLevel::Num, &Settings);
    auto* Boundary = World->SpawnActor<AOpenGolfSurfaceBoundary>();
    int32 Requests = 0;
    const AOpenGolfSurfaceBoundary* Asked = nullptr;
    const FDelegateHandle Handle = AOpenGolfSurfaceBoundary::OnRebuildRequested.AddLambda(
        [&](AOpenGolfSurfaceBoundary* From) { ++Requests; Asked = From; });
    UOpenGolfBoundaryEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UOpenGolfBoundaryEditorSubsystem>() : nullptr;
    const bool bWasPending = Subsystem && Subsystem->IsCheckPending();
    Boundary->RebuildTrainingSurfaces();
    AOpenGolfSurfaceBoundary::OnRebuildRequested.Remove(Handle);
    TestEqual(TEXT("The button asks for one rebuild"), Requests, 1);
    TestTrue(TEXT("for its boundary"), Asked == Boundary);
    if (TestNotNull(TEXT("The editor has the boundary subsystem"), Subsystem))
        TestEqual(TEXT("which ignores a level the editor has not open"), Subsystem->IsCheckPending(), bWasPending);
    World->DestroyWorld(false);
    return true;
}

#endif
