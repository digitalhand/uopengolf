// SPDX-License-Identifier: MIT
// Club Campestre's practice range beside hole 1, as built from mapping/edits/range.osc: the tee, the rough round it, the
// bunkers and a putting green level enough to putt on, all with the course's 3D grass (placed while playing, as on every
// hole), and no flag of their own. Training plays on the same range in its own map (TrainingRangeMapTest.cpp).
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "Misc/AutomationTest.h"
#include "OpenFairwayBall.h"
#include "OpenGolfFlagstickComponent.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTurfStreamer.h"

namespace CampestrePracticeRangeTest
{
    /** A point well inside each part, in the course's metres (Unreal: east, south). */
    struct FPart
    {
        const TCHAR* Name;
        FVector2D At;
        EOpenFairwaySurface Surface;
    };
    const FPart Parts[] = {{TEXT("tee"), {141.3, 415.3}, EOpenFairwaySurface::Fairway}, {TEXT("range fairway"), {251.6, 492.6}, EOpenFairwaySurface::Fairway},
        {TEXT("rough round the tee"), {168.2, 396.0}, EOpenFairwaySurface::Rough}, {TEXT("rough by the green"), {121.3, 470.4}, EOpenFairwaySurface::Rough},
        {TEXT("near bunker"), {193.4, 442.1}, EOpenFairwaySurface::Sand}, {TEXT("far bunker"), {201.2, 488.1}, EOpenFairwaySurface::Sand},
        {TEXT("green's bunker"), {109.1, 460.7}, EOpenFairwaySurface::Sand}, {TEXT("putting green"), {96.4, 458.7}, EOpenFairwaySurface::Green}};
    const FPart& Tee = Parts[0];
    const FPart& Green = Parts[7];
    /** The green is levelled to a 1.75% fall and the tee to 1% (the recipe's practice_ground), each by its median. */
    constexpr double MaxMedianGreenGrade = 0.02;
} // namespace CampestrePracticeRangeTest

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckCampestrePracticeRange, FAutomationTestBase*, Test);

bool FCheckCampestrePracticeRange::Update()
{
    using namespace CampestrePracticeRangeTest;
    UWorld* World = GEditor->GetEditorWorldContext().World();
    AOpenGolfTerrainArea* Area = nullptr;
    for (TActorIterator<AOpenGolfTerrainArea> It(World); It && !Area; ++It)
        Area = *It;
    // A map opened for the first time compiles its ground squares before they answer a trace.
    for (const FPart& Part : Parts)
    {
        FVector Ground, Normal;
        if (Area && GetCurrentRunTime() < 900 && !Area->GroundAt(FVector(Part.At * 100, 0), Ground, Normal))
            return false;
    }
    const auto* Course = LoadObject<UGolfCourseDefinition>(nullptr, TEXT("/CampestreSanJose/Course/DA_CampestreSanJose.DA_CampestreSanJose"));
    if (!Test->TestNotNull(TEXT("The course has a terrain"), Area) || !Test->TestNotNull(TEXT("Its definition"), Area->Definition.Get()) ||
        !Test->TestNotNull(TEXT("The course loads"), Course))
        return true;
    const UOpenGolfTerrainDefinition& Definition = *Area->Definition;

    auto* Ball = World->SpawnActor<AOpenFairwayBall>();
    Ball->bDrawTracer = false;
    for (const FPart& Part : Parts)
    {
        const UOpenGolfSurfacePreset* Surface = Definition.SurfaceAt(Part.At);
        Test->TestTrue(FString::Printf(TEXT("The %s is mapped"), Part.Name), Surface && Surface->Surface == Part.Surface);
        FVector Ground, Normal;
        if (!Test->TestTrue(FString::Printf(TEXT("The %s has ground"), Part.Name), Area->GroundAt(FVector(Part.At * 100, 0), Ground, Normal)))
            continue;
        Test->TestEqual(FString::Printf(TEXT("The %s stands at its mapped height (cm)"), Part.Name), Ground.Z, Definition.HeightAt(Part.At) * 100, 10.0);
        Ball->PlaceAt(Ground + FVector(0, 0, 10));
        Test->TestTrue(FString::Printf(TEXT("A ball on the %s lies on its surface"), Part.Name), Ball->GetResult().Surface == Part.Surface);
    }

    // The putting green: no hole's, and level enough to putt on.
    const FOpenGolfTerrainRegion* Region = Definition.Regions.FindByPredicate([](const FOpenGolfTerrainRegion& Each)
        { return Each.Surface && Each.Surface->Surface == EOpenFairwaySurface::Green && UOpenGolfTerrainDefinition::Contains(Each.OutlineM, Green.At); });
    if (Test->TestNotNull(TEXT("The putting green has an outline"), Region))
    {
        for (int32 Index = 0; Index < Course->Layout.Num(); ++Index)
            Test->TestFalse(FString::Printf(TEXT("Hole %d does not play to the putting green"), Course->ScorecardNumber(Index)),
                UOpenGolfTerrainDefinition::Contains(Region->OutlineM, FVector2D(Course->Layout[Index].CupCm) / 100));
        TArray<TPair<double, FVector2D>> Grades;
        const FBox2D Bounds(Region->OutlineM);
        for (double X = Bounds.Min.X; X <= Bounds.Max.X; ++X)
            for (double Y = Bounds.Min.Y; Y <= Bounds.Max.Y; ++Y)
                if (UOpenGolfTerrainDefinition::Contains(Region->OutlineM, FVector2D(X, Y)))
                {
                    const FVector Normal = Definition.NormalAt(FVector2D(X, Y));
                    Grades.Emplace(Normal.Size2D() / Normal.Z, FVector2D(X, Y));
                }
        Grades.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
        if (Test->TestTrue(TEXT("The putting green is big enough to putt on"), Grades.Num() > 300))
        {
            const double Median = Grades[Grades.Num() / 2].Key;
            Test->AddInfo(FString::Printf(TEXT("Putting green: %d m2, median grade %.2f%%, steepest %.2f%%"), Grades.Num(), Median * 100, Grades.Last().Key * 100));
            Test->TestTrue(TEXT("The putting green is level enough"), Median < MaxMedianGreenGrade);
            FVector Ground, Normal;
            Area->GroundAt(FVector(Grades.Last().Value * 100, 0), Ground, Normal);
            Ball->PlaceAt(Ground + FVector(0, 0, 10));
            const FVector Placed = Ball->GetActorLocation();
            for (int32 Frame = 0; Frame < 120; ++Frame)
                Ball->Tick(1.0f / 60);
            Test->TestTrue(TEXT("A ball stays where it is put on its steepest spot"), !Ball->IsMoving() && Ball->GetActorLocation().Equals(Placed, 0.1));
        }
    }
    Ball->Destroy();

    // The course's 3D grass, which keeps off tees and greens as on every hole: placed round the range as play would.
    if (!Test->TestTrue(TEXT("The course places its blades while playing"), !Area->TurfPresets.IsEmpty()))
        return true;
    FOpenGolfTurfStreamer Streamer(*Area, FOpenGolfTurfStreamSettings());
    TArray<FVector> Focus;
    for (const FPart& Part : Parts)
        Focus.Add(FVector(Part.At * 100, Definition.HeightAt(Part.At) * 100));
    const double Until = FPlatformTime::Seconds() + 120;
    do
    {
        Streamer.Tick(Focus, true);
        FPlatformProcess::Sleep(0.008f);
    } while (!Streamer.IsSettled() && FPlatformTime::Seconds() < Until);
    if (!Test->TestTrue(TEXT("The range's blades are placed"), Streamer.IsSettled()))
        return true;
    for (const FPart& Part : Parts)
    {
        if (Part.Surface == EOpenFairwaySurface::Sand)
            continue;
        int32 Blades = 0;
        const FVector Centre(Part.At * 100, Definition.HeightAt(Part.At) * 100);
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            const AActor* Actor = *It;
            if (!Actor->ActorHasTag(FOpenGolfTurfStreamer::ActorTag))
                continue;
            TArray<UInstancedStaticMeshComponent*> Meshes;
            Actor->GetComponents(Meshes);
            for (const auto* Mesh : Meshes)
                if (Mesh->Bounds.GetBox().ExpandBy(300).IsInside(Centre))
                    Blades += Mesh->GetInstancesOverlappingSphere(Centre, 200).Num();
        }
        if (&Part == &Tee || &Part == &Green)
            Test->TestEqual(FString::Printf(TEXT("The %s is smooth turf"), Part.Name), Blades, 0);
        else
            Test->TestTrue(FString::Printf(TEXT("The %s has 3D grass (%d pieces within 2 m)"), Part.Name, Blades), Blades > 10);
    }
    // No flag of the range's own: a second one could be taken for the hole's.
    int32 Flags = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
        Flags += It->FindComponentByClass<UOpenGolfFlagstickComponent>() ? 1 : 0;
    Test->TestEqual(TEXT("The course's one flag is the only one"), Flags, 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCampestrePracticeRangeTest, "UOpenGolf.Course.CampestreSanJose.PracticeRange",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCampestrePracticeRangeTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TEXT("/CampestreSanJose/Course/L_CampestreSanJose"), false, true))
        return false;
    ADD_LATENT_AUTOMATION_COMMAND(FCheckCampestrePracticeRange(this));
    return true;
}
#endif
