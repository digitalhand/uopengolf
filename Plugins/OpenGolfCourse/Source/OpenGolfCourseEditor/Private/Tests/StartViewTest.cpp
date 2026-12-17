// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Editor/UnrealEdTypes.h"
#include "Engine/World.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTerrainBuilder.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStartViewTest, "UOpenGolf.Course.StartView",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStartViewTest::RunTest(const FString& Parameters)
{
    const auto Settings = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, FName(TEXT("StartViewTest")), nullptr, true,
        ERHIFeatureLevel::Num, &Settings);
    auto* Area = World->SpawnActor<AOpenGolfTerrainArea>();
    auto* D = NewObject<UOpenGolfTerrainDefinition>(Area);
    Area->Definition = D;
    // Ground 30 m up, as a course's datum puts it well above the world origin, rising 1 in 2 south of Y = -5 m.
    D->ElevationOriginM = FVector2D(-100, -100);
    D->ElevationSize = FIntPoint(21, 41);
    D->ElevationSpacingM = 10;
    for (int32 Row = 0; Row < D->ElevationSize.Y; ++Row)
        for (int32 Col = 0; Col < D->ElevationSize.X; ++Col)
            D->ElevationM.Add(30 + FMath::Max(0.0, -5 - (-100 + Row * 10.0)) * 0.5);

    FString Error;
    // The hole runs north (+Y) from a tee at the origin; the view stands behind it, over the rising ground.
    TestTrue(TEXT("The view is set"), UOpenGolfTerrainBuilder::SetStartView(Area, FVector::ZeroVector, FVector(0, 20000, 0), Error));
    const FLevelViewportInfo& View = World->EditorViews[LVT_Perspective];
    const double BackCm = UOpenGolfTerrainBuilder::StartViewBackM * 100, RiseCm = UOpenGolfTerrainBuilder::StartViewRiseM * 100;
    TestEqual(TEXT("It stands behind the tee"), View.CamPosition.Y, -BackCm, 1.0);
    TestEqual(TEXT("in line with the hole"), View.CamPosition.X, 0.0, 1.0);
    const double GroundBehindCm = (30 + (UOpenGolfTerrainBuilder::StartViewBackM - 5) * 0.5) * 100;
    TestEqual(TEXT("above the ground under it, not under the surface"), View.CamPosition.Z, GroundBehindCm + RiseCm, 1.0);
    TestEqual(TEXT("It looks down the hole"), View.CamRotation.Yaw, 90.0, 0.1);
    TestTrue(TEXT("towards the ground at the aim point"), View.CamRotation.Pitch < 0);

    TestFalse(TEXT("An aim on the tee is refused"), UOpenGolfTerrainBuilder::SetStartView(Area, FVector::ZeroVector, FVector(0, 0, 500), Error));
    TestFalse(TEXT("So is an area without a definition"), UOpenGolfTerrainBuilder::SetStartView(nullptr, FVector::ZeroVector, FVector(0, 100, 0), Error));
    World->DestroyWorld(false);
    return true;
}

#endif
