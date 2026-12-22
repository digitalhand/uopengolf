// SPDX-License-Identifier: MIT
// Blades placed while playing must match the baked ones: Campestre's hole 1 squares are scattered the runtime way (a
// terrain window per square, the ground read from the built squares' collision triangles, the scatter on worker
// threads) and every blade is matched with its baked twin. The course keeps no baked blades, so the editor's hole
// preview bakes hole 1's squares for the test, grounded with traces as Training's bake is, and is taken out again.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Async/ParallelFor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfCourseTurf.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTerrainBuilder.h"

namespace CampestreRuntimeTurfTest
{
    const TCHAR* const Map = TEXT("/CampestreSanJose/Course/L_CampestreSanJose");
    const TCHAR* const CoursePath = TEXT("/CampestreSanJose/Course/DA_CampestreSanJose.DA_CampestreSanJose");
    const TCHAR* const PresetNames[] = {TEXT("DA_TurfFairwayTrainingGrass"), TEXT("DA_TurfCollarGrass"), TEXT("DA_TurfFirstCutTrainingGrass"),
        TEXT("DA_TurfRoughPrimaryGrass"), TEXT("DA_TurfRoughPrimaryTuftGrass")};
    /** As the hole preview: squares within this of the line from the tees through the aim points to the cup. */
    constexpr double RadiusM = 70.0;

    double DistanceToPath(const TArray<FVector2D>& PathM, FVector2D PointM)
    {
        double Best = FVector2D::Distance(PathM[0], PointM);
        for (int32 I = 1; I < PathM.Num(); ++I)
            Best = FMath::Min(Best, FMath::Sqrt(FMath::PointDistToSegmentSquared(FVector(PointM, 0), FVector(PathM[I - 1], 0), FVector(PathM[I], 0))));
        return Best;
    }

    double Quantile(TArray<double>& Values, double Q)
    {
        if (Values.IsEmpty())
            return 0;
        Values.Sort();
        return Values[FMath::Min(Values.Num() - 1, int32(Q * Values.Num()))];
    }

    struct FSquare
    {
        FIntPoint Coordinates;
        UOpenGolfTerrainDefinition* Window = nullptr;
        OpenGolfCourseTurf::FGroundMesh Ground;
        OpenGolfCourseTurf::FBatches Batches;
        FString Error;
        bool bOk = false;
        double WindowS = 0, GroundS = 0, GroundReadS = 0, ScatterS = 0;
        TArray<double> PresetS;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCampestreRuntimeTurfTest, "UOpenGolf.Course.CampestreSanJose.RuntimeTurf",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCampestreRuntimeTurfTest::RunTest(const FString&)
{
    using namespace CampestreRuntimeTurfTest;
    if (!FEditorFileUtils::LoadMap(Map, false, true))
        return false;
    UWorld* World = GEditor->GetEditorWorldContext().World();
    const UGolfCourseDefinition* Course = LoadObject<UGolfCourseDefinition>(nullptr, CoursePath);
    AOpenGolfTerrainArea* Area = nullptr;
    for (TActorIterator<AOpenGolfTerrainArea> It(World); It && !Area; ++It)
        Area = *It;
    if (!TestNotNull(TEXT("Course"), Course) || !TestNotNull(TEXT("Terrain area"), Area) || !TestNotNull(TEXT("Definition"), Area->Definition.Get())
        || !TestTrue(TEXT("Hole 1"), !Course->Layout.IsEmpty()))
        return false;
    TArray<const UOpenGolfVegetationPreset*> Presets;
    for (const TCHAR* Name : PresetNames)
        Presets.Add(LoadObject<UOpenGolfVegetationPreset>(nullptr, *FString::Printf(TEXT("/OpenGolfSavanna/CutTurf/Presets/%s.%s"), Name, Name)));
    if (!TestFalse(TEXT("Every blade preset loads"), Presets.Contains(nullptr)))
        return false;

    const FTransform Terrain = Area->GetActorTransform();
    const UOpenGolfTerrainDefinition& Definition = *Area->Definition;
    const FGolfCourseHole& Hole = Course->Layout[0];
    TArray<FVector2D> PathM;
    auto Plan = [&Terrain](const FVector& Cm) { return FVector2D(Terrain.InverseTransformPosition(Cm) / 100); };
    for (const FGolfCourseTee& Tee : Hole.Tees)
        PathM.Add(Plan(Tee.PositionCm));
    for (const FVector& Aim : Hole.RoutingCm)
        PathM.Add(Plan(Aim));
    PathM.Add(Plan(Hole.CupCm));

    const OpenGolfCourseTurf::FGroundSquares GroundBySquare = OpenGolfCourseTurf::GroundSquares(*Area);
    // The bake of hole 1's squares, as the hole preview places it (the squares chosen below), every blade by mesh and
    // plan point. Several presets may place the same mesh at one point: every baked blade there is a candidate twin.
    TMap<UStaticMesh*, TMap<FIntPoint, TArray<FTransform, TInlineAllocator<2>>>> BakedByMesh;
    int32 BakedCount = 0;
    {
        TArray<UOpenGolfVegetationPreset*> Baking;
        for (const UOpenGolfVegetationPreset* Preset : Presets)
            Baking.Add(const_cast<UOpenGolfVegetationPreset*>(Preset));
        int32 Instances = 0;
        FString Error;
        const bool bWasDirty = World->GetOutermost()->IsDirty();
        if (!TestTrue(FString::Printf(TEXT("The hole preview bakes hole 1: %s"), *Error),
                UOpenGolfTerrainBuilder::PlaceTurfPreview(Area, Baking, {}, PathM, RadiusM, TEXT("TurfPreview/Test"), Instances, Error)))
            return false;
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            if (!It->GetActorLabel().StartsWith(TEXT("TurfPreview_")))
                continue;
            TArray<UInstancedStaticMeshComponent*> Components;
            It->GetComponents(Components);
            for (const UInstancedStaticMeshComponent* Component : Components)
            {
                TMap<FIntPoint, TArray<FTransform, TInlineAllocator<2>>>& ByPoint = BakedByMesh.FindOrAdd(Component->GetStaticMesh());
                for (int32 I = 0; I < Component->GetInstanceCount(); ++I)
                {
                    FTransform Transform;
                    Component->GetInstanceTransform(I, Transform, true);
                    ByPoint.FindOrAdd(FIntPoint(FMath::RoundToInt(Transform.GetLocation().X * 10), FMath::RoundToInt(Transform.GetLocation().Y * 10))).Add(Transform);
                    ++BakedCount;
                }
            }
        }
        TestEqual(TEXT("Every baked blade is read"), BakedCount, Instances);
        UOpenGolfTerrainBuilder::RemoveTurfPreview(Area);
        // The map is left as it was loaded.
        World->GetOutermost()->SetDirtyFlag(bWasDirty);
    }

    // Hole 1's squares, as the hole preview chose them.
    const FBox2D Reach = FBox2D(PathM).ExpandBy(RadiusM);
    TArray<FSquare> Squares;
    for (int32 Y = FMath::FloorToInt(Reach.Min.Y / OpenGolfCourseTurf::SquareM); Y <= FMath::FloorToInt(Reach.Max.Y / OpenGolfCourseTurf::SquareM); ++Y)
        for (int32 X = FMath::FloorToInt(Reach.Min.X / OpenGolfCourseTurf::SquareM); X <= FMath::FloorToInt(Reach.Max.X / OpenGolfCourseTurf::SquareM); ++X)
            if (DistanceToPath(PathM, OpenGolfCourseTurf::SquareBox({X, Y}).GetCenter()) <= RadiusM + OpenGolfCourseTurf::SquareM * 0.5 * UE_SQRT_2)
                Squares.Emplace_GetRef().Coordinates = FIntPoint(X, Y);
    AddInfo(FString::Printf(TEXT("Hole 1: %d squares"), Squares.Num()));

    // Game thread: a window and the ground for each square.
    const double Margin = OpenGolfCourseTurf::GrassReachM(Presets);
    const bool bNearPlayOnly = OpenGolfCourseTurf::PlacesNearPlayOnly(Presets);
    for (FSquare& Square : Squares)
    {
        double Start = FPlatformTime::Seconds();
        Square.Window = Definition.MakeWindow(OpenGolfCourseTurf::SquareBox(Square.Coordinates), Margin);
        Square.Window->AddToRoot();
        Square.WindowS = FPlatformTime::Seconds() - Start;
        Start = FPlatformTime::Seconds();
        OpenGolfCourseTurf::AddSquareGround(Square.Ground, GroundBySquare, Terrain, Square.Coordinates);
        Square.GroundS = FPlatformTime::Seconds() - Start;
    }

    // Workers: the scatter, all squares at once.
    const double ScatterStart = FPlatformTime::Seconds();
    ParallelFor(Squares.Num(), [&](int32 Index)
    {
        FSquare& Square = Squares[Index];
        double Start = FPlatformTime::Seconds();
        // Reading the triangles runs here too, as it does while playing.
        Square.Ground.Finish();
        Square.GroundReadS = FPlatformTime::Seconds() - Start;
        Start = FPlatformTime::Seconds();
        if (!OpenGolfCourseTurf::SquareMayHaveBlades(*Square.Window, Square.Coordinates, Margin, bNearPlayOnly))
            Square.bOk = true;
        else
        {
            Square.bOk = true;
            // One preset at a time, to see which costs most; the batches are the same as one call with all of them.
            for (const UOpenGolfVegetationPreset* Preset : Presets)
            {
                const double PresetStart = FPlatformTime::Seconds();
                Square.bOk &= OpenGolfCourseTurf::ScatterSquare(*Square.Window, Square.Coordinates, {Preset}, Terrain,
                    [&Square](const FVector& Probe, FVector& Position, FVector& Normal) { return Square.Ground.GroundAt(Probe, Position, Normal); },
                    Square.Batches, Square.Error);
                Square.PresetS.Add(FPlatformTime::Seconds() - PresetStart);
            }
        }
        Square.ScatterS = FPlatformTime::Seconds() - Start;
    });
    const double ScatterWallS = FPlatformTime::Seconds() - ScatterStart;

    // What the costliest squares' windows hold.
    {
        TArray<const FSquare*> ByCost;
        for (const FSquare& Square : Squares)
            ByCost.Add(&Square);
        ByCost.Sort([](const FSquare& A, const FSquare& B) { return A.ScatterS > B.ScatterS; });
        for (int32 I = 0; I < FMath::Min(3, ByCost.Num()); ++I)
        {
            const FSquare& Square = *ByCost[I];
            int32 Vertices = 0, Largest = 0, BedVertices = 0;
            for (const FOpenGolfTerrainRegion& Region : Square.Window->Regions)
            {
                Vertices += Region.OutlineM.Num();
                Largest = FMath::Max(Largest, Region.OutlineM.Num());
            }
            for (const FOpenGolfWaterBed& Bed : Square.Window->WaterBeds)
                BedVertices += Bed.OutlineM.Num();
            FString PerPreset;
            for (int32 P = 0; P < Square.PresetS.Num(); ++P)
                PerPreset += FString::Printf(TEXT(" %s=%.0fms"), PresetNames[P], 1000 * Square.PresetS[P]);
            // A sample of the per-point queries the scatter makes.
            const FVector2D Center = OpenGolfCourseTurf::SquareBox(Square.Coordinates).GetCenter();
            constexpr int32 Samples = 2000;
            double Start = FPlatformTime::Seconds();
            double Sink = 0;
            for (int32 S = 0; S < Samples; ++S)
                Sink += Square.Window->DistanceFromPlay(Center + FVector2D(S % 50, S / 50) * 0.5);
            const double PlayUs = 1e6 * (FPlatformTime::Seconds() - Start) / Samples;
            Start = FPlatformTime::Seconds();
            for (int32 S = 0; S < Samples; ++S)
                Sink += Square.Window->HeightAt(Center + FVector2D(S % 50, S / 50) * 0.5);
            const double HeightUs = 1e6 * (FPlatformTime::Seconds() - Start) / Samples;
            Start = FPlatformTime::Seconds();
            for (int32 S = 0; S < Samples; ++S)
                Sink += Square.Window->SurfaceAt(Center + FVector2D(S % 50, S / 50) * 0.5) != nullptr;
            const double SurfaceUs = 1e6 * (FPlatformTime::Seconds() - Start) / Samples;
            AddInfo(FString::Printf(TEXT("RUNTIME_TURF square %d,%d scatter=%.0fms regions=%d vertices=%d largest=%d beds=%d bed_vertices=%d us: play=%.1f height=%.1f surface=%.1f (%g)%s"),
                Square.Coordinates.X, Square.Coordinates.Y, 1000 * Square.ScatterS, Square.Window->Regions.Num(), Vertices, Largest,
                Square.Window->WaterBeds.Num(), BedVertices, PlayUs, HeightUs, SurfaceUs, Sink > 0 ? 1.0 : 0.0, *PerPreset));
        }
    }

    // Match every runtime blade with the baked blade of the same mesh at the same plan point.
    int32 RuntimeCount = 0, Matched = 0;
    TArray<double> Heights, Angles;
    int32 Tilted = 0, TiltedOnCrease = 0, TraceAgreesRuntime = 0, TraceAgreesBaked = 0, TraceAgreesNeither = 0;
    double WindowS = 0, GroundS = 0, GroundReadS = 0, ScatterS = 0, WorstScatterS = 0, CreateS = 0, WorstCreateS = 0;
    int32 Triangles = 0;
    for (FSquare& Square : Squares)
    {
        TestTrue(FString::Printf(TEXT("Square %d,%d scatters: %s"), Square.Coordinates.X, Square.Coordinates.Y, *Square.Error), Square.bOk);
        WindowS += Square.WindowS;
        GroundS += Square.GroundS;
        GroundReadS += Square.GroundReadS;
        ScatterS += Square.ScatterS;
        WorstScatterS = FMath::Max(WorstScatterS, Square.ScatterS);
        Triangles += Square.Ground.NumTriangles();
        for (const auto& [Key, Transforms] : Square.Batches)
        {
            RuntimeCount += Transforms.Num();
            const auto* ByPoint = BakedByMesh.Find(Key.Value);
            for (const FTransform& Transform : Transforms)
            {
                const FIntPoint Point(FMath::RoundToInt(Transform.GetLocation().X * 10), FMath::RoundToInt(Transform.GetLocation().Y * 10));
                // The twin is the candidate nearest in place and turn.
                const FTransform* Twin = nullptr;
                double TwinScore = TNumericLimits<double>::Max();
                for (int32 DY = -1; DY <= 1 && ByPoint; ++DY)
                    for (int32 DX = -1; DX <= 1; ++DX)
                        if (const auto* Candidates = ByPoint->Find(Point + FIntPoint(DX, DY)))
                            for (const FTransform& Candidate : *Candidates)
                            {
                                const double Score = FVector::Distance(Candidate.GetLocation(), Transform.GetLocation()) + Candidate.GetRotation().AngularDistance(Transform.GetRotation());
                                if (Score < TwinScore)
                                {
                                    TwinScore = Score;
                                    Twin = &Candidate;
                                }
                            }
                if (!Twin)
                    continue;
                ++Matched;
                Heights.Add(FMath::Abs(Transform.GetLocation().Z - Twin->GetLocation().Z));
                const double Angle = FMath::RadiansToDegrees(Transform.GetRotation().AngularDistance(Twin->GetRotation()));
                Angles.Add(Angle);
                if (Angle > 0.1)
                {
                    // Where two faces meet, a trace may answer with either: the ground a millimetre to each side of the point
                    // the blade was grounded at (its place before the sink) shows a crease.
                    ++Tilted;
                    const FVector Up = Transform.GetRotation().GetUpVector();
                    const FVector Probe = Transform.GetLocation() + Up * (Key.Key->TileSinkM * 100.0) + FVector(0, 0, 100);
                    FVector Position, First, Normal;
                    bool bCrease = false;
                    if (Square.Ground.GroundAt(Probe, Position, First))
                        for (const FVector Offset : {FVector(0.1, 0, 0), FVector(-0.1, 0, 0), FVector(0, 0.1, 0), FVector(0, -0.1, 0)})
                            bCrease |= Square.Ground.GroundAt(Probe + Offset, Position, Normal) && FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Normal, First), -1.0, 1.0))) > 0.05;
                    TiltedOnCrease += bCrease;
                    // Which of the two a trace at the same point agrees with now.
                    FVector TracedAt, TracedNormal;
                    if (Area->GroundAt(Probe, TracedAt, TracedNormal))
                    {
                        auto Degrees = [](const FVector& A, const FVector& B) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A, B), -1.0, 1.0))); };
                        const bool bRuntime = Degrees(TracedNormal, Up) < 0.01, bBaked = Degrees(TracedNormal, Twin->GetRotation().GetUpVector()) < 0.01;
                        TraceAgreesRuntime += bRuntime;
                        TraceAgreesBaked += bBaked && !bRuntime;
                        TraceAgreesNeither += !bRuntime && !bBaked;
                    }
                }
            }
        }

        // What the game thread pays to show a square: its components, made and filled.
        const double Start = FPlatformTime::Seconds();
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transient;
        AActor* Host = World->SpawnActor<AActor>(Params);
        auto* Root = NewObject<USceneComponent>(Host, TEXT("Root"));
        Root->SetMobility(EComponentMobility::Static);
        Host->SetRootComponent(Root);
        Root->RegisterComponent();
        for (const auto& [Key, Transforms] : Square.Batches)
        {
            UInstancedStaticMeshComponent* Blades = OpenGolfCourseTurf::NewBlades(*Host, *Key.Key, Key.Value, {});
            Blades->SetupAttachment(Root);
            Blades->AddInstances(Transforms, false, true);
            Blades->RegisterComponent();
        }
        const double Created = FPlatformTime::Seconds() - Start;
        CreateS += Created;
        WorstCreateS = FMath::Max(WorstCreateS, Created);
        World->DestroyActor(Host);
        Square.Window->RemoveFromRoot();
        Square.Window->MarkAsGarbage();
    }

    Heights.Sort();
    Angles.Sort();
    const double Within1Cm = Heights.IsEmpty() ? 0 : double(Heights.FilterByPredicate([](double H) { return H < 1.0; }).Num()) / Heights.Num();
    AddInfo(FString::Printf(TEXT("RUNTIME_TURF squares=%d baked=%d runtime=%d matched=%d (%.4f of baked, %.4f of runtime)"),
        Squares.Num(), BakedCount, RuntimeCount, Matched, BakedCount ? double(Matched) / BakedCount : 0.0, RuntimeCount ? double(Matched) / RuntimeCount : 0.0));
    AddInfo(FString::Printf(TEXT("RUNTIME_TURF tilted blades not on a crease: %d; a trace there now agrees with runtime %d, with the bake %d, with neither %d"),
        Tilted - TiltedOnCrease, TraceAgreesRuntime, TraceAgreesBaked, TraceAgreesNeither));
    AddInfo(FString::Printf(TEXT("RUNTIME_TURF height_cm p50=%.4f p99=%.4f p999=%.4f max=%.4f within_1cm=%.5f angle_deg p50=%.4f p95=%.4f p99=%.4f max=%.4f tilted_over_0.1deg=%d (%.4f) of_them_on_a_crease=%d"),
        Quantile(Heights, 0.5), Quantile(Heights, 0.99), Quantile(Heights, 0.999), Heights.IsEmpty() ? 0.0 : Heights.Last(), Within1Cm,
        Quantile(Angles, 0.5), Quantile(Angles, 0.95), Quantile(Angles, 0.99), Angles.IsEmpty() ? 0.0 : Angles.Last(), Tilted,
        Matched ? double(Tilted) / Matched : 0.0, TiltedOnCrease));
    AddInfo(FString::Printf(TEXT("RUNTIME_TURF per_square_ms game thread: window=%.1f ground=%.1f create=%.1f (worst %.1f); workers: ground=%.1f scatter=%.1f (worst %.1f); scatter wall for all %.1f ms; %d ground triangles"),
        1000 * WindowS / Squares.Num(), 1000 * GroundS / Squares.Num(), 1000 * CreateS / Squares.Num(), 1000 * WorstCreateS,
        1000 * GroundReadS / Squares.Num(), 1000 * ScatterS / Squares.Num(), 1000 * WorstScatterS,
        1000 * ScatterWallS, Triangles));
    TestTrue(TEXT("Hole 1 has squares"), Squares.Num() > 0);
    TestTrue(TEXT("Runtime placement finds every baked blade (99.9%)"), BakedCount > 0 && Matched >= 0.999 * BakedCount);
    TestTrue(TEXT("Runtime placement adds no blades the bake lacks (99.9%)"), RuntimeCount > 0 && Matched >= 0.999 * RuntimeCount);
    TestTrue(TEXT("Every matched blade stands within 1 cm of its baked twin"), Within1Cm == 1.0);
    // Where faces meet, a trace takes either face's normal and the bake's traces did not always take the same one; off
    // those points a blade tilts as its baked twin does.
    TestTrue(TEXT("Blades tilt as their baked twins do, except where faces meet"), Tilted - TiltedOnCrease <= Matched / 1000);
    // Placed while playing, a square must be ready well before the player reaches it.
    TestTrue(TEXT("Hole 1's squares scatter in under a second each on average"), ScatterS / Squares.Num() < 1.0);
    return true;
}
#endif
