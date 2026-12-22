// SPDX-License-Identifier: MIT
// Club Campestre's blades, placed while playing (FOpenGolfTurfStreamer), in rendered Play: the course loads with the
// blades round the first tee in place, a camera flies down hole 1 timing every frame, and play moves from the green
// farthest from its next tee to that tee, with the hole-out banner between. Blades that appear within their draw
// distance of the camera are counted as pop-in. Saved/Screenshots/RuntimeTurf/results.json keeps the timings; the map
// is never saved. (The prototype that compared these blades with baked ones, view by view, is in Docs/PhasesStatus.md.)
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Algo/Accumulate.h"
#include "Algo/AnyOf.h"
#include "Camera/CameraActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Course/CourseLoadingSubsystem.h"
#include "Course/GolfCourseSubsystem.h"
#include "CourseRoundChecks.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GolfCourseDefinition.h"
#include "HAL/PlatformMemory.h"
#include "Misc/FileHelper.h"
#include "OpenFairwayBall.h"
#include "OpenGolfCourseTurf.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTurfStreamer.h"
#include "RenderCore.h"
#include "TestMaps.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/RenderedPlay.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UObject/UObjectIterator.h"
#include "UOpenGolfRange.h"

namespace CampestreRuntimeTurfVisual
{
    /** Tag of baked course blades (UOpenGolfTerrainBuilder::CourseTurfTag): the course keeps none. */
    const FName BakedTag(TEXT("OpenGolf.CourseTurf"));
    constexpr double FlightSpeedCm = 4000;
    /** How long play stands on the first tee once the loading screen is gone. */
    constexpr double StartS = 3;

    struct FView
    {
        FString Name;
        FVector Location;
        FRotator Rotation;
    };

    struct FFrames
    {
        TArray<double> FrameMs, GameMs, GpuMs;
        /** The longest game-thread frame that collected no garbage: the streamer's own cost, and the game's. */
        double WorstGameNoGcMs = 0;
        /** The streamer's longest tick (ms). */
        double WorstTurfMs = 0;
        /** The slowest frames: when (s into the phase), frame, game, render and GPU ms, and whether garbage was collected. */
        TArray<FString> Worst;
        TArray<TPair<double, FString>> Slow;
        /** Every frame, so the slowest can be shown with the frames round it. */
        TArray<FString> All;
        void Note(double FrameTime, const FString& What)
        {
            All.Add(What);
            Slow.Add({FrameTime, What});
            Slow.Sort([](const auto& A, const auto& B) { return A.Key > B.Key; });
            if (Slow.Num() > 6)
                Slow.SetNum(6);
        }
        double Percentile(const TArray<double>& Values, double P) const
        {
            if (Values.IsEmpty())
                return 0;
            TArray<double> Sorted = Values;
            Sorted.Sort();
            return Sorted[FMath::Clamp(FMath::FloorToInt(P * (Sorted.Num() - 1)), 0, Sorted.Num() - 1)];
        }
        FString Json() const
        {
            TArray<FString> SlowJson;
            for (const auto& [Ms, What] : Slow)
                SlowJson.Add(What);
            const int32 Slowest = FrameMs.IsEmpty() ? 0 : FrameMs.IndexOfByKey(FMath::Max(FrameMs));
            TArray<FString> Round;
            for (int32 I = FMath::Max(0, Slowest - 6); I <= FMath::Min(All.Num() - 1, Slowest + 4); ++I)
                Round.Add(All[I]);
            return FString::Printf(TEXT("{\"frames\":%d,\"frame_ms\":{\"p50\":%.2f,\"p95\":%.2f,\"p99\":%.2f,\"max\":%.2f},")
                                   TEXT("\"game_ms\":{\"p50\":%.2f,\"p95\":%.2f,\"p99\":%.2f,\"max\":%.2f},\"gpu_ms\":{\"mean\":%.2f,\"p50\":%.2f,\"p95\":%.2f},")
                                   TEXT("\"worst_game_no_gc_ms\":%.1f,\"worst_turf_tick_ms\":%.2f,")
                                   TEXT("\"slowest\":[%s],\"round_slowest\":[%s]}"),
                FrameMs.Num(), Percentile(FrameMs, .5), Percentile(FrameMs, .95), Percentile(FrameMs, .99), Percentile(FrameMs, 1),
                Percentile(GameMs, .5), Percentile(GameMs, .95), Percentile(GameMs, .99), Percentile(GameMs, 1),
                GpuMs.IsEmpty() ? 0.0 : Algo::Accumulate(GpuMs, 0.0) / GpuMs.Num(), Percentile(GpuMs, .5), Percentile(GpuMs, .95), WorstGameNoGcMs, WorstTurfMs,
                *FString::Join(SlowJson, TEXT(",")),
                *FString::Join(Round, TEXT(",")));
        }
    };

    /** Blades that came into being while the camera was within their draw distance. */
    struct FPopIn
    {
        FString Phase;
        int32 Components = 0, Ahead = 0;
        int64 Blades = 0, BladesAhead = 0;
        double NearestM = TNumericLimits<double>::Max();
        FString Json() const
        {
            return FString::Printf(TEXT("{\"components\":%d,\"blades\":%lld,\"components_ahead\":%d,\"blades_ahead\":%lld,\"nearest_m\":%.1f}"), Components,
                Blades, Ahead, BladesAhead, Components ? NearestM : -1.0);
        }
    };

    class FRun : public IAutomationLatentCommand
    {
    public:
        explicit FRun(FAutomationTestBase& InTest) : Test(InTest)
        {
            GcHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([this] { ++Collections; });
        }
        ~FRun() override { FCoreUObjectDelegates::GetPostGarbageCollect().Remove(GcHandle); }

        bool Update() override
        {
            if (GetCurrentRunTime() > 900)
            {
                Test.AddError(FString::Printf(TEXT("Timed out at step %d"), Step));
                return true;
            }
            UWorld* World = GEditor->PlayWorld;
            AUOpenGolfGameMode* Mode = CourseRoundChecks::PlayingMode();
            auto* Player = World ? Cast<AUOpenGolfPlayerController>(World->GetFirstPlayerController()) : nullptr;
            if (!World || !Player || !World->GetGameViewport())
                return false;
            const TSharedPtr<SWindow> Window = World->GetGameViewport()->GetWindow();
            if (!Window || GetCurrentRunTime() < WaitUntil)
                return false;
            switch (Step)
            {
            case 0:
                if (!Travel(*World, *Player))
                    return false;
                break;
            case 1:
                if (!Mode || !Mode->GetCourse() || Mode->GetCourse()->GetFName() != TEXT("DA_CampestreSanJose"))
                    return false;
                if (const auto* Loading = World->GetGameInstance()->GetSubsystem<UCourseLoadingSubsystem>(); Loading && Loading->IsShowing())
                    return false;
                // The loading screen's grass stage waits for the blades round the tee and along the hole.
                PlayWorld = World;
                ReadyWhenShown = Streamer() && Streamer()->IsSettled();
                if (!Prepare(*World, *Mode, *Player))
                    return true;
                MarkSeen(*World);
                StatUnit(true);
                StartAt = GetCurrentRunTime();
                break;
            case 2:
                Sample(Start, &StartPopIn);
                if (GetCurrentRunTime() < StartAt + StartS)
                    return false;
                ReadMemory(*World);
                StartFlight(Hole1);
                break;
            case 3:
                if (!Fly(Runtime, &FlightPopIn))
                    return false;
                StatUnit(false);
                GcMs = TimedCollection();
                // The hole change with the longest walk from green to tee: play stands on that green.
                SetHole(*Mode, Holes[FarFrom]);
                SetCamera(GreenView(Holes[FarFrom]));
                break;
            case 4:
                if (!Streamer()->IsSettled())
                    return false;
                // Holed: the game names the next tee, and the hole-out banner shows for its few seconds.
                MarkSeen(*World);
                StatUnit(true);
                World->GetSubsystem<UOpenGolfTurfStreamerSubsystem>()->SetNextTee(Holes[FarFrom + 1][0]);
                HoleChangeStart = GetCurrentRunTime();
                break;
            case 5:
                Sample(Banner, &BannerPopIn);
                if (GetCurrentRunTime() < HoleChangeStart + AUOpenGolfGameMode::HoleOutDelayS)
                    return false;
                NextReady = Streamer()->IsSettled();
                // The next hole: the range moves its tee and cup, and the camera goes to the new tee at once.
                SetHole(*Mode, Holes[FarFrom + 1]);
                SetCamera(TeeView(Holes[FarFrom + 1]));
                HoleChangeStart = GetCurrentRunTime();
                break;
            case 6:
                Sample(HoleChange, &HoleChangePopIn);
                if (GetCurrentRunTime() < HoleChangeStart + 8)
                    return false;
                HoleChangeSettled = Streamer()->IsSettled();
                StatUnit(false);
                Report();
                return true;
            }
            ++Step;
            return false;
        }

    private:
        FAutomationTestBase& Test;
        int32 Step = 0;
        double WaitUntil = 0;
        TWeakObjectPtr<AOpenGolfTerrainArea> Area;
        TWeakObjectPtr<ACameraActor> Camera;
        TWeakObjectPtr<UWorld> PlayWorld;
        TArray<FVector> Hole1;
        TArray<TArray<FVector>> Holes;
        /** The hole whose cup is farthest from the next hole's tee. */
        int32 FarFrom = 0;
        bool NextReady = false, ReadyWhenShown = false;
        int32 BakedActors = 0;
        TArray<FVector> Flight;
        double FlightLength = 0, FlightStart = 0;
        FFrames Start, Runtime, Banner, HoleChange;
        FPopIn StartPopIn{TEXT("start")}, FlightPopIn{TEXT("flight")}, BannerPopIn{TEXT("banner")}, HoleChangePopIn{TEXT("next tee")};
        TSet<TWeakObjectPtr<UInstancedStaticMeshComponent>> Seen;
        double StartAt = 0, HoleChangeStart = 0;
        FString Memory = TEXT("{}");
        bool HoleChangeSettled = false;
        bool bStatUnit = false;
        double GcMs = 0;
        FDelegateHandle GcHandle;
        int32 Collections = 0, CollectionsSeen = 0;
        double PhaseStart = 0;
        int64 LastInstances = 0;
        int32 LastPlaced = 0;

        const FOpenGolfTurfStreamer* Streamer() const
        {
            const UWorld* World = PlayWorld.Get();
            const auto* Turf = World ? World->GetSubsystem<UOpenGolfTurfStreamerSubsystem>() : nullptr;
            return Turf ? Turf->GetStreamer() : nullptr;
        }

        bool Travel(UWorld& World, AUOpenGolfPlayerController& Player)
        {
            auto* Browser = World.GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>();
            if (!World.HasBegunPlay() || !Browser->IsLoaded())
                return false;
            const auto* Found = Browser->GetCourses().FindByPredicate([](const auto& Entry) { return Entry && Entry->GetFName() == TEXT("DA_CampestreSanJose"); });
            if (!Test.TestNotNull(TEXT("Campestre is installed"), Found))
                return true;
            auto Setup = Browser->LastSetup(**Found);
            Setup.Holes = {1, 2};
            Setup.TeeIndex = 0;
            Player.StartCourse(**Found, Setup);
            return true;
        }

        static TArray<FVector> HolePath(const FGolfCourseHole& Hole)
        {
            TArray<FVector> Path = {Hole.Tees[0].PositionCm};
            Path.Append(Hole.RoutingCm);
            Path.Add(Hole.CupCm);
            return Path;
        }

        FVector Ground(const FVector& At) const
        {
            FVector Position = At, Normal;
            // GroundAt traces 500 m above and below the point it is given.
            if (Area.IsValid() && Area->GroundAt(At, Position, Normal))
                return Position;
            return At;
        }

        /** On the green, 10 m short of the cup and looking at it, as play stands once the hole is holed. */
        FView GreenView(const TArray<FVector>& Path) const
        {
            const FVector In = (Path.Last() - Path[Path.Num() - 2]).GetSafeNormal2D();
            return {TEXT("green"), Ground(Path.Last() - In * 1000) + FVector(0, 0, 170), FRotator(-4, In.Rotation().Yaw, 0)};
        }

        static void SetHole(AUOpenGolfGameMode& Mode, const TArray<FVector>& Path)
        {
            Mode.GetRange()->SetCourseHole(Path[0], Path.Last(), TArray<FVector>(TConstArrayView<FVector>(Path).Slice(1, Path.Num() - 2)));
        }

        FView TeeView(const TArray<FVector>& Path) const
        {
            const FVector Ahead = (Path[1] - Path[0]).GetSafeNormal2D();
            const FVector Eye = Ground(Path[0] - Ahead * 800) + FVector(0, 0, 170);
            return {TEXT("tee"), Eye, FRotator(-4, Ahead.Rotation().Yaw, 0)};
        }

        /** The point Distance (cm) along Path, and the way the path runs there. */
        static FVector Along(const TArray<FVector>& Path, double Distance, FVector& Direction)
        {
            for (int32 I = 1; I < Path.Num(); ++I)
            {
                const double Leg = FVector::Dist2D(Path[I - 1], Path[I]);
                Direction = (Path[I] - Path[I - 1]).GetSafeNormal2D();
                if (Distance <= Leg || I == Path.Num() - 1)
                    return Path[I - 1] + Direction * FMath::Min(Distance, Leg);
                Distance -= Leg;
            }
            return Path.Last();
        }

        static double Length(const TArray<FVector>& Path)
        {
            double Total = 0;
            for (int32 I = 1; I < Path.Num(); ++I)
                Total += FVector::Dist2D(Path[I - 1], Path[I]);
            return Total;
        }

        bool Prepare(UWorld& World, AUOpenGolfGameMode& Mode, AUOpenGolfPlayerController& Player)
        {
            PlayWorld = &World;
            Area = Mode.GetRange()->Terrain;
            const UGolfCourseDefinition* Course = Mode.GetCourse();
            if (!Test.TestTrue(TEXT("Campestre has holes 1 and 2"), Course->Layout.Num() >= 2))
                return false;
            for (const FGolfCourseHole& Hole : Course->Layout)
                Holes.Add(HolePath(Hole));
            Hole1 = Holes[0];
            for (int32 I = 0; I + 1 < Holes.Num(); ++I)
                if (FVector::Dist2D(Holes[I].Last(), Holes[I + 1][0]) > FVector::Dist2D(Holes[FarFrom].Last(), Holes[FarFrom + 1][0]))
                    FarFrom = I;
            for (TActorIterator<AActor> It(&World); It; ++It)
                BakedActors += It->Tags.Contains(BakedTag);
            Test.TestEqual(TEXT("Campestre keeps no baked blades"), BakedActors, 0);
            if (!Test.TestTrue(TEXT("Campestre's terrain area places its blades while playing"), Area.IsValid() && !Area->TurfPresets.IsEmpty())
                || !Test.TestNotNull(TEXT("A turf streamer runs"), Streamer()))
                return false;
            Camera = World.SpawnActor<ACameraActor>();
            Player.SetViewTarget(Camera.Get());
            // Where the player stands: on the first tee.
            SetCamera(TeeView(Hole1));
            return true;
        }

        /**
         * What the course holds once play stands on the first tee: the process's memory, every grass component's instance
         * data (as memreport's obj list counts it), and the RHI's resource memory, written to the log.
         */
        void ReadMemory(UWorld& World)
        {
            FlushRenderingCommands();
            int32 Components = 0;
            int64 Instances = 0, InstanceBytes = 0;
            for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
                if (It->GetWorld() == &World && It->IsRegistered())
                {
                    ++Components;
                    Instances += It->GetInstanceCount();
                    InstanceBytes += It->GetResourceSizeBytes(EResourceSizeMode::Exclusive);
                }
            const FPlatformMemoryStats Stats = FPlatformMemory::GetStats();
            Memory = FString::Printf(TEXT("{\"used_physical_mb\":%.0f,\"instanced_components\":%d,\"instances\":%lld,\"instance_data_mb\":%.0f}"),
                Stats.UsedPhysical / 1048576.0, Components, Instances, InstanceBytes / 1048576.0);
            GEngine->Exec(&World, TEXT("rhi.DumpResourceMemory"));
        }

        void SetCamera(const FView& View)
        {
            if (Camera.IsValid())
                Camera->SetActorLocationAndRotation(View.Location, View.Rotation);
        }

        void StartFlight(const TArray<FVector>& Path)
        {
            Flight = Path;
            FlightLength = Length(Path);
            // The clock starts at the first step of the flight.
            FlightStart = -1;
            FVector Direction;
            const FVector At = Along(Flight, 0, Direction);
            SetCamera({TEXT("flight"), Ground(At) + FVector(0, 0, 250), FRotator(-8, Direction.Rotation().Yaw, 0)});
        }

        /** stat unit fills the viewport's thread times; it draws over the view, so only while nothing is captured. */
        /** A full garbage collection now, as the engine runs one about once a minute: what it costs (ms). */
        static double TimedCollection()
        {
            const double Start = FPlatformTime::Seconds();
            CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
            return (FPlatformTime::Seconds() - Start) * 1000;
        }

        void StatUnit(bool bOn)
        {
            if (bStatUnit != bOn && PlayWorld.IsValid())
            {
                GEngine->Exec(PlayWorld.Get(), TEXT("stat unit"));
                bStatUnit = bOn;
            }
        }

        bool Fly(FFrames& Frames, FPopIn* PopIn)
        {
            if (FlightStart < 0)
            {
                FlightStart = GetCurrentRunTime();
                StatUnit(true);
            }
            Sample(Frames, PopIn);
            const double Distance = (GetCurrentRunTime() - FlightStart) * FlightSpeedCm;
            FVector Direction;
            const FVector At = Along(Flight, Distance, Direction);
            SetCamera({TEXT("flight"), Ground(At) + FVector(0, 0, 250), FRotator(-8, Direction.Rotation().Yaw, 0)});
            return Distance >= FlightLength;
        }

        void Sample(FFrames& Frames, FPopIn* PopIn)
        {
            if (Frames.FrameMs.IsEmpty())
                PhaseStart = GetCurrentRunTime();
            const double FrameMs = FApp::GetDeltaTime() * 1000;
            Frames.FrameMs.Add(FrameMs);
            Frames.GameMs.Add(FPlatformTime::ToMilliseconds(GGameThreadTime));
            Frames.GpuMs.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()));
            const bool bCollected = Collections != CollectionsSeen;
            CollectionsSeen = Collections;
            if (!bCollected)
                Frames.WorstGameNoGcMs = FMath::Max(Frames.WorstGameNoGcMs, FPlatformTime::ToMilliseconds(GGameThreadTime));
            const FOpenGolfTurfStreamer* Turf = Streamer();
            const double TurfMs = Turf ? Turf->LastTickMs() : 0;
            Frames.WorstTurfMs = FMath::Max(Frames.WorstTurfMs, TurfMs);
            // What the streamer changed since the last frame: blades added or released, squares placed or released.
            const int64 Instances = Turf ? Turf->NumInstances() : 0;
            const int32 Placed = Turf ? Turf->NumPlaced() : 0;
            const FStatUnitData* Unit = PlayWorld.IsValid() && PlayWorld->GetGameViewport() ? PlayWorld->GetGameViewport()->GetStatUnitData() : nullptr;
            Frames.Note(FrameMs, FString::Printf(TEXT("{\"t\":%.2f,\"frame\":%.1f,\"game\":%.1f,\"render\":%.1f,\"rhi\":%.1f,\"gpu\":%.1f,\"gc\":%s,")
                                                 TEXT("\"turf\":%.2f,\"placed\":%d,\"d_blades\":%lld,\"d_squares\":%d}"),
                GetCurrentRunTime() - PhaseStart, FrameMs, FPlatformTime::ToMilliseconds(GGameThreadTime), Unit ? Unit->RenderThreadTime : -1.f,
                Unit ? Unit->RHITTime : -1.f, FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()), bCollected ? TEXT("true") : TEXT("false"), TurfMs, Placed,
                Instances - LastInstances, Placed - LastPlaced));
            LastInstances = Instances;
            LastPlaced = Placed;
            if (!PopIn || !PlayWorld.IsValid() || !Camera.IsValid())
                return;
            TrackWanted();
            const FVector Eye = Camera->GetActorLocation();
            const FVector Forward = Camera->GetActorForwardVector();
            for (TActorIterator<AActor> It(PlayWorld.Get()); It; ++It)
            {
                if (!It->Tags.Contains(FOpenGolfTurfStreamer::ActorTag))
                    continue;
                It->ForEachComponent<UInstancedStaticMeshComponent>(false, [&](UInstancedStaticMeshComponent* Blades)
                {
                    if (!Blades->IsRegistered() || Seen.Contains(Blades))
                        return;
                    Seen.Add(Blades);
                    const FBox Box = Blades->Bounds.GetBox();
                    const double Distance = FMath::Sqrt(Box.ComputeSquaredDistanceToPoint(Eye));
                    if (Blades->InstanceEndCullDistance > 0 && Distance >= Blades->InstanceEndCullDistance)
                        return;
                    ++PopIn->Components;
                    PopIn->Blades += Blades->GetInstanceCount();
                    if (PopInLog.Num() < 12)
                    {
                        const FVector2D Centre = Plan(Box.GetCenter());
                        const FIntPoint Square(FMath::FloorToInt(Centre.X / OpenGolfCourseTurf::SquareM), FMath::FloorToInt(Centre.Y / OpenGolfCourseTurf::SquareM));
                        const FWantedAt* Wanted = FirstWanted.Find(Square);
                        PopInLog.Add(FString::Printf(TEXT("\"%s square %d,%d: %d blades of %s at %.0f m (cull %.0f m), %s\""), *PopIn->Phase, Square.X,
                            Square.Y, Blades->GetInstanceCount(), *GetNameSafe(Blades->GetStaticMesh()), Distance / 100, Blades->InstanceEndCullDistance / 100.0,
                            Wanted ? *FString::Printf(TEXT("wanted %.2f s before at %.0f m"), GetCurrentRunTime() - Wanted->Time, Wanted->DistanceM)
                                   : TEXT("not wanted by the camera or ball")));
                    }
                    PopIn->NearestM = FMath::Min(PopIn->NearestM, Distance / 100);
                    // In front of the camera: some corner of its box is ahead.
                    FVector Corners[8];
                    Box.GetVertices(Corners);
                    if (Algo::AnyOf(Corners, [&](const FVector& Corner) { return FVector::DotProduct(Corner - Eye, Forward) > 0; }))
                    {
                        ++PopIn->Ahead;
                        PopIn->BladesAhead += Blades->GetInstanceCount();
                    }
                });
            }
        }

        /** When each square wanted now became wanted, and how far the camera was then: tells late wanting from slow placing. */
        struct FWantedAt
        {
            double Time = 0, DistanceM = 0;
        };
        TMap<FIntPoint, FWantedAt> FirstWanted;
        TArray<FString> PopInLog;

        FVector2D Plan(const FVector& Cm) const { return FVector2D(Area->GetActorTransform().InverseTransformPosition(Cm) / 100); }

        void TrackWanted()
        {
            const FOpenGolfTurfStreamer* Turf = Streamer();
            const UWorld* World = PlayWorld.Get();
            if (!Turf || !World || !Area.IsValid() || !Camera.IsValid())
                return;
            TArray<FVector2D> FocusM = {Plan(Camera->GetActorLocation())};
            for (TActorIterator<AOpenFairwayBall> It(World); It; ++It)
                FocusM.Add(Plan(It->GetActorLocation()));
            TArray<FVector2D> PathM;
            for (const FVector& Point : World->GetSubsystem<UOpenGolfTurfStreamerSubsystem>()->GetHolePath())
                PathM.Add(Plan(Point));
            TMap<FIntPoint, FWantedAt> Now;
            for (const FIntPoint& Square : FOpenGolfTurfStreamer::WantedSquares(FBox2D(Area->Definition->MinimumM, Area->Definition->MaximumM), FocusM,
                     PathM, Turf->RadiusM(), FOpenGolfTurfStreamSettings().HoleRadiusM))
            {
                const FWantedAt* Before = FirstWanted.Find(Square);
                Now.Add(Square, Before ? *Before
                                       : FWantedAt{GetCurrentRunTime(), FMath::Sqrt(OpenGolfCourseTurf::SquareBox(Square).ComputeSquaredDistanceToPoint(FocusM[0]))});
            }
            FirstWanted = MoveTemp(Now);
        }

        void MarkSeen(UWorld& World)
        {
            for (TActorIterator<AActor> It(&World); It; ++It)
                if (It->Tags.Contains(FOpenGolfTurfStreamer::ActorTag))
                    It->ForEachComponent<UInstancedStaticMeshComponent>(false, [this](UInstancedStaticMeshComponent* Blades)
                    {
                        if (Blades->IsRegistered())
                            Seen.Add(Blades);
                    });
        }

        void Report()
        {
            const FOpenGolfTurfStreamer* Turf = Streamer();
            const FString Json = FString::Printf(TEXT("{\"memory\":%s,\"ready_when_shown\":%s,\"blades\":%lld,\"squares\":%d,\"radius_m\":%.0f,")
                                                 TEXT("\"start\":%s,\"start_popin\":%s,\"flight\":%s,\"flight_popin\":%s,\"gc_ms_after_flight\":%.1f,")
                                                 TEXT("\"hole_change\":\"%d to %d, %.0f m from cup to tee\",\"banner\":%s,\"banner_popin\":%s,\"next_tee_ready_after_banner\":%s,")
                                                 TEXT("\"after_change\":%s,\"after_change_popin\":%s,\"after_change_settled_8s\":%s,\"popin_log\":[%s]}"),
                *Memory, ReadyWhenShown ? TEXT("true") : TEXT("false"), Turf ? Turf->NumInstances() : 0, Turf ? Turf->NumPlaced() : 0, Turf ? Turf->RadiusM() : 0,
                *Start.Json(), *StartPopIn.Json(), *Runtime.Json(), *FlightPopIn.Json(), GcMs, FarFrom + 1, FarFrom + 2,
                FVector::Dist2D(Holes[FarFrom].Last(), Holes[FarFrom + 1][0]) / 100, *Banner.Json(), *BannerPopIn.Json(), NextReady ? TEXT("true") : TEXT("false"),
                *HoleChange.Json(), *HoleChangePopIn.Json(), HoleChangeSettled ? TEXT("true") : TEXT("false"), *FString::Join(PopInLog, TEXT(",")));
            const FString Path = FPaths::ProjectSavedDir() / TEXT("Screenshots/RuntimeTurf/results.json");
            Test.TestTrue(TEXT("Results saved"), FFileHelper::SaveStringToFile(Json, *Path));
            Test.AddInfo(TEXT("RUNTIME_TURF ") + Json);
            Test.TestTrue(TEXT("The loading screen stays until the blades round the first tee are placed"), ReadyWhenShown);
            // No blades appear within their draw distance in front of the camera: on the first tee, flying the hole or
            // changing holes.
            Test.TestEqual(TEXT("On the first tee, no blades appear in view"), StartPopIn.Ahead, 0);
            Test.TestEqual(TEXT("Flying hole 1, no blades appear in view"), FlightPopIn.Ahead, 0);
            Test.TestEqual(TEXT("While the hole-out banner shows, no blades appear in view"), BannerPopIn.Ahead, 0);
            Test.TestEqual(TEXT("On the next tee, no blades appear in view"), HoleChangePopIn.Ahead, 0);
            Test.TestTrue(TEXT("The next tee is ready when the banner ends"), NextReady);
            // No hitch of the streamer's own: each tick holds the game thread under 5 ms, as the editor test asks. Changing
            // holes holds the game for about 30 ms itself, as it did with baked blades.
            for (const auto& [Name, Frames] : {TPair<const TCHAR*, const FFrames*>{TEXT("On the first tee"), &Start}, {TEXT("Flying hole 1"), &Runtime},
                     {TEXT("During the hole-out banner"), &Banner}, {TEXT("On the next tee"), &HoleChange}})
                Test.TestTrue(FString::Printf(TEXT("%s, no streamer tick takes 5 ms (%.1f)"), Name, Frames->WorstTurfMs), Frames->WorstTurfMs < 5);
            Test.TestTrue(FString::Printf(TEXT("Flying hole 1, no frame's game thread takes 25 ms but for garbage collection (%.1f)"), Runtime.WorstGameNoGcMs),
                Runtime.WorstGameNoGcMs < 25);
        }
    };
} // namespace CampestreRuntimeTurfVisual

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCampestreRuntimeTurfVisualTest, "UOpenGolf.Visual.CampestreRuntimeTurf",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCampestreRuntimeTurfVisualTest::RunTest(const FString&)
{
    if (!FEditorFileUtils::LoadMap(TestMaps::Range, false, true))
        return false;
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<RenderedPlay::FStartInWindow>());
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<CampestreRuntimeTurfVisual::FRun>(*this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    return true;
}

#endif
