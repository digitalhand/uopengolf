// SPDX-License-Identifier: MIT
#include "OpenGolfTurfStreamer.h"
#include "Algo/AnyOf.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "OpenFairwayBall.h"
#include "OpenGolfCourseTurf.h"
#include "OpenGolfTerrain.h"
#include "Tasks/Task.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenGolfTurfStreamer, Log, All);

const FName FOpenGolfTurfStreamer::ActorTag(TEXT("OpenGolf.StreamedTurf"));

namespace OpenGolfTurfStreamerDetail
{
    constexpr double SquareM = UOpenGolfTerrainDefinition::SquareM;
    constexpr double HalfDiagonalM = SquareM * 0.5 * UE_SQRT_2;
    // Making a component costs the game thread in proportion to its blades: a fairway's batch is split so no step holds
    // it for more than a couple of milliseconds.
    constexpr int32 MaxBladesPerComponent = 8192;

    double FromFocus(FIntPoint Square, TConstArrayView<FVector2D> FocusM)
    {
        const FBox2D Box = OpenGolfCourseTurf::SquareBox(Square);
        double Best = TNumericLimits<double>::Max();
        for (const FVector2D& Focus : FocusM)
            Best = FMath::Min(Best, FMath::Sqrt(Box.ComputeSquaredDistanceToPoint(Focus)));
        return Best;
    }

    double FromPath(FVector2D PointM, TConstArrayView<FVector2D> PathM)
    {
        if (PathM.IsEmpty())
            return TNumericLimits<double>::Max();
        double Best = FVector2D::DistSquared(PathM[0], PointM);
        for (int32 I = 1; I < PathM.Num(); ++I)
            Best = FMath::Min(Best, FMath::PointDistToSegmentSquared(FVector(PointM, 0), FVector(PathM[I - 1], 0), FVector(PathM[I], 0)));
        return FMath::Sqrt(Best);
    }

    bool OnHole(FIntPoint Square, TConstArrayView<FVector2D> PathM, double HoleRadiusM)
    {
        return FromPath(OpenGolfCourseTurf::SquareBox(Square).GetCenter(), PathM) <= HoleRadiusM + HalfDiagonalM;
    }

    /** The grass switch, when the game has one: the range's uopengolf.Grass3D. */
    bool GrassShown()
    {
        static IConsoleVariable* Switch = nullptr;
        if (!Switch)
            Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("uopengolf.Grass3D"));
        return !Switch || Switch->GetInt() != 0;
    }
} // namespace OpenGolfTurfStreamerDetail

/** What a worker scatters for one square: made on the game thread, read and filled by the worker, then read back. */
struct FOpenGolfTurfStreamer::FWork
{
    FIntPoint Square;
    const UOpenGolfTerrainDefinition* Window = nullptr;
    OpenGolfCourseTurf::FGroundMesh Ground;
    /** The square's blades, split into the components to make. */
    TArray<TPair<OpenGolfCourseTurf::FBatchKey, TArray<FTransform>>> Components;
    FString Error;
    bool bOk = false;
};

struct FOpenGolfTurfStreamer::FSquare
{
    /** The window the worker reads; held until it is done. */
    TStrongObjectPtr<UOpenGolfTerrainDefinition> Window;
    TSharedPtr<FWork> Work;
    UE::Tasks::FTask Task;
    /** Blades left to make, one component each. */
    TArray<TPair<OpenGolfCourseTurf::FBatchKey, TArray<FTransform>>> ToMake;
    TWeakObjectPtr<AActor> Actor;
    int64 Instances = 0;
    bool bScattering = false;
    bool bDone = false;
};

FOpenGolfTurfStreamer::FOpenGolfTurfStreamer(AOpenGolfTerrainArea& InArea, const FOpenGolfTurfStreamSettings& InSettings)
    : Area(&InArea), Terrain(InArea.GetActorTransform()), Settings(InSettings)
{
    const UOpenGolfTerrainDefinition* Definition = InArea.Definition;
    CourseM = Definition ? FBox2D(Definition->MinimumM, Definition->MaximumM) : FBox2D(ForceInit);
    TArray<const UOpenGolfVegetationPreset*> Read;
    double FarthestCullM = 0;
    for (UOpenGolfVegetationPreset* Preset : InArea.TurfPresets)
        if (Preset)
        {
            Presets.Emplace(Preset);
            Read.Add(Preset);
            FarthestCullM = FMath::Max<double>(FarthestCullM, Preset->CullDistanceM);
        }
    for (const auto& [Shared, Own] : InArea.TurfMaterials)
        Materials.Add(Shared, Own);
    MarginM = OpenGolfCourseTurf::GrassReachM(Read);
    bNearPlayOnly = OpenGolfCourseTurf::PlacesNearPlayOnly(Read);
    // Blades fade out by their cull distance, so a square farther from the camera than that shows none; the lead has it
    // ready before the camera comes that close.
    Radius = Settings.RadiusM > 0 ? Settings.RadiusM : FarthestCullM + Settings.LeadM;
    MaxScattering = Settings.MaxScattering > 0 ? Settings.MaxScattering : FMath::Max(1, FTaskGraphInterface::Get().GetNumWorkerThreads() / 2);
    Ground = OpenGolfCourseTurf::GroundSquares(InArea);
}

FOpenGolfTurfStreamer::~FOpenGolfTurfStreamer()
{
    // The workers read the windows and presets this holds.
    for (const auto& [Square, State] : Squares)
        if (State->bScattering)
            State->Task.Wait();
    for (const TUniquePtr<FSquare>& State : Retiring)
        State->Task.Wait();
    for (const auto& [Square, State] : Squares)
        if (AActor* Actor = State->Actor.Get())
            Actor->Destroy();
    for (const auto& [Square, Actor] : Dropping)
        if (Actor.IsValid())
            Actor->Destroy();
}

FVector2D FOpenGolfTurfStreamer::ToTerrainM(const FVector& WorldCm) const
{
    return FVector2D(Terrain.InverseTransformPosition(WorldCm) / 100.0);
}

void FOpenGolfTurfStreamer::SetHolePath(TConstArrayView<FVector> PathCm)
{
    PathM.Reset();
    for (const FVector& Point : PathCm)
        PathM.Add(ToTerrainM(Point));
}

void FOpenGolfTurfStreamer::SetNextTee(TOptional<FVector> TeeCm)
{
    NextM.Reset();
    if (TeeCm)
        NextM.Add(ToTerrainM(*TeeCm));
}

TArray<FIntPoint> FOpenGolfTurfStreamer::WantedSquares(const FBox2D& CourseM, TConstArrayView<FVector2D> FocusM, TConstArrayView<FVector2D> PathM,
    double RadiusM, double HoleRadiusM, TConstArrayView<FVector2D> NextM)
{
    using namespace OpenGolfTurfStreamerDetail;
    if (!CourseM.bIsValid)
        return {};
    FBox2D Reach(ForceInit);
    for (const FVector2D& Focus : FocusM)
        Reach += FBox2D(Focus - FVector2D(RadiusM), Focus + FVector2D(RadiusM));
    for (const FVector2D& Tee : NextM)
        Reach += FBox2D(Tee - FVector2D(RadiusM), Tee + FVector2D(RadiusM));
    for (const FVector2D& Point : PathM)
        Reach += FBox2D(Point - FVector2D(HoleRadiusM + HalfDiagonalM), Point + FVector2D(HoleRadiusM + HalfDiagonalM));
    if (!Reach.bIsValid)
        return {};
    // The course's squares, as the bake walks them.
    const FIntPoint Low(FMath::Max(FMath::FloorToInt(CourseM.Min.X / SquareM), FMath::FloorToInt(Reach.Min.X / SquareM)),
        FMath::Max(FMath::FloorToInt(CourseM.Min.Y / SquareM), FMath::FloorToInt(Reach.Min.Y / SquareM)));
    const FIntPoint High(FMath::Min(FMath::CeilToInt(CourseM.Max.X / SquareM) - 1, FMath::FloorToInt(Reach.Max.X / SquareM)),
        FMath::Min(FMath::CeilToInt(CourseM.Max.Y / SquareM) - 1, FMath::FloorToInt(Reach.Max.Y / SquareM)));
    struct FEntry
    {
        FIntPoint Square;
        int32 Group;
        double Distance;
    };
    TArray<FEntry> Entries;
    for (int32 Y = Low.Y; Y <= High.Y; ++Y)
        for (int32 X = Low.X; X <= High.X; ++X)
        {
            const FIntPoint Square(X, Y);
            const double Distance = FromFocus(Square, FocusM);
            const bool bNear = Distance <= RadiusM, bHole = OnHole(Square, PathM, HoleRadiusM);
            if (bNear || bHole)
                Entries.Add({Square, bNear ? (bHole ? 0 : 1) : 2,
                    FocusM.IsEmpty() ? FVector2D::Distance(OpenGolfCourseTurf::SquareBox(Square).GetCenter(), PathM[0]) : Distance});
            else if (const double FromNext = FromFocus(Square, NextM); FromNext <= RadiusM)
                Entries.Add({Square, 3, FromNext});
        }
    Entries.Sort([](const FEntry& A, const FEntry& B)
    {
        if (A.Group != B.Group)
            return A.Group < B.Group;
        if (A.Distance != B.Distance)
            return A.Distance < B.Distance;
        return A.Square.Y != B.Square.Y ? A.Square.Y < B.Square.Y : A.Square.X < B.Square.X;
    });
    TArray<FIntPoint> Result;
    Result.Reserve(Entries.Num());
    for (const FEntry& Entry : Entries)
        Result.Add(Entry.Square);
    return Result;
}

bool FOpenGolfTurfStreamer::Keeps(FIntPoint Square, TConstArrayView<FVector2D> FocusM, TConstArrayView<FVector2D> PathM, double KeepM, double HoleRadiusM,
    TConstArrayView<FVector2D> NextM)
{
    using namespace OpenGolfTurfStreamerDetail;
    return FromFocus(Square, FocusM) <= KeepM || OnHole(Square, PathM, HoleRadiusM) || FromFocus(Square, NextM) <= KeepM;
}

void FOpenGolfTurfStreamer::Release(FIntPoint Square)
{
    TUniquePtr<FSquare> State;
    if (!Squares.RemoveAndCopyValue(Square, State))
        return;
    if (State->Actor.IsValid())
        Dropping.Add({Square, State->Actor});
    // A worker still reading its window keeps the square until it is done.
    if (State->bScattering && !State->Task.IsCompleted())
        Retiring.Add(MoveTemp(State));
}

bool FOpenGolfTurfStreamer::DropNext()
{
    while (!Dropping.IsEmpty())
    {
        AActor* Actor = Dropping[0].Value.Get();
        if (!Actor)
        {
            Dropping.RemoveAt(0);
            continue;
        }
        TInlineComponentArray<UInstancedStaticMeshComponent*> Blades(Actor);
        if (Blades.IsEmpty())
        {
            Actor->Destroy();
            Dropping.RemoveAt(0);
        }
        else
            Blades.Last()->DestroyComponent();
        return true;
    }
    return false;
}

void FOpenGolfTurfStreamer::DropNow(FIntPoint Square)
{
    // Wanted again before its old blades went: they go now, so the square is never drawn twice.
    for (int32 Index = Dropping.Num() - 1; Index >= 0; --Index)
        if (Dropping[Index].Key == Square)
        {
            if (AActor* Actor = Dropping[Index].Value.Get())
                Actor->Destroy();
            Dropping.RemoveAt(Index);
        }
}

void FOpenGolfTurfStreamer::Collect()
{
    Retiring.RemoveAll([](const TUniquePtr<FSquare>& State) { return State->Task.IsCompleted(); });
    for (auto& [Square, State] : Squares)
    {
        if (!State->bScattering || !State->Task.IsCompleted())
            continue;
        State->bScattering = false;
        State->Window.Reset();
        FWork& Work = *State->Work;
        if (!Work.bOk)
            UE_LOG(LogOpenGolfTurfStreamer, Error, TEXT("Turf square %d,%d: %s"), Square.X, Square.Y, *Work.Error);
        State->ToMake = MoveTemp(Work.Components);
        State->Work.Reset();
        State->bDone = State->ToMake.IsEmpty();
    }
}

bool FOpenGolfTurfStreamer::MakeNext(TConstArrayView<FIntPoint> Order)
{
    AOpenGolfTerrainArea* Owner = Area.Get();
    UWorld* World = Owner ? Owner->GetWorld() : nullptr;
    if (!World)
        return false;
    for (const FIntPoint& Square : Order)
    {
        const TUniquePtr<FSquare>* Found = Squares.Find(Square);
        if (!Found || (*Found)->ToMake.IsEmpty())
            continue;
        FSquare& State = **Found;
        AActor* Actor = State.Actor.Get();
        if (!Actor)
        {
            FActorSpawnParameters Params;
            Params.ObjectFlags |= RF_Transient;
            Actor = World->SpawnActor<AActor>(Params);
            auto* Root = NewObject<USceneComponent>(Actor, TEXT("Root"), RF_Transient);
            // Static, as the blades are: a static component can't attach to a movable one.
            Root->SetMobility(EComponentMobility::Static);
            Actor->SetRootComponent(Root);
            Actor->SetActorTransform(Terrain);
            Root->RegisterComponent();
            Actor->Tags.Add(ActorTag);
            Actor->SetActorHiddenInGame(!bShownNow);
            State.Actor = Actor;
        }
        // One component a step: its preset and mesh, filled before it is registered so its render state is made once.
        auto [Key, Transforms] = State.ToMake.Pop(EAllowShrinking::No);
        UInstancedStaticMeshComponent* Blades = OpenGolfCourseTurf::NewBlades(*Actor, *Key.Key, Key.Value, Materials, NAME_None, RF_Transient);
        Blades->SetupAttachment(Actor->GetRootComponent());
        Blades->AddInstances(Transforms, false, true);
        Blades->RegisterComponent();
        State.Instances += Transforms.Num();
        State.bDone = State.ToMake.IsEmpty();
        return true;
    }
    return false;
}

bool FOpenGolfTurfStreamer::StartNext(TConstArrayView<FIntPoint> Order)
{
    const AOpenGolfTerrainArea* Owner = Area.Get();
    if (!Owner || !Owner->Definition || Presets.IsEmpty())
        return false;
    int32 Scattering = Retiring.Num();
    for (const auto& [Square, State] : Squares)
        Scattering += State->bScattering;
    if (Scattering >= MaxScattering)
        return false;
    for (const FIntPoint& Square : Order)
    {
        if (Squares.Contains(Square))
            continue;
        DropNow(Square);
        TUniquePtr<FSquare> State = MakeUnique<FSquare>();
        State->Window.Reset(Owner->Definition->MakeWindow(OpenGolfCourseTurf::SquareBox(Square), MarginM));
        State->Work = MakeShared<FWork>();
        FWork& Work = *State->Work;
        Work.Square = Square;
        Work.Window = State->Window.Get();
        OpenGolfCourseTurf::AddSquareGround(Work.Ground, Ground, Terrain, Square);
        TArray<const UOpenGolfVegetationPreset*> Read;
        for (const TStrongObjectPtr<UOpenGolfVegetationPreset>& Preset : Presets)
            Read.Add(Preset.Get());
        const double Margin = MarginM;
        const bool bNear = bNearPlayOnly;
        const FTransform At = Terrain;
        State->Task = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Work = State->Work, Read = MoveTemp(Read), Margin, bNear, At]
        {
            Work->Ground.Finish();
            if (!OpenGolfCourseTurf::SquareMayHaveBlades(*Work->Window, Work->Square, Margin, bNear))
            {
                Work->bOk = true;
                return;
            }
            const OpenGolfCourseTurf::FGroundMesh& Ground = Work->Ground;
            OpenGolfCourseTurf::FBatches Batches;
            Work->bOk = OpenGolfCourseTurf::ScatterSquare(*Work->Window, Work->Square, Read, At,
                [&Ground](const FVector& Probe, FVector& Position, FVector& Normal) { return Ground.GroundAt(Probe, Position, Normal); },
                Batches, Work->Error);
            for (auto& [Key, Transforms] : Batches)
                for (int32 First = 0; First < Transforms.Num(); First += OpenGolfTurfStreamerDetail::MaxBladesPerComponent)
                {
                    const int32 Count = FMath::Min(OpenGolfTurfStreamerDetail::MaxBladesPerComponent, Transforms.Num() - First);
                    Work->Components.Emplace(Key, TArray<FTransform>(Transforms.GetData() + First, Count));
                }
        }, UE::Tasks::ETaskPriority::BackgroundNormal);
        State->bScattering = true;
        Squares.Add(Square, MoveTemp(State));
        return true;
    }
    return false;
}

void FOpenGolfTurfStreamer::SetShown(bool bShown)
{
    if (bShown == bShownNow)
        return;
    bShownNow = bShown;
    for (const auto& [Square, State] : Squares)
        if (AActor* Actor = State->Actor.Get())
            Actor->SetActorHiddenInGame(!bShown);
    for (const auto& [Square, Actor] : Dropping)
        if (Actor.IsValid())
            Actor->SetActorHiddenInGame(!bShown);
}

void FOpenGolfTurfStreamer::Tick(TConstArrayView<FVector> FocusCm, bool bShown)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FOpenGolfTurfStreamer::Tick);
    const double TickStart = FPlatformTime::Seconds();
    ON_SCOPE_EXIT { TickMs = 1000 * (FPlatformTime::Seconds() - TickStart); };
    bTicked = true;
    SetShown(bShown);
    Collect();
    if (!bShown)
        return;
    TArray<FVector2D> FocusM;
    for (const FVector& Focus : FocusCm)
        FocusM.Add(ToTerrainM(Focus));
    // Play has reached the next tee: it is a focus now.
    NextM.RemoveAll([&FocusM](const FVector2D& Tee)
        { return Algo::AnyOf(FocusM, [&Tee](const FVector2D& Focus) { return FVector2D::Distance(Focus, Tee) <= ArriveM; }); });
    const TArray<FIntPoint> Order = WantedSquares(CourseM, FocusM, PathM, Radius, Settings.HoleRadiusM, NextM);
    // Squares play has left: released once past the margin, so a camera at the edge does not place and release in turn.
    TArray<FIntPoint> Leaving;
    for (const auto& [Square, State] : Squares)
        if (!Keeps(Square, FocusM, PathM, Radius + Settings.ReleaseMarginM, Settings.HoleRadiusM, NextM))
            Leaving.Add(Square);
    for (const FIntPoint& Square : Leaving)
        Release(Square);
    // Blades first, nearest square first, then new squares, then taking away what play left, while the budget lasts: at
    // least one step a tick, and another only when a step as long as recent ones still fits.
    const double Start = FPlatformTime::Seconds();
    for (int32 Steps = 0;; ++Steps)
    {
        const double ElapsedMs = 1000 * (FPlatformTime::Seconds() - Start);
        if (Steps > 0 && ElapsedMs + StepMs > Settings.BudgetMs)
            break;
        const double StepStart = FPlatformTime::Seconds();
        if (!MakeNext(Order) && !StartNext(Order) && !DropNext())
            break;
        // Recent steps' length, forgetting a long one over a few dozen steps.
        StepMs = FMath::Max(StepMs * 0.95, 1000 * (FPlatformTime::Seconds() - StepStart));
    }
    Wanted = Order;
}

TOptional<FVector> FOpenGolfTurfStreamer::Ahead(const FVector& PreviousCm, const FVector& NowCm, double DeltaS)
{
    // Slower than a walk is standing; faster than a ball flies is a jump.
    constexpr double MinSpeedCm = 500, MaxSpeedCm = 15000;
    if (DeltaS <= 0)
        return {};
    const FVector Velocity = (NowCm - PreviousCm) / DeltaS;
    const double Speed = Velocity.Size2D();
    if (Speed < MinSpeedCm || Speed > MaxSpeedCm)
        return {};
    return NowCm + FVector(Velocity.X, Velocity.Y, 0) * LookAheadS;
}

bool FOpenGolfTurfStreamer::IsSettled() const
{
    if (!bShownNow)
        return true;
    if (!bTicked || !Retiring.IsEmpty() || !Dropping.IsEmpty())
        return false;
    for (const FIntPoint& Square : Wanted)
    {
        const TUniquePtr<FSquare>* State = Squares.Find(Square);
        if (!State || !(*State)->bDone)
            return false;
    }
    return true;
}

int32 FOpenGolfTurfStreamer::NumPlaced() const
{
    int32 Count = 0;
    for (const auto& [Square, State] : Squares)
        Count += State->bDone;
    return Count;
}

int64 FOpenGolfTurfStreamer::NumInstances() const
{
    int64 Count = 0;
    for (const auto& [Square, State] : Squares)
        Count += State->Instances;
    return Count;
}

TMap<FIntPoint, AActor*> FOpenGolfTurfStreamer::PlacedSquares() const
{
    TMap<FIntPoint, AActor*> Result;
    for (const auto& [Square, State] : Squares)
        if (State->bDone)
            Result.Add(Square, State->Actor.Get());
    return Result;
}

void UOpenGolfTurfStreamerSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    Start(InWorld);
}

void UOpenGolfTurfStreamerSubsystem::Start(UWorld& World)
{
    for (TActorIterator<AOpenGolfTerrainArea> It(&World); It; ++It)
        if (It->Definition && !It->TurfPresets.IsEmpty())
        {
            Streamer = MakeUnique<FOpenGolfTurfStreamer>(**It);
            Streamer->SetHolePath(HolePathCm);
            Streamer->SetNextTee(NextTeeCm);
            break;
        }
}

void UOpenGolfTurfStreamerSubsystem::Deinitialize()
{
    Streamer.Reset();
    Super::Deinitialize();
}

void UOpenGolfTurfStreamerSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (!Streamer)
        return;
    TArray<FVector> Focus;
    TMap<TWeakObjectPtr<const APlayerController>, FVector> Cameras;
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
        if (const APlayerController* Controller = It->Get(); Controller && Controller->IsLocalController() && Controller->PlayerCameraManager)
        {
            const FVector Camera = Controller->PlayerCameraManager->GetCameraLocation();
            Focus.Add(Camera);
            // A camera following a shot: where it is going, too.
            if (const FVector* Before = LastCameraCm.Find(Controller))
                if (const TOptional<FVector> Ahead = FOpenGolfTurfStreamer::Ahead(*Before, Camera, DeltaTime))
                    Focus.Add(*Ahead);
            Cameras.Add(Controller, Camera);
        }
    LastCameraCm = MoveTemp(Cameras);
    for (TActorIterator<AOpenFairwayBall> It(GetWorld()); It; ++It)
        Focus.Add(It->GetActorLocation());
    Streamer->Tick(Focus, OpenGolfTurfStreamerDetail::GrassShown());
}

bool UOpenGolfTurfStreamerSubsystem::IsTickable() const
{
    return Streamer.IsValid();
}

TStatId UOpenGolfTurfStreamerSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UOpenGolfTurfStreamerSubsystem, STATGROUP_Tickables);
}

void UOpenGolfTurfStreamerSubsystem::SetHolePath(TConstArrayView<FVector> PathCm)
{
    HolePathCm = TArray<FVector>(PathCm);
    // The streamer keeps the next tee's squares until the camera gets there.
    NextTeeCm.Reset();
    if (Streamer)
        Streamer->SetHolePath(PathCm);
}

void UOpenGolfTurfStreamerSubsystem::SetNextTee(TOptional<FVector> TeeCm)
{
    NextTeeCm = TeeCm;
    if (Streamer)
        Streamer->SetNextTee(TeeCm);
}

bool UOpenGolfTurfStreamerSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}
