// SPDX-License-Identifier: MIT
// Campestre's turf placed while playing: the streamer follows hole 1 from its tee, places every square of the hole and
// round the tee with exactly the blades a scatter of each square gives, never holds the game thread long, hides and shows
// them with the grass switch, releases them once play moves away, and can stop while squares are still scattering.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Algo/AllOf.h"
#include "Algo/Accumulate.h"
#include "Async/ParallelFor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfCourseTurf.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTurfStreamer.h"

namespace CampestreTurfStreamerTest
{
    const TCHAR* const Map = TEXT("/CampestreSanJose/Course/L_CampestreSanJose");
    const TCHAR* const CoursePath = TEXT("/CampestreSanJose/Course/DA_CampestreSanJose.DA_CampestreSanJose");
    const TCHAR* const PresetNames[] = {TEXT("DA_TurfFairwayTrainingGrass"), TEXT("DA_TurfCollarGrass"), TEXT("DA_TurfFirstCutTrainingGrass"),
        TEXT("DA_TurfRoughPrimaryGrass"), TEXT("DA_TurfRoughPrimaryTuftGrass")};

    int64 Blades(const AActor* Actor)
    {
        int64 Count = 0;
        if (!Actor)
            return 0;
        TArray<const UInstancedStaticMeshComponent*> Components;
        Actor->GetComponents(Components);
        for (const UInstancedStaticMeshComponent* Component : Components)
            Count += Component->GetInstanceCount();
        return Count;
    }

    /** Ticks until the streamer settles or TimeoutS passes; the game-thread time of each tick in Ticks (ms). */
    bool Settle(FOpenGolfTurfStreamer& Streamer, TConstArrayView<FVector> Focus, TArray<double>& Ticks, double TimeoutS)
    {
        const double Until = FPlatformTime::Seconds() + TimeoutS;
        do
        {
            const double Start = FPlatformTime::Seconds();
            Streamer.Tick(Focus, true);
            Ticks.Add(1000 * (FPlatformTime::Seconds() - Start));
            // A frame's worth of waiting, as a game would spend it elsewhere.
            FPlatformProcess::Sleep(0.008f);
        } while (!Streamer.IsSettled() && FPlatformTime::Seconds() < Until);
        return Streamer.IsSettled();
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCampestreTurfStreamerTest, "UOpenGolf.Course.CampestreSanJose.TurfStreamer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCampestreTurfStreamerTest::RunTest(const FString&)
{
    using namespace CampestreTurfStreamerTest;
    // A point 30 m in from the course's far corner.
    auto FarCorner = [](const AOpenGolfTerrainArea& Area) -> TArray<FVector>
    { return {Area.GetActorTransform().TransformPosition(FVector(FVector2D(Area.Definition->MaximumM) * 100 - FVector2D(3000), 0))}; };
    if (!FEditorFileUtils::LoadMap(Map, false, true))
        return false;
    UWorld* World = GEditor->GetEditorWorldContext().World();
    const UGolfCourseDefinition* Course = LoadObject<UGolfCourseDefinition>(nullptr, CoursePath);
    AOpenGolfTerrainArea* Area = nullptr;
    for (TActorIterator<AOpenGolfTerrainArea> It(World); It && !Area; ++It)
        Area = *It;
    if (!TestNotNull(TEXT("Course"), Course) || !TestNotNull(TEXT("Terrain area"), Area) || !TestTrue(TEXT("Hole 1"), !Course->Layout.IsEmpty()))
        return false;
    // As the course carries them once it places its turf while playing; the map is not saved.
    Area->TurfPresets.Reset();
    for (const TCHAR* Name : PresetNames)
        Area->TurfPresets.Add(LoadObject<UOpenGolfVegetationPreset>(nullptr, *FString::Printf(TEXT("/OpenGolfSavanna/CutTurf/Presets/%s.%s"), Name, Name)));
    if (!TestFalse(TEXT("Every blade preset loads"), Area->TurfPresets.Contains(nullptr)))
        return false;

    const FGolfCourseHole& Hole = Course->Layout[0];
    TArray<FVector> PathCm;
    for (const FGolfCourseTee& Tee : Hole.Tees)
        PathCm.Add(Tee.PositionCm);
    PathCm.Append(Hole.RoutingCm);
    PathCm.Add(Hole.CupCm);
    const TArray<FVector> Focus = {Hole.Tees[0].PositionCm + FVector(0, 0, 170)};

    FOpenGolfTurfStreamSettings Settings;
    Settings.MaxScattering = FMath::Max(1, FTaskGraphInterface::Get().GetNumWorkerThreads() - 1);
    TArray<double> Ticks;
    const double Start = FPlatformTime::Seconds();
    TMap<FIntPoint, AActor*> Placed;
    {
        FOpenGolfTurfStreamer Streamer(*Area, Settings);
        Streamer.SetHolePath(PathCm);
        // Nothing is placed before the first tick knows where play is: a loading screen waiting on it must not go early.
        TestFalse(TEXT("Not settled before its first tick"), Streamer.IsSettled());
        // A square is placed before the camera comes within the farthest draw distance of it.
        double FarthestCullM = 0;
        for (const UOpenGolfVegetationPreset* Preset : Area->TurfPresets)
            FarthestCullM = FMath::Max<double>(FarthestCullM, Preset->CullDistanceM);
        TestEqual(TEXT("Squares are placed out to the farthest draw distance and the lead past it"), Streamer.RadiusM(), FarthestCullM + Settings.LeadM);
        TestTrue(TEXT("...and the lead is there"), Settings.LeadM > 0);
        const bool bSettled = Settle(Streamer, Focus, Ticks, 180);
        const double ReadyS = FPlatformTime::Seconds() - Start;
        TestTrue(TEXT("The streamer settles"), bSettled);
        Placed = Streamer.PlacedSquares();

        // Every square of the hole and round the tee is done.
        const FTransform Terrain = Area->GetActorTransform();
        auto Plan = [&Terrain](const FVector& Cm) { return FVector2D(Terrain.InverseTransformPosition(Cm) / 100); };
        TArray<FVector2D> PathM;
        for (const FVector& Point : PathCm)
            PathM.Add(Plan(Point));
        const TArray<FIntPoint> Wanted = FOpenGolfTurfStreamer::WantedSquares(FBox2D(Area->Definition->MinimumM, Area->Definition->MaximumM),
            {Plan(Focus[0])}, PathM, Streamer.RadiusM(), Settings.HoleRadiusM);
        TestEqual(TEXT("Every wanted square is done"), Wanted.FilterByPredicate([&](FIntPoint Q) { return !Placed.Contains(Q); }).Num(), 0);

        // Each with exactly the blades a scatter of the square gives.
        TArray<const UOpenGolfVegetationPreset*> Presets(Area->TurfPresets);
        const OpenGolfCourseTurf::FGroundSquares Ground = OpenGolfCourseTurf::GroundSquares(*Area);
        const double Margin = OpenGolfCourseTurf::GrassReachM(Presets);
        TArray<FIntPoint> Done;
        Placed.GetKeys(Done);
        TArray<UOpenGolfTerrainDefinition*> Windows;
        TArray<OpenGolfCourseTurf::FGroundMesh> Grounds;
        Grounds.SetNum(Done.Num());
        for (int32 I = 0; I < Done.Num(); ++I)
        {
            Windows.Add(Area->Definition->MakeWindow(OpenGolfCourseTurf::SquareBox(Done[I]), Margin));
            Windows.Last()->AddToRoot();
            OpenGolfCourseTurf::AddSquareGround(Grounds[I], Ground, Terrain, Done[I]);
        }
        TArray<int64> Expected;
        Expected.SetNumZeroed(Done.Num());
        ParallelFor(Done.Num(), [&](int32 I)
        {
            Grounds[I].Finish();
            if (!OpenGolfCourseTurf::SquareMayHaveBlades(*Windows[I], Done[I], Margin, OpenGolfCourseTurf::PlacesNearPlayOnly(Presets)))
                return;
            OpenGolfCourseTurf::FBatches Batches;
            FString Error;
            OpenGolfCourseTurf::ScatterSquare(*Windows[I], Done[I], Presets, Terrain,
                [&](const FVector& Probe, FVector& Position, FVector& Normal) { return Grounds[I].GroundAt(Probe, Position, Normal); }, Batches, Error);
            for (const auto& [Key, Transforms] : Batches)
                Expected[I] += Transforms.Num();
        });
        int32 Wrong = 0;
        int64 Total = 0;
        for (int32 I = 0; I < Done.Num(); ++I)
        {
            Wrong += Blades(Placed[Done[I]]) != Expected[I];
            Total += Expected[I];
            Windows[I]->RemoveFromRoot();
        }
        TestEqual(TEXT("Each square has the blades a scatter of it gives"), Wrong, 0);
        TestEqual(TEXT("The streamer counts them all"), Streamer.NumInstances(), Total);

        Ticks.Sort();
        const double Mean = Algo::Accumulate(Ticks, 0.0) / FMath::Max(1, Ticks.Num());
        AddInfo(FString::Printf(TEXT("TURF_STREAMER squares=%d blades=%lld ready_s=%.2f radius_m=%.0f ticks=%d tick_ms mean=%.2f p50=%.2f p99=%.2f max=%.2f"),
            Done.Num(), Total, ReadyS, Streamer.RadiusM(), Ticks.Num(), Mean, Ticks[Ticks.Num() / 2], Ticks[FMath::Min(Ticks.Num() - 1, int32(Ticks.Num() * 0.99))], Ticks.Last()));
        TestTrue(TEXT("No tick holds the game thread for 5 ms"), Ticks.Last() < 5.0);
        TestTrue(TEXT("Ticks keep to the budget on average"), Mean < Settings.BudgetMs * 1.5);

        // The grass switch hides and shows them.
        Streamer.Tick(Focus, false);
        TestTrue(TEXT("Switched off, every square is hidden"), Algo::AllOf(Placed, [](const auto& Pair) { return !Pair.Value || Pair.Value->IsHidden(); }));
        Streamer.Tick(FarCorner(*Area), false);
        TestTrue(TEXT("Switched off, there is nothing to wait for"), Streamer.IsSettled());
        Streamer.Tick(Focus, true);
        TestTrue(TEXT("Switched on, every square shows"), Algo::AllOf(Placed, [](const auto& Pair) { return !Pair.Value || !Pair.Value->IsHidden(); }));

        // Hole 1 is holed and the next tee is far away: its squares are placed too, and hole 1's stay.
        const TArray<FVector> Far = FarCorner(*Area);
        Streamer.SetNextTee(Far[0]);
        TArray<double> NextTicks;
        TestTrue(TEXT("The streamer settles with the next tee"), Settle(Streamer, Focus, NextTicks, 180));
        const FIntPoint UnderNext(FMath::FloorToInt(Plan(Far[0]).X / OpenGolfCourseTurf::SquareM), FMath::FloorToInt(Plan(Far[0]).Y / OpenGolfCourseTurf::SquareM));
        TestTrue(TEXT("The square under the next tee is placed"), Streamer.PlacedSquares().Contains(UnderNext));
        TestTrue(TEXT("Hole 1's squares stay"), Algo::AllOf(Placed, [&](const auto& Pair) { return Streamer.PlacedSquares().Contains(Pair.Key); }));

        // The next hole starts: its line comes a frame before the camera moves, and the next tee's squares stay meanwhile.
        Streamer.SetHolePath({});
        Streamer.Tick(Focus, true);
        TestTrue(TEXT("The next tee's squares stay until play reaches them"), Streamer.PlacedSquares().Contains(UnderNext));

        // Play moves there: hole 1's squares go, new ones come.
        const TArray<FVector> Away = Far;
        TArray<double> AwayTicks;
        TestTrue(TEXT("The streamer settles again"), Settle(Streamer, Away, AwayTicks, 180));
        // Releasing a hole's worth of squares at once would hold the game thread for tens of milliseconds.
        TestTrue(FString::Printf(TEXT("Leaving hole 1, no tick holds the game thread for 5 ms (%.1f)"), FMath::Max(AwayTicks)), FMath::Max(AwayTicks) < 5.0);
        const TMap<FIntPoint, AActor*> After = Streamer.PlacedSquares();
        int32 Stayed = 0;
        for (const auto& [Square, Actor] : Placed)
            Stayed += After.Contains(Square) && !FOpenGolfTurfStreamer::Keeps(Square, {Plan(Away[0])}, {}, Streamer.RadiusM() + Settings.ReleaseMarginM, Settings.HoleRadiusM);
        TestEqual(TEXT("Squares play left behind are released"), Stayed, 0);
        int32 Released = 0, Destroyed = 0;
        for (const auto& [Square, Actor] : Placed)
            if (!After.Contains(Square) && Actor)
            {
                ++Released;
                Destroyed += !IsValid(Actor);
            }
        TestTrue(TEXT("Squares were released"), Released > 0);
        TestEqual(TEXT("Once settled, every released square's actor is gone"), Destroyed, Released);
    }
    int32 Left = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
        Left += It->ActorHasTag(FOpenGolfTurfStreamer::ActorTag);
    TestEqual(TEXT("A streamer takes its actors with it"), Left, 0);

    // Stopped while squares are still scattering.
    {
        FOpenGolfTurfStreamer Streamer(*Area, Settings);
        Streamer.SetHolePath(PathCm);
        Streamer.Tick(Focus, true);
        Streamer.Tick(Focus, true);
    }
    Left = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
        Left += It->ActorHasTag(FOpenGolfTurfStreamer::ActorTag);
    TestEqual(TEXT("Stopped mid-scatter, it leaves nothing behind"), Left, 0);
    Area->TurfPresets.Reset();
    return true;
}
#endif
