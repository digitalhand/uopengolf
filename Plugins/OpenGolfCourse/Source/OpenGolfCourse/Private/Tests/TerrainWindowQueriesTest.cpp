// SPDX-License-Identifier: MIT
// A terrain window (MakeWindow) answers the scatter's region queries as its definition does inside its area: surfaces
// exactly, and distances exactly up to its margin (beyond it, both are at least the margin). And it answers them fast
// enough to place turf blades while playing: a course's regions have hundreds of vertices each.
#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "OpenGolfTerrain.h"

namespace TerrainWindowQueriesTestDetail
{
    UOpenGolfSurfacePreset* Preset(EOpenFairwaySurface Surface, bool bKeepOff = false, bool bFill = false)
    {
        auto* Result = NewObject<UOpenGolfSurfacePreset>();
        Result->Surface = Surface;
        Result->bKeepVegetationOff = bKeepOff;
        Result->bFillPlayBand = bFill;
        return Result;
    }

    /** A wobbly closed outline round Center: Count vertices, radius Radius varied by Wobble, so it is concave. */
    TArray<FVector2D> Blob(FVector2D Center, double Radius, double Wobble, int32 Count, int32 Lobes)
    {
        TArray<FVector2D> Outline;
        for (int32 I = 0; I < Count; ++I)
        {
            const double Angle = UE_TWO_PI * I / Count;
            const double R = Radius * (1 + Wobble * FMath::Sin(Lobes * Angle) + 0.02 * FMath::Sin(37 * Angle));
            Outline.Add(Center + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * R);
        }
        return Outline;
    }

    FOpenGolfTerrainRegion Region(UOpenGolfSurfacePreset* Surface, TArray<FVector2D> OutlineM)
    {
        FOpenGolfTerrainRegion Result;
        Result.Surface = Surface;
        Result.OutlineM = MoveTemp(OutlineM);
        return Result;
    }

    template <typename QueryType>
    double MicrosecondsPerQuery(const TArray<FVector2D>& Points, QueryType&& Query)
    {
        double Sink = 0;
        const double Start = FPlatformTime::Seconds();
        for (const FVector2D& Point : Points)
            Sink += Query(Point);
        const double Elapsed = FPlatformTime::Seconds() - Start;
        // Keeps the loop from being optimised away.
        return Sink == -1.2345 ? 0 : 1e6 * Elapsed / Points.Num();
    }
} // namespace TerrainWindowQueriesTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerrainWindowQueriesTest, "UOpenGolf.Course.Terrain.WindowQueries",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FTerrainWindowQueriesTest::RunTest(const FString&)
{
    using namespace TerrainWindowQueriesTestDetail;
    auto* Definition = NewObject<UOpenGolfTerrainDefinition>();
    Definition->DefaultSurface = Preset(EOpenFairwaySurface::Rough);
    UOpenGolfSurfacePreset* MappedRough = Preset(EOpenFairwaySurface::Rough, false, true);
    UOpenGolfSurfacePreset* Rough = Preset(EOpenFairwaySurface::Rough);
    UOpenGolfSurfacePreset* Fairway = Preset(EOpenFairwaySurface::Fairway);
    UOpenGolfSurfacePreset* Green = Preset(EOpenFairwaySurface::Green);
    UOpenGolfSurfacePreset* Bunker = Preset(EOpenFairwaySurface::Sand, true);
    // As a course maps them: a mapped rough round the hole, its fairway and green, a bunker, an island of rough inside the
    // fairway (later regions draw over earlier ones), and a fairway far away.
    Definition->Regions = {
        Region(MappedRough, Blob(FVector2D(40, 20), 180, 0.25, 3000, 5)),
        Region(Fairway, Blob(FVector2D(30, 30), 60, 0.35, 1500, 3)),
        Region(Green, Blob(FVector2D(95, 40), 14, 0.15, 400, 4)),
        Region(Bunker, Blob(FVector2D(78, 22), 6, 0.3, 200, 3)),
        Region(Rough, Blob(FVector2D(20, 34), 5, 0.2, 120, 2)),
        Region(Fairway, Blob(FVector2D(2000, 2000), 50, 0.2, 800, 3)),
    };
    const FBox2D Area(FVector2D(0, 0), FVector2D(64, 64));
    constexpr double MarginM = 20;
    const UOpenGolfTerrainDefinition* Window = Definition->MakeWindow(Area, MarginM);
    if (!TestNotNull(TEXT("Window"), Window))
        return false;

    // Points on a lattice, on every vertex and edge middle inside the area (where the on-edge rule decides), and at random.
    TArray<FVector2D> Points;
    for (double Y = Area.Min.Y; Y <= Area.Max.Y; Y += 1.0)
        for (double X = Area.Min.X; X <= Area.Max.X; X += 1.0)
            Points.Emplace(X, Y);
    for (const FOpenGolfTerrainRegion& R : Definition->Regions)
        for (int32 I = 0; I < R.OutlineM.Num(); ++I)
        {
            const FVector2D A = R.OutlineM[I], B = R.OutlineM[(I + 1) % R.OutlineM.Num()];
            for (const FVector2D P : {A, (A + B) * 0.5})
                if (Area.IsInsideOrOn(P))
                    Points.Add(P);
        }
    FRandomStream Random(7);
    for (int32 I = 0; I < 3000; ++I)
        Points.Emplace(Random.FRandRange(Area.Min.X, Area.Max.X), Random.FRandRange(Area.Min.Y, Area.Max.Y));

    int32 Mismatches = 0;
    FString First;
    int32 BeyondMargin = 0;
    auto Check = [&](const TCHAR* What, FVector2D P, double Full, double Windowed)
    {
        // A signed distance (inside negative, or the reverse) keeps its sign beyond the margin.
        const bool bBeyond = FMath::Abs(Full) >= MarginM;
        BeyondMargin += bBeyond;
        const bool bMatch = bBeyond ? FMath::Abs(Windowed) >= MarginM && (Full < 0) == (Windowed < 0) : Full == Windowed;
        if (!bMatch && Mismatches++ == 0)
            First = FString::Printf(TEXT("%s at %s: %.17g against %.17g"), What, *P.ToString(), Full, Windowed);
    };
    for (const FVector2D& P : Points)
    {
        Check(TEXT("SurfaceAt"), P, double(Definition->Regions.IndexOfByPredicate([&](const FOpenGolfTerrainRegion& R) { return R.Surface == Definition->SurfaceAt(P); })),
            double(Definition->Regions.IndexOfByPredicate([&](const FOpenGolfTerrainRegion& R) { return R.Surface == Window->SurfaceAt(P); })));
        Check(TEXT("DistanceFromPlay"), P, Definition->DistanceFromPlay(P), Window->DistanceFromPlay(P));
        Check(TEXT("DistanceFromSurface(Fairway)"), P, Definition->DistanceFromSurface(P, EOpenFairwaySurface::Fairway), Window->DistanceFromSurface(P, EOpenFairwaySurface::Fairway));
        Check(TEXT("DistanceFromSurface(Green)"), P, Definition->DistanceFromSurface(P, EOpenFairwaySurface::Green), Window->DistanceFromSurface(P, EOpenFairwaySurface::Green));
        Check(TEXT("PlayBandFill"), P, Definition->PlayBandFill(P), Window->PlayBandFill(P));
        Check(TEXT("KeepOutDistance"), P, Definition->KeepOutDistance(P), Window->KeepOutDistance(P));
        Check(TEXT("DistanceToRegions"), P, Definition->DistanceToRegions(P), Window->DistanceToRegions(P));
    }
    AddInfo(FString::Printf(TEXT("%d points, %d answers beyond the margin"), Points.Num(), BeyondMargin));
    TestTrue(TEXT("Some answers lie beyond the margin, where only their size is promised"), BeyondMargin > 0);
    TestEqual(TEXT("A window answers every query as its definition does") + (First.IsEmpty() ? FString() : TEXT(": ") + First), Mismatches, 0);

    // The scatter asks each of these at every cell; a window must answer them far faster than a walk round every outline.
    TArray<FVector2D> Sample;
    for (int32 I = 0; I < 4000; ++I)
        Sample.Emplace(Random.FRandRange(Area.Min.X, Area.Max.X), Random.FRandRange(Area.Min.Y, Area.Max.Y));
    const double FullUs = MicrosecondsPerQuery(Sample, [&](FVector2D P) { return double(Definition->SurfaceAt(P) != nullptr) + Definition->DistanceFromPlay(P) + Definition->DistanceToRegions(P); });
    const double WindowUs = MicrosecondsPerQuery(Sample, [&](FVector2D P) { return double(Window->SurfaceAt(P) != nullptr) + Window->DistanceFromPlay(P) + Window->DistanceToRegions(P); });
    AddInfo(FString::Printf(TEXT("Surface, play distance and edge distance: %.2f us per point on the definition, %.2f us on the window"), FullUs, WindowUs));
    TestTrue(TEXT("A window answers at least five times faster than its definition"), WindowUs * 5 < FullUs);
    return true;
}
#endif
