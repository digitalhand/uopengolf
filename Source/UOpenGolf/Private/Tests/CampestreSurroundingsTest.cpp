// SPDX-License-Identifier: MIT
// Club Campestre's ground and surroundings as built (build_course.py with the site recipe's backdrop and ocean): the
// survey tiles join without a seam, all 18 holes are built and hole 17's heights match the prepared survey, every tee and
// cup is in bounds, the backdrop meets the course squares vertex for vertex and reaches the horizon, and the ocean lies off
// the real shore inside a Water Zone with a far sea.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "MeshDescription.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfOcean.h"
#include "OpenFairwayTypes.h"
#include "OpenGolfTerrain.h"
#include "WaterBodyOceanActor.h"
#include "WaterMeshComponent.h"
#include "WaterZoneActor.h"

namespace CampestreSurroundingsTest
{
    const TCHAR* const Map = TEXT("/CampestreSanJose/Course/L_CampestreSanJose");
    const TCHAR* const CoursePath = TEXT("/CampestreSanJose/Course/DA_CampestreSanJose.DA_CampestreSanJose");
    /** The course datum, metres above sea level (the site recipe's origin). */
    constexpr double DatumM = 50.0;
    constexpr double TileCm = 6400.0;

    /** Each vertex of Actor's mesh in world cm. */
    TArray<FVector> Vertices(const AStaticMeshActor& Actor)
    {
        TArray<FVector> Result;
        const UStaticMesh* Mesh = Actor.GetStaticMeshComponent()->GetStaticMesh();
        const FMeshDescription* Description = Mesh ? const_cast<UStaticMesh*>(Mesh)->GetMeshDescription(0) : nullptr;
        if (!Description)
            return Result;
        const auto Positions = Description->GetVertexPositions();
        for (const FVertexID Vertex : Description->Vertices().GetElementIDs())
            Result.Add(Actor.GetActorTransform().TransformPosition(FVector(Positions[Vertex])));
        return Result;
    }

    bool Contains(const TArray<FVector2D>& Outline, FVector2D Point)
    {
        bool bInside = false;
        for (int32 I = 0, J = Outline.Num() - 1; I < Outline.Num(); J = I++)
            if ((Outline[I].Y > Point.Y) != (Outline[J].Y > Point.Y) &&
                Point.X < Outline[J].X + (Point.Y - Outline[J].Y) * (Outline[I].X - Outline[J].X) / (Outline[I].Y - Outline[J].Y))
                bInside = !bInside;
        return bInside;
    }

    /** The grid's typical step between neighbouring columns and its largest, in metres. */
    void ColumnSteps(const UOpenGolfTerrainDefinition& D, double& Median, double& Worst)
    {
        TArray<double> Steps;
        for (int32 X = 0; X + 1 < D.ElevationSize.X; ++X)
        {
            double Sum = 0;
            for (int32 Y = 0; Y < D.ElevationSize.Y; ++Y)
                Sum += FMath::Abs(D.ElevationM[Y * D.ElevationSize.X + X + 1] - D.ElevationM[Y * D.ElevationSize.X + X]);
            Steps.Add(Sum / D.ElevationSize.Y);
        }
        Worst = FMath::Max(Steps);
        Steps.Sort();
        Median = Steps[Steps.Num() / 2];
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCampestreSurroundingsTest, "UOpenGolf.Course.CampestreSanJose.Surroundings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCampestreSurroundingsTest::RunTest(const FString&)
{
    using namespace CampestreSurroundingsTest;
    if (!FEditorFileUtils::LoadMap(Map, false, true))
        return false;
    UWorld* World = GEditor->GetEditorWorldContext().World();
    AOpenGolfTerrainArea* Area = nullptr;
    for (TActorIterator<AOpenGolfTerrainArea> It(World); It && !Area; ++It)
        Area = *It;
    const auto* Course = LoadObject<UGolfCourseDefinition>(nullptr, CoursePath);
    if (!TestNotNull(TEXT("The course has a terrain"), Area) || !TestNotNull(TEXT("Its definition"), Area->Definition.Get()) ||
        !TestNotNull(TEXT("The course loads"), Course) || !TestEqual(TEXT("All 18 holes"), Course->Layout.Num(), 18))
        return false;
    const UOpenGolfTerrainDefinition& D = *Area->Definition;

    // The survey: its two tiles join without a step, the sea is carved into a bed, and hole 17 sits where the survey has
    // it (the Black tee 79.9 m and the cup 60.7 m above the sea: elevation_check.json).
    double Median = 0, Worst = 0;
    ColumnSteps(D, Median, Worst);
    AddInfo(FString::Printf(TEXT("Survey column steps: typical %.3f m, largest %.3f m"), Median, Worst));
    TestTrue(TEXT("No column of the survey steps three times the typical step"), Worst < 3 * Median);
    const FVector2D SeaCorner = D.ElevationOriginM + FVector2D(D.ElevationSize - FIntPoint(1, 1)) * D.ElevationSpacingM;
    TestTrue(TEXT("The survey's open sea is carved into a seabed"), D.HeightAt(SeaCorner) + DatumM < -1.0);
    const FGolfCourseHole& Hole = Course->Layout[16];
    const FGolfCourseTee* Black = Hole.Tees.FindByPredicate([](const FGolfCourseTee& Tee) { return Tee.SetName == TEXT("Black"); });
    if (TestNotNull(TEXT("The hole has a Black tee"), Black))
    {
        const double TeeM = D.HeightAt(FVector2D(Black->PositionCm) / 100) + DatumM, CupM = D.HeightAt(FVector2D(Hole.CupCm) / 100) + DatumM;
        AddInfo(FString::Printf(TEXT("Black tee %.2f m, cup %.2f m above the sea"), TeeM, CupM));
        TestEqual(TEXT("The Black tee stands where the survey has it"), TeeM, 79.87, 0.3);
        TestEqual(TEXT("The cup sits where the survey has it"), CupM, 60.66, 0.3);
    }

    // Out of bounds, by the author's out-of-bounds lines or, on a hole without one, the built area's edge: every tee and
    // cup is in bounds and a ball far off the course is out.
    for (int32 Index = 0; Index < Course->Layout.Num(); ++Index)
    {
        const int32 Number = Course->ScorecardNumber(Index);
        const FGolfCourseHole& Each = Course->Layout[Index];
        TestEqual(FString::Printf(TEXT("Hole %d: the cup is in bounds"), Number),
            OpenGolfPlay::PenaltyAt(World, Course, Number, FOpenFairwayShotResult(), Each.CupCm), EGolfPenalty::None);
        for (const FGolfCourseTee& Tee : Each.Tees)
            TestEqual(FString::Printf(TEXT("Hole %d: the %s tee is in bounds"), Number, *Tee.SetName.ToString()),
                OpenGolfPlay::PenaltyAt(World, Course, Number, FOpenFairwayShotResult(), Tee.PositionCm), EGolfPenalty::None);
        TestEqual(FString::Printf(TEXT("Hole %d: a ball 5 km off the cup is out of bounds"), Number),
            OpenGolfPlay::PenaltyAt(World, Course, Number, FOpenFairwayShotResult(), Each.CupCm + FVector(5.0e5, 0, 0)),
            EGolfPenalty::OutOfBounds);
    }

    // The squares and the backdrop.
    FIntPoint Min(TNumericLimits<int32>::Max()), Max(TNumericLimits<int32>::Lowest());
    TArray<AStaticMeshActor*> Squares, Near, Far;
    for (AActor* Actor : Area->GeneratedActors)
    {
        auto* Ground = Cast<AStaticMeshActor>(Actor);
        if (!IsValid(Ground))
            continue;
        if (Ground->ActorHasTag(AOpenGolfTerrainArea::BackdropTag))
        {
            (Ground->GetStaticMeshComponent()->GetCollisionEnabled() == ECollisionEnabled::NoCollision ? Far : Near).Add(Ground);
            continue;
        }
        for (const FName& Tag : Ground->Tags)
        {
            // A square's tag: Tile_<x>_<y> (OpenGolfAssetNames::TileTag).
            TArray<FString> Parts;
            Tag.ToString().ParseIntoArray(Parts, TEXT("_"));
            if (Parts.Num() == 3 && Parts[0] == TEXT("Tile") && Parts[1].IsNumeric() && Parts[2].IsNumeric())
            {
                const FIntPoint Square(FCString::Atoi(*Parts[1]), FCString::Atoi(*Parts[2]));
                Min = Min.ComponentMin(Square);
                Max = Max.ComponentMax(Square);
                Squares.Add(Ground);
            }
        }
    }
    if (!TestTrue(TEXT("The course has ground squares"), !Squares.IsEmpty()) ||
        !TestTrue(TEXT("The backdrop has near ground with collision"), !Near.IsEmpty()) ||
        !TestTrue(TEXT("And far ground without"), !Far.IsEmpty()))
        return false;
    const FBox2D Rect(FVector2D(Min) * TileCm, FVector2D(Max + FIntPoint(1, 1)) * TileCm);
    // The squares' own vertices round the tee and the cup stand at the definition's heights. (Their collision under play
    // is the round test's: a map just opened in the editor answers no traces until physics has run.)
    if (Black)
        for (const FVector2D Point : {FVector2D(Black->PositionCm), FVector2D(Hole.CupCm)})
        {
            int32 Checked = 0;
            double WorstCm = 0;
            for (const AStaticMeshActor* Ground : Squares)
                for (const FVector& P : Vertices(*Ground))
                    if (FVector2D::Distance(FVector2D(P), Point) < 300.0)
                    {
                        ++Checked;
                        WorstCm = FMath::Max(WorstCm, FMath::Abs(P.Z - D.HeightAt(FVector2D(P) / 100) * 100));
                    }
            TestTrue(TEXT("The built ground is there"), Checked > 0);
            TestTrue(FString::Printf(TEXT("The built ground follows the definition (%d vertices, worst %.1f cm)"), Checked, WorstCm), WorstCm < 10.0);
        }
    for (const AStaticMeshActor* Ground : Far)
        TestFalse(TEXT("Far ground casts no shadow"), Ground->GetStaticMeshComponent()->CastShadow);

    auto OnEdge = [&Rect](const FVector& P)
    {
        return FMath::IsNearlyEqual(P.X, Rect.Min.X, 0.5) || FMath::IsNearlyEqual(P.X, Rect.Max.X, 0.5) ||
            FMath::IsNearlyEqual(P.Y, Rect.Min.Y, 0.5) || FMath::IsNearlyEqual(P.Y, Rect.Max.Y, 0.5);
    };
    auto Key = [](const FVector& P) { return FIntPoint(FMath::RoundToInt(P.X * 10), FMath::RoundToInt(P.Y * 10)); };
    TMap<FIntPoint, double> SquareEdge, BackdropEdge;
    for (const AStaticMeshActor* Ground : Squares)
        for (const FVector& P : Vertices(*Ground))
            if (OnEdge(P) && Rect.ExpandBy(1.0).IsInside(FVector2D(P)))
                SquareEdge.Add(Key(P), P.Z);
    int32 Inside = 0;
    FBox Reach(ForceInit);
    for (const TArray<AStaticMeshActor*>* Set : {&Near, &Far})
        for (const AStaticMeshActor* Ground : *Set)
        {
            // Far ground has no collision: count non-colliding components too.
            Reach += Ground->GetComponentsBoundingBox(true);
            for (const FVector& P : Vertices(*Ground))
            {
                Inside += Rect.ExpandBy(-1.0).IsInside(FVector2D(P));
                if (OnEdge(P) && Rect.ExpandBy(1.0).IsInside(FVector2D(P)))
                    BackdropEdge.Add(Key(P), P.Z);
            }
        }
    TestEqual(TEXT("The backdrop leaves the squares to themselves"), Inside, 0);
    int32 Unmatched = 0;
    for (const auto& [Point, Z] : SquareEdge)
    {
        const double* Other = BackdropEdge.Find(Point);
        Unmatched += !Other || !FMath::IsNearlyEqual(*Other, Z, 0.1);
    }
    AddInfo(FString::Printf(TEXT("%d square edge vertices, %d backdrop edge vertices"), SquareEdge.Num(), BackdropEdge.Num()));
    TestEqual(TEXT("The backdrop meets every square edge vertex at its height"), Unmatched, 0);
    TestEqual(TEXT("And adds none of its own there"), BackdropEdge.Num(), SquareEdge.Num());
    const FVector2D Centre = Rect.GetCenter();
    AddInfo(FString::Printf(TEXT("%d near and %d far backdrop chunks reach %s to %s (course centre %s)"), Near.Num(), Far.Num(),
        *FVector2D(Reach.Min).ToString(), *FVector2D(Reach.Max).ToString(), *Centre.ToString()));
    TestTrue(TEXT("The backdrop reaches 19 km from the course every way"),
        FBox2D(FVector2D(Reach.Min), FVector2D(Reach.Max)).IsInside(FBox2D(Centre - FVector2D(1.9e6), Centre + FVector2D(1.9e6))));

    // The sea.
    TArray<AOpenGolfOcean*> Seas;
    for (TActorIterator<AOpenGolfOcean> It(World); It; ++It)
        Seas.Add(*It);
    if (!TestEqual(TEXT("One ocean"), Seas.Num(), 1) || !TestNotNull(TEXT("Drawn by the Water plugin"), Seas[0]->GetOcean()))
        return false;
    const AOpenGolfOcean& Sea = *Seas[0];
    TestEqual(TEXT("At sea level"), Sea.GetOcean()->GetActorLocation().Z, -DatumM * 100, 1.0);
    // The sea is drawn inside its zone around the land; beyond the zone, under the inland holes, it lies below the ground.
    auto InSea = [&Sea](FVector2D Point) { return Sea.ZoneCm.IsInside(Point) && !Contains(Sea.LandCm, Point); };
    int32 OnLand = 0;
    for (int32 Index = 0; Index < Course->Layout.Num(); ++Index)
    {
        const FGolfCourseHole& Each = Course->Layout[Index];
        OnLand += Contains(Sea.LandCm, FVector2D(Each.CupCm));
        TestFalse(FString::Printf(TEXT("Hole %d: the cup is not in the sea"), Course->ScorecardNumber(Index)), InSea(FVector2D(Each.CupCm)));
        for (const FGolfCourseTee& Tee : Each.Tees)
            TestFalse(FString::Printf(TEXT("Hole %d: the %s tee is not in the sea"), Course->ScorecardNumber(Index), *Tee.SetName.ToString()),
                InSea(FVector2D(Tee.PositionCm)));
    }
    AddInfo(FString::Printf(TEXT("%d of %d cups lie on the ocean's land; the rest are inland of its zone"), OnLand, Course->Layout.Num()));
    TestTrue(TEXT("The holes near the shore stand on the ocean's land"), OnLand > 0);
    const FVector2D Toward(FMath::Cos(FMath::DegreesToRadians(Sea.Swell.TowardDeg)), FMath::Sin(FMath::DegreesToRadians(Sea.Swell.TowardDeg)));
    TestTrue(TEXT("The swell runs ashore, toward the course"), FVector2D::DotProduct(Toward, Centre - Sea.ZoneCm.GetCenter()) > 0);
    int32 Zones = 0;
    for (TActorIterator<AWaterZone> It(World); It; ++It)
    {
        ++Zones;
        const FBox2D Covered(FVector2D(It->GetActorLocation()) - It->GetZoneExtent() / 2, FVector2D(It->GetActorLocation()) + It->GetZoneExtent() / 2);
        TestTrue(TEXT("The zone holds the ocean"), Covered.ExpandBy(1.0).IsInside(Sea.ZoneCm));
        const UWaterMeshComponent* Mesh = It->GetWaterMeshComponent();
        TestTrue(TEXT("And draws the far sea out to the horizon"), Mesh && Mesh->FarDistanceMaterial && Mesh->FarDistanceMeshExtent >= 4.0e6f);
    }
    TestEqual(TEXT("One water zone"), Zones, 1);
    return true;
}
#endif
