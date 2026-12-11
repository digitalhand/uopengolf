// SPDX-License-Identifier: MIT
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Training/TrainingGolfBag.h"

namespace TrainingGolfBagTestDetail
{
    double TurnDeg(double From, double To)
    {
        return FMath::Abs(FMath::UnwindDegrees(To - From));
    }
} // namespace TrainingGolfBagTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrainingGolfBagPlacementTest, "UOpenGolf.Range.TrainingGolfBagPlacement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrainingGolfBagPlacementTest::RunTest(const FString&)
{
    using namespace TrainingGolfBag;
    using TrainingGolfBagTestDetail::TurnDeg;
    // The same checks as golf_bag_spec.py's PlacementTests, on the numbers the game uses.
    const FStand Bag = Stand(FVector::ZeroVector, 0);
    TestTrue(TEXT("The bag stands clear of the ball"), Bag.Base.Size() >= 150);
    TestTrue(TEXT("The bag stands right of the target line, a metre clear of it"), Bag.Base.Y - 75 > 100);
    TestTrue(TEXT("The bag stands beside the tee box"), Bag.Base.Size() < 400);
    const double ToCamera = FMath::RadiansToDegrees(FMath::Atan2(-Bag.Base.Y, -CameraBackCm - Bag.Base.X));
    TestTrue(TEXT("The logo faces the tee camera's side"), TurnDeg(ToCamera, Bag.FacingYawDeg) <= 35);

    const FVector2D Facing(FMath::Cos(FMath::DegreesToRadians(Bag.FacingYawDeg)), FMath::Sin(FMath::DegreesToRadians(Bag.FacingYawDeg)));
    for (const FVector2D& Back : {FVector2D(0, 1), FVector2D(1, 0), FVector2D(0, -1), FVector2D(-1, 0)})
    {
        for (const FVector2D& Foot : Feet(Bag, Back))
        {
            TestTrue(TEXT("The feet stand behind the logo"), FVector2D::DotProduct(Foot - Bag.Base, Facing) < -40);
            TestNearlyEqual(TEXT("Each foot is a leg's reach from the base"), FVector2D::Distance(Foot, Bag.Base),
                FMath::Sqrt(FootBackCm * FootBackCm + FootSideCm * FootSideCm), 0.01);
        }
    }

    const FVector Tee(1000, -500, 25);
    const FStand Turned = Stand(Tee, 90);
    TestNearlyEqual(TEXT("The spot follows the tee"), FVector2D::Distance(Turned.Base, FVector2D(Tee)), Bag.Base.Size(), 1e-6);
    TestNearlyEqual(TEXT("The spot turns with the aim"), FMath::Fmod(Turned.FacingYawDeg - Bag.FacingYawDeg + 360.0, 360.0), 90.0, 1e-6);

    const FBox Bounds(FVector(-25, -22, 0), FVector(25, 64, 110));
    TestTrue(TEXT("The legs are the furthest reach"), BackAxis(Bounds).Equals(FVector2D(0, 1)));
    TestTrue(TEXT("Legs along -X"), BackAxis(FBox(FVector(-64, -25, 0), FVector(22, 25, 110))).Equals(FVector2D(-1, 0)));

    // On flat ground the bag only turns: its base on the ground, its front (away from the legs) on the facing.
    const FVector2D Back(0, 1);
    const FTransform Flat = StandOnGround(Bag, Back, [](const FVector2D&) { return TOptional<double>(12.0); }, 0);
    TestNearlyEqual(TEXT("The base rests on the ground"), Flat.GetLocation().Z, 12.0, 1e-6);
    TestTrue(TEXT("Flat ground keeps the bag upright"), Flat.GetRotation().GetUpVector().Equals(FVector::UpVector, 1e-6));
    const FVector Front = Flat.TransformVectorNoScale(FVector(-Back, 0));
    TestTrue(TEXT("The front faces the tee camera's side"),
        TurnDeg(FMath::RadiansToDegrees(FMath::Atan2(Front.Y, Front.X)), Bag.FacingYawDeg) < 1e-3);

    // On a slope the base and both feet rest on the ground: up is the ground's normal.
    const auto Slope = [](const FVector2D& XY) { return TOptional<double>(0.08 * XY.X - 0.03 * XY.Y); };
    const FTransform Tilted = StandOnGround(Bag, Back, Slope, 0);
    TestTrue(TEXT("Up is the slope's normal"),
        Tilted.GetRotation().GetUpVector().Equals(FVector(-0.08, 0.03, 1).GetSafeNormal(), 1e-6));
    TestNearlyEqual(TEXT("The base rests on the slope"), Tilted.GetLocation().Z, Slope(Bag.Base).GetValue(), 1e-6);

    const FTransform NoGround = StandOnGround(Bag, Back, [](const FVector2D&) { return TOptional<double>(); }, 40);
    TestNearlyEqual(TEXT("Without ground the bag stands at the tee's height"), NoGround.GetLocation().Z, 40.0, 1e-6);
    TestTrue(TEXT("Without ground the bag stands upright"), NoGround.GetRotation().GetUpVector().Equals(FVector::UpVector, 1e-6));
    return true;
}
#endif

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "OpenFairwayBall.h"
#include "OpenGolfCourse.h"
#include "OpenGolfTerrain.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "Training/TrainingSession.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"

namespace TrainingGolfBagTestDetail
{
    TArray<ATrainingGolfBag*> Bags(const UWorld& World)
    {
        TArray<ATrainingGolfBag*> Result;
        for (TActorIterator<ATrainingGolfBag> It(&World); It; ++It)
            Result.Add(*It);
        return Result;
    }

    int32 CountShown(const UWorld& World)
    {
        int32 Count = 0;
        for (const ATrainingGolfBag* Bag : Bags(World))
            Count += Bag->IsHidden() ? 0 : 1;
        return Count;
    }

    class FCheckTrainingGolfBag : public IAutomationLatentCommand
    {
    public:
        explicit FCheckTrainingGolfBag(FAutomationTestBase& InTest) : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 60)
            {
                Test.AddError(TEXT("Timed out waiting for Training to start"));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            auto* Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            const ATrainingSession* Session = Mode ? Mode->GetTrainingSession() : nullptr;
            const AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
            if (!Session || !Session->HasActorBegunPlay() || !Range || !Mode->GetBall() || Mode->GetBall()->IsMoving())
                return false;

            const TArray<ATrainingGolfBag*> Placed = Bags(*World);
            if (!Test.TestTrue(TEXT("The range map has a golf bag beside the tee"), Placed.Num() > 0))
                return true;
            for (const ATrainingGolfBag* Placement : Placed)
            {
                const UStaticMeshComponent* Bag = Placement->GetBag();
                if (!Test.TestTrue(TEXT("The bag has its mesh"), Bag->GetStaticMesh() != nullptr))
                    continue;
                Test.TestEqual(TEXT("The bag is SM_GolfBag"), Bag->GetStaticMesh()->GetPathName(), FString(OpenGolfCourse::GolfBagMeshPath));
                Test.TestEqual(TEXT("Nine material slots"), Bag->GetNumMaterials(), 9);
                for (int32 Slot = 0; Slot < Bag->GetNumMaterials(); ++Slot)
                {
                    const UMaterialInterface* Material = Bag->GetMaterial(Slot);
                    Test.TestTrue(FString::Printf(TEXT("Slot %d wears an M_GolfBag instance"), Slot),
                        Material && Material->GetName().StartsWith(TEXT("MI_GolfBag_")));
                }
                Test.TestTrue(TEXT("The bag never stops the ball"), Bag->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
                Test.TestTrue(TEXT("The hole map leaves the bag out"), Bag->bHiddenInSceneCapture);
            }
            Test.TestEqual(TEXT("Training shows the map's bags"), CountShown(*World), Placed.Num());

            // Stand Beside Tee, on play's copy of the map: the default spot, on the ground.
            ATrainingGolfBag* First = Placed[0];
            Test.TestTrue(TEXT("Stands beside the tee"), First->StandBeside(*Range));
            const FVector Tee = Range->GetTeeLocation();
            const FVector Location = First->GetActorLocation();
            const FVector Offset = FRotator(0, Range->GetActorRotation().Yaw, 0).UnrotateVector(Location - Tee);
            Test.TestNearlyEqual(TEXT("Ahead of the tee"), Offset.X, TrainingGolfBag::ForwardCm, 1.0);
            Test.TestNearlyEqual(TEXT("Right of the target line"), Offset.Y, TrainingGolfBag::RightCm, 1.0);
            FVector Ground = FVector::ZeroVector, Normal = FVector::UpVector;
            if (Test.TestTrue(TEXT("Ground under the bag"), IsValid(Range->Terrain) &&
                    Range->Terrain->GroundAt(Location, Ground, Normal, AUOpenGolfBall::ContactChannel)))
                Test.TestNearlyEqual(TEXT("The bag stands on the ground"), Location.Z, Ground.Z, 2.0);
            Test.TestTrue(TEXT("The bag stands about upright on the tee"), First->GetActorUpVector().Z > FMath::Cos(FMath::DegreesToRadians(10.0)));

            Test.TestTrue(TEXT("Switches to a course round"), Mode->SetPlayMode(EOpenGolfPlayMode::Hole));
            Test.TestNull(TEXT("A course round has no Training session"), Mode->GetTrainingSession());
            Test.TestEqual(TEXT("A course round shows no golf bag"), CountShown(*World), 0);
            ATrainingGolfBag* Late = World->SpawnActor<ATrainingGolfBag>();
            Test.TestTrue(TEXT("A bag that begins play in a course round hides itself"), Late && Late->IsHidden());
            Test.TestTrue(TEXT("Switches back to Training"), Mode->SetPlayMode(EOpenGolfPlayMode::Range));
            Test.TestEqual(TEXT("Training shows every bag again"), CountShown(*World), Placed.Num() + 1);
            if (Late)
                Late->Destroy();
            return true;
        }

    private:
        FAutomationTestBase& Test;
    };
} // namespace TrainingGolfBagTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrainingGolfBagTest, "UOpenGolf.Range.TrainingGolfBag",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrainingGolfBagTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<TrainingGolfBagTestDetail::FCheckTrainingGolfBag>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}
#endif
