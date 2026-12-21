// SPDX-License-Identifier: MIT
// The Training range's own map (Docs/CourseDesign/training_range.md): an open range, a putting green with its flag, the
// games, the props, and nothing from a downloadable course.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "Hole/OpenGolfCupComponent.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenGolfFlagstickComponent.h"
#include "OpenGolfOcean.h"
#include "OpenGolfTerrain.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "Training/DistancePractice.h"
#include "Training/TrainingGolfBag.h"
#include "Training/TrainingSession.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

namespace TrainingRangeMapTestDetail
{
    constexpr double CmPerYard = 91.44;

    template <typename ActorType>
    int32 Count(UWorld& World, TFunctionRef<bool(const ActorType&)> Matches)
    {
        int32 Total = 0;
        for (TActorIterator<ActorType> It(&World); It; ++It)
            Total += Matches(**It) ? 1 : 0;
        return Total;
    }

    int32 Flags(UWorld& World)
    {
        return Count<AActor>(World, [](const AActor& Actor) { return Actor.FindComponentByClass<UOpenGolfFlagstickComponent>() != nullptr; });
    }

    EOpenFairwaySurface SurfaceAt(const AUOpenGolfRange& Range, const FVector2D& PointCm)
    {
        return Range.Terrain->Definition->SurfaceAt(PointCm / 100)->Surface;
    }

    class FPlay : public IAutomationLatentCommand
    {
    public:
        explicit FPlay(FAutomationTestBase& InTest) : Test(InTest) {}

        bool Update() override
        {
            if (GetCurrentRunTime() > 180)
            {
                Test.AddError(FString::Printf(TEXT("Timed out at step %d"), Step));
                return true;
            }
            World = GEditor->PlayWorld;
            Mode = World && World->HasBegunPlay() ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
            Player = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
            if (!Mode || !Player || !Mode->GetRange() || !Mode->GetBall() || !Mode->GetTrainingSession() || Mode->GetBall()->IsMoving())
                return false;
            Range = Mode->GetRange();
            Tee = Range->GetTeeLocation();
            // The ground answers traces once the physics scene has taken the map's squares in.
            FVector Ground, Normal;
            if (!Range->Terrain || !Range->Terrain->GroundAt(Tee, Ground, Normal, AUOpenGolfBall::ContactChannel))
                return false;
            switch (Step++)
            {
            case 0: OpenRange(); return false;
            case 1: Props(); return false;
            case 2: PlaceBalls(); return false;
            case 3: PuttingGreen(); return false;
            default: Games(); return true;
            }
        }

    private:
        void OpenRange()
        {
            Test.TestTrue(TEXT("The ball is teed up"), Mode->IsBallAtAddress());
            Test.TestEqual(TEXT("It faces down the range"), Player->GetAimYaw(), 0.f, 1e-3f);
            Test.TestTrue(TEXT("The target line is long enough for every game"), Range->TargetLineM * 100 > 250 * CmPerYard);
            Test.TestEqual(TEXT("One flag stands, on the putting green"), Flags(*World), 1);
            Test.TestTrue(TEXT("Its cup is on the green"), SurfaceAt(*Range, FVector2D(Range->GetCupLocation())) == EOpenFairwaySurface::Green);
            Test.TestFalse(TEXT("The open range has no flag to play to"), Mode->HasCupInPlay());
            for (double Metres = 60; Metres <= 230; Metres += 10)
                if (const EOpenFairwaySurface Here = SurfaceAt(*Range, FVector2D(Metres * 100, 0)); Here != EOpenFairwaySurface::Fairway)
                    Test.AddError(FString::Printf(TEXT("%.0f m down the target line is %s, not fairway"), Metres, *UEnum::GetValueAsString(Here)));
            Range->SetWind(10, 90);
            Test.TestEqual(TEXT("The range's wind reaches the ball"), Mode->GetBall()->WindSpeedMph, 10.f);
            Range->SetWind(0, 0);
        }

        void Props()
        {
            Test.TestEqual(TEXT("One golf bag, shown in Training"),
                Count<ATrainingGolfBag>(*World, [](const ATrainingGolfBag& Bag) { return !Bag.IsHidden(); }), 1);
            TArray<FString> Near, Others;
            for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
            {
                const UStaticMesh* Mesh = It->GetStaticMeshComponent()->GetStaticMesh();
                const FString Path = Mesh ? Mesh->GetPathName() : FString();
                if (!Path.Contains(TEXT("/NatureEssentials/")) && !Path.Contains(TEXT("/Trees/")))
                    continue;
                const FVector Offset = It->GetActorLocation() - Tee;
                (Path.Contains(TEXT("RockLight_A")) && Offset.Size2D() < 300 && FMath::Abs(Offset.Z) < 30 ? Near : Others).Add(It->GetActorLabel());
            }
            Test.TestEqual(TEXT("The tee box rocks stand beside the tee"), Near.Num(), 2);
            Test.TestEqual(FString::Printf(TEXT("No other rock or tree (%s)"), *FString::Join(Others, TEXT(", "))), Others.Num(), 0);
            Test.TestEqual(TEXT("The sea is there"), Count<AOpenGolfOcean>(*World, [](const AOpenGolfOcean& Sea) { return Sea.HasShore(); }), 1);
            int32 Far = 0, Blades = 0;
            for (const AActor* Actor : Range->Terrain->GeneratedActors)
            {
                if (!IsValid(Actor) || !Actor->ActorHasTag(AOpenGolfTerrainArea::VegetationTag))
                    continue;
                TArray<UInstancedStaticMeshComponent*> Parts;
                Actor->GetComponents(Parts);
                for (const auto* Part : Parts)
                {
                    Blades += Part->GetInstanceCount();
                    const FBox Box = Part->Bounds.GetBox();
                    Far += Box.Min.X < -8000 || Box.Max.X > 30000 || Box.Min.Y < -12000 || Box.Max.Y > 14000 ? 1 : 0;
                }
            }
            Test.AddInfo(FString::Printf(TEXT("%d blade instances"), Blades));
            Test.TestTrue(TEXT("The range has 3D grass"), Blades > 10000);
            Test.TestEqual(TEXT("The holes round it have none"), Far, 0);
        }

        bool Place(const TCHAR* What, double XM, double YM)
        {
            FVector Ground, Normal;
            return Test.TestTrue(FString::Printf(TEXT("%s: there is ground"), What),
                       Range->Terrain->GroundAt(FVector(XM * 100, YM * 100, 0), Ground, Normal, AUOpenGolfBall::ContactChannel)) &&
                Test.TestTrue(FString::Printf(TEXT("%s: the ball can be placed"), What), Mode->PlaceBallAt(Ground));
        }

        void PlaceBalls()
        {
            const FVector Cup = Range->GetCupLocation();
            if (Place(TEXT("The tee's near end"), -5, 38))
            {
                Test.TestTrue(TEXT("It is within a chip of the putting cup"), FVector::Dist2D(Mode->GetBall()->GetActorLocation(), Cup) < 2743);
                Test.TestFalse(TEXT("...but plays down the range"), Mode->HasCupInPlay());
                Test.TestEqual(TEXT("...straight"), Player->GetAimYaw(), 0.f, 1e-3f);
                Test.TestEqual(TEXT("...which the aim reads as on line"), Player->GetAimOffsetDeg(), 0.f, 1e-3f);
                Test.TestFalse(TEXT("...with the full-shot view"), Player->IsShortGameView());
            }
            if (Place(TEXT("Out on the range"), 120, -20))
            {
                Test.TestFalse(TEXT("No flag is in play out there"), Mode->HasCupInPlay());
                Test.TestEqual(TEXT("The ball plays straight on"), Player->GetAimYaw(), 0.f, 1e-3f);
            }
            if (Place(TEXT("On the putting green"), Cup.X / 100 + 8, Cup.Y / 100 + 1))
            {
                Test.TestTrue(TEXT("The putting cup is in play"), Mode->HasCupInPlay());
                Test.TestEqual(TEXT("The distance is the putt's"), Mode->GetDistanceToCupM(), float(FMath::Sqrt(65.)), .05f);
                const FVector ToCup = Cup - Mode->GetBall()->GetActorLocation();
                Test.TestEqual(TEXT("The putt is aimed at the cup"), double(Player->GetAimYaw()),
                    FMath::RadiansToDegrees(FMath::Atan2(ToCup.Y, ToCup.X)), .1);
                Test.TestTrue(TEXT("The putting view is on"), Player->IsShortGameView());
            }
            Mode->ResetBallToTee();
        }

        /** The ball's rest after a putt, run at once on a ball of its own. */
        FOpenFairwayShotResult Putt(AOpenFairwayBall& Ball, const FVector& From, float AimDeg, float Mph)
        {
            Ball.PlaceAt(From + FVector(0, 0, 5));
            Ball.AimYawDeg = AimDeg;
            FOpenFairwayLaunch Launch;
            Launch.BallSpeedMph = Mph;
            Launch.VerticalLaunchDeg = 0;
            Launch.bHasTotalSpin = true;
            Ball.Launch(Launch);
            for (int32 Frame = 0; Frame < 40 * 240 && Ball.IsMoving(); ++Frame)
                Ball.Tick(1.f / 240);
            FOpenFairwayShotResult Result;
            Ball.GetShotResult(Result);
            return Result;
        }

        void PuttingGreen()
        {
            auto* Ball = World->SpawnActor<AUOpenGolfBall>();
            Ball->bDrawTracer = false;
            Ball->WindSpeedMph = 0;
            Ball->GreenStimpFeet = 10;
            const FVector Cup = Range->GetCupLocation();
            int32 Spots = 0, Ran = 0;
            double Longest = 0;
            // A 3 ft tap in four directions from a 2 m grid: on a green too steep to hold a ball, it would run away.
            for (double X = -22; X <= 12; X += 2)
                for (double Y = 48; Y <= 69; Y += 2)
                {
                    bool bInside = true;
                    for (const FVector2D& Step2 : {FVector2D(0, 0), FVector2D(2, 0), FVector2D(-2, 0), FVector2D(0, 2), FVector2D(0, -2)})
                        bInside &= SurfaceAt(*Range, (FVector2D(X, Y) + Step2) * 100) == EOpenFairwaySurface::Green;
                    FVector Ground, Normal;
                    if (!bInside || !Range->Terrain->GroundAt(FVector(X * 100, Y * 100, 0), Ground, Normal, AUOpenGolfBall::ContactChannel))
                        continue;
                    for (const float Aim : {0.f, 90.f, 180.f, 270.f})
                    {
                        ++Spots;
                        Putt(*Ball, Ground, Aim, 2.8f);
                        const double RolledM = FVector::Dist2D(Ball->GetActorLocation(), Ground) / 100;
                        Longest = FMath::Max(Longest, RolledM);
                        Ran += Ball->IsMoving() || RolledM > 3 ? 1 : 0;
                    }
                }
            Test.AddInfo(FString::Printf(TEXT("%d taps on the green; the longest rolled %.2f m"), Spots, Longest));
            Test.TestTrue(TEXT("The green is big enough to try"), Spots > 100);
            Test.TestEqual(TEXT("Every tap comes to rest nearby"), Ran, 0);

            // Aimed putts drop, from both sides of the cup's end and along the green.
            Ball->SetCups({Range->GetOriginalCup()});
            for (const FVector2D& From : {FVector2D(3, 0), FVector2D(0, 3), FVector2D(10, 1)})
            {
                FVector Ground, Normal;
                Range->Terrain->GroundAt(Cup + FVector(From * 100, 0), Ground, Normal, AUOpenGolfBall::ContactChannel);
                const double Bearing = FMath::RadiansToDegrees(FMath::Atan2(Cup.Y - Ground.Y, Cup.X - Ground.X));
                bool bHoled = false;
                for (float Mph = 4; Mph <= 13 && !bHoled; Mph += .5f)
                    for (float Off = -12; Off <= 12 && !bHoled; Off += .5f)
                        bHoled = Putt(*Ball, Ground, Bearing + Off, Mph).bHoled;
                Test.TestTrue(FString::Printf(TEXT("A putt from (%.0f, %.0f) m away can be holed"), From.X, From.Y), bHoled);
            }
            Ball->Destroy();
        }

        void Games()
        {
            ATrainingSession& Session = *Mode->GetTrainingSession();
            const FVector Green = Range->GetCupLocation();
            if (!Test.TestTrue(TEXT("A game starts"), Session.StartDrill(UDistancePractice::StaticClass(), 3)))
                return;
            auto* Drill = CastChecked<UDistancePractice>(Session.Active());
            for (const int32 Yards : {10, 100, 250, 25})
            {
                Test.TestTrue(FString::Printf(TEXT("%d yd is on the range"), Yards), Drill->SetDistance(Yards));
                const FVector Pin = Mode->GetCupLocation();
                Test.TestTrue(TEXT("The target stands down the target line"),
                    FMath::IsNearlyEqual(Pin.X - Tee.X, Yards * CmPerYard, .1) && FMath::IsNearlyEqual(Pin.Y, Tee.Y, .1));
                Test.TestTrue(TEXT("The ball plays to the target's cup alone"),
                    Mode->GetBall()->GetCupLocations().Num() == 1 && Mode->GetBall()->GetCupLocations()[0].Equals(Pin, .1));
            }
            Test.TestEqual(TEXT("The game has a flag of its own"), Flags(*World), 2);
            Test.TestTrue(TEXT("The game has a flag to play to"), Mode->HasCupInPlay());
            Session.ExitDrill();
            Test.TestEqual(TEXT("Its flag leaves with it"), Flags(*World), 1);
            Test.TestFalse(TEXT("The range is open again"), Mode->HasCupInPlay());
            Test.TestTrue(TEXT("The putting green is as it was"), Range->GetCupLocation().Equals(Green, .1) &&
                Mode->GetBall()->GetCupLocations()[0].Equals(Green, .1));
        }

        FAutomationTestBase& Test;
        int32 Step = 0;
        UWorld* World = nullptr;
        AUOpenGolfGameMode* Mode = nullptr;
        AUOpenGolfPlayerController* Player = nullptr;
        AUOpenGolfRange* Range = nullptr;
        FVector Tee;
    };
} // namespace TrainingRangeMapTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrainingRangeMapTest, "UOpenGolf.Range.Practice.Map",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrainingRangeMapTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
    {
        AddError(TEXT("Could not load the Training range."));
        return false;
    }
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<TrainingRangeMapTestDetail::FPlay>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

// The base game cooks this map, so nothing it needs may come from a course that is a separate download, or from the
// first Training range.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrainingRangeContentTest, "UOpenGolf.Range.Practice.Content",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrainingRangeContentTest::RunTest(const FString&)
{
    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    Registry.ScanPathsSynchronous({TEXT("/TrainingRange"), TEXT("/OpenGolfSavanna"), TEXT("/OpenGolfCourse")});
    TArray<FName> Open{TestMaps::Range};
    TSet<FName> Seen(Open);
    while (!Open.IsEmpty())
    {
        TArray<FName> Needs;
        Registry.GetDependencies(Open.Pop(), Needs);
        for (const FName Need : Needs)
        {
            bool bKnown = false;
            Seen.Add(Need, &bKnown);
            const FString Path = Need.ToString();
            if (bKnown || Path.StartsWith(TEXT("/Script/")) || Path.StartsWith(TEXT("/Engine/")))
                continue;
            Open.Add(Need);
            for (const TCHAR* Barred : {TEXT("/CampestreSanJose/"), TEXT("/HunterRanch/"), TEXT("/Game/UOpenGolf/Terrain/"),
                     TEXT("/Game/UOpenGolf/Maps/"), TEXT("/Game/UOpenGolf/Courses/")})
                if (Path.StartsWith(Barred))
                    AddError(FString::Printf(TEXT("The Training range needs %s"), *Path));
        }
    }
    TestTrue(TEXT("The map's own content was followed"), Seen.Num() > 50);
    TArray<FAssetData> Courses;
    FARFilter Filter;
    Filter.PackagePaths.Add(TEXT("/TrainingRange"));
    Filter.bRecursivePaths = true;
    Filter.ClassPaths.Add(UGolfCourseDefinition::StaticClass()->GetClassPathName());
    Registry.GetAssets(Filter, Courses);
    TestEqual(TEXT("It is no course, so the Courses screen does not list it"), Courses.Num(), 0);
    return true;
}
#endif
