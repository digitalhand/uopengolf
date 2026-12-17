// SPDX-License-Identifier: MIT
#include "OpenGolfWaterBody.h"
#include "OpenGolfOcean.h"
#include "OpenGolfOutline.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfWaterFill.h"
#include "OpenGolfWaterLog.h"
#include "OpenGolfWaterWaves.h"
#include "OpenFairwayBall.h"
#include "OpenFairway/Polygon.h"
#include "Algo/Reverse.h"
#include "Components/SplineComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "WaterBodyComponent.h"
#include "WaterBodyLakeActor.h"
#include "WaterMeshComponent.h"
#include "WaterRuntimeSettings.h"
#include "WaterSplineComponent.h"
#include "WaterSplineMetadata.h"
#include "WaterTerrainComponent.h"
#include "WaterZoneActor.h"

DEFINE_LOG_CATEGORY(LogOpenGolfWater);

const FName AOpenGolfWaterBody::WaterTag(TEXT("OpenGolf.Water"));
#if WITH_EDITOR
AOpenGolfWaterBody::FOnWaterEdited AOpenGolfWaterBody::OnWaterEdited;
#endif

namespace
{
    /** Outline samples stay this close to the curve. */
    constexpr double SampleToleranceCm = 5.0;
    constexpr double NaturalBankToleranceCm = 0.5;
    const TCHAR* DefaultMaterialPath = TEXT("/OpenGolfCourse/Water/MI_GolfPond.MI_GolfPond");
    /** The plugin's own lake look, while the course kit's has not been built. */
    const TCHAR* PluginLakeMaterialPath = TEXT("/Water/Materials/WaterSurface/Water_Material_Lake.Water_Material_Lake");
    const TCHAR* DefaultUnderwaterPath = TEXT("/Water/Materials/PostProcessing/M_UnderWater_PostProcess_Volume.M_UnderWater_PostProcess_Volume");
    /** The lake's collision (which finds a camera under the water) reaches this far below the deepest ground. */
    constexpr double CollisionBelowFloorCm = 100.0;
    /** The zone's ground texture: about one texel per this many cm, within the plugin's limits. */
    constexpr double ZoneTexelCm = 50.0;
    constexpr int32 MinZoneResolution = 512, MaxZoneResolution = 2048;
}

namespace
{
    /**
     * The terrain's own height (world Z, cm) at a plan point, where one of Areas covers it. With bBeforeBeds it is the
     * ground as designed, before any water bed is carved: a natural bank's slope is laid from its level, so the level
     * fits the ground it was cut from (and the beds the terrain holds may still be the last carve's).
     */
    struct FTerrainHeights
    {
        TArray<TPair<const UOpenGolfTerrainDefinition*, FTransform>> Areas;
        bool bBeforeBeds = false;

        explicit FTerrainHeights(const UWorld* World, bool bInBeforeBeds = false) : bBeforeBeds(bInBeforeBeds)
        {
            if (World)
                for (TActorIterator<AOpenGolfTerrainArea> It(const_cast<UWorld*>(World)); It; ++It)
                    if (It->Definition)
                        Areas.Add({It->Definition, It->GetActorTransform()});
        }

        TOptional<double> At(const FVector2D& PointCm, double NearZ) const
        {
            for (const auto& [Terrain, ToWorld] : Areas)
            {
                const FVector2D LocalM(ToWorld.InverseTransformPosition(FVector(PointCm, NearZ)) / 100.0);
                if (FBox2D(Terrain->MinimumM, Terrain->MaximumM).IsInside(LocalM))
                {
                    const double HeightM = bBeforeBeds ? Terrain->HeightBeforeWaterBeds(LocalM) : Terrain->HeightAt(LocalM);
                    return ToWorld.TransformPosition(FVector(LocalM, HeightM) * 100.0).Z;
                }
            }
            return {};
        }
    };

    /**
     * The ground at a plan point (world cm): the terrain's own height where a terrain area covers it, so the water fits
     * the ground as designed whether or not its meshes are loaded, else the first thing under the point that is not a
     * ball obstacle, traced from well above NearZ.
     */
    TOptional<double> GroundHeight(UWorld* World, const FTerrainHeights& Terrain, const FVector2D& PointCm, double NearZ)
    {
        if (const TOptional<double> Height = Terrain.At(PointCm, NearZ))
            return Height;
        if (!World)
            return {};
        const FVector Point(PointCm, NearZ);
        FCollisionQueryParams Params(SCENE_QUERY_STAT(OpenGolfWaterGround), false);
        for (int32 Attempt = 0; Attempt < 8; ++Attempt)
        {
            FHitResult Hit;
            if (!World->LineTraceSingleByChannel(Hit, Point + FVector(0, 0, 50000), Point - FVector(0, 0, 50000), ECC_Visibility, Params))
                return {};
            if (!AOpenFairwayBall::IsObstacle(Hit.GetComponent()))
                return Hit.ImpactPoint.Z;
            Params.AddIgnoredComponent(Hit.GetComponent());
        }
        return {};
    }
}

AOpenGolfWaterBody::AOpenGolfWaterBody()
{
    Outline = CreateDefaultSubobject<USplineComponent>(TEXT("Outline"));
    SetRootComponent(Outline);
    Outline->SetClosedLoop(true);
    Outline->SetMobility(EComponentMobility::Static);
    Tags.Add(WaterTag);
#if WITH_EDITORONLY_DATA
    // The rules need every lake wherever the player is.
    bIsSpatiallyLoaded = false;
#endif
}

double AOpenGolfWaterBody::GetLevelCm() const
{
    return GetActorLocation().Z;
}

TArray<FVector2D> AOpenGolfWaterBody::GetOutlineCm() const
{
    return Outline ? OpenGolfOutline::SampleSpline(*Outline, bNaturalBank ? NaturalBankToleranceCm : SampleToleranceCm) : TArray<FVector2D>();
}

bool AOpenGolfWaterBody::HoldsWaterAt(const FVector2D& PointCm) const
{
    for (const FOpenGolfWaterEdge& Edge : FilledEdges)
        if (OpenFairway::Polygon::Contains(Edge.PointsCm, PointCm))
            return true;
    return false;
}

TOptional<double> AOpenGolfWaterBody::TerrainHeightAt(const FVector2D& PointCm) const
{
    return FTerrainHeights(GetWorld()).At(PointCm, GetLevelCm());
}

TArray<FOpenFairwayWaterVolume> AOpenGolfWaterBody::MakeVolumes() const
{
    // The edges run on under the bank; there the ground is above the level, so a ball on it cannot be under the
    // surface, and the physics' own test (lowest point below the level, inside the edge) finds the true waterline.
    TArray<FOpenFairwayWaterVolume> Volumes;
    for (const FOpenGolfWaterEdge& Edge : FilledEdges)
    {
        FOpenFairwayWaterVolume& Volume = Volumes.AddDefaulted_GetRef();
        Volume.OutlineCm = Edge.PointsCm;
        Volume.LevelCm = GetLevelCm();
        Volume.MaxDepthCm = MaxDepthCm;
        Volume.Settings = Physics;
        Volume.Owner = const_cast<AOpenGolfWaterBody*>(this);
    }
    return Volumes;
}

FOpenGolfWaterBed AOpenGolfWaterBody::MakeBed(const AOpenGolfTerrainArea& Area) const
{
    const FTransform& ToWorld = Area.GetActorTransform();
    FOpenGolfWaterBed Bed;
    for (const FVector2D& Point : GetOutlineCm())
        Bed.OutlineM.Add(FVector2D(ToWorld.InverseTransformPosition(FVector(Point, GetLevelCm()))) / 100.0);
    Bed.LevelM = ToWorld.InverseTransformPosition(GetActorLocation()).Z / 100.0;
    Bed.DepthM = BedDepthCm / 100.0;
    Bed.BankWidthM = BankWidthCm / 100.0;
    Bed.LipWidthM = LipWidthCm / 100.0;
    Bed.bNaturalBank = bNaturalBank;
    Bed.BankSlopeWidthM = bNaturalBank ? BankSlopeWidthCm / 100.0 : 0.0;
    Bed.BankHeightM = FreeboardCm / 100.0;
    Bed.EdgeHeightMinM = FMath::Min(BankFaceMinCm, BankFaceMaxCm) / 100.0;
    Bed.EdgeHeightMaxM = FMath::Max(BankFaceMinCm, BankFaceMaxCm) / 100.0;
    Bed.ShoreMinWidthM = ShoreMinWidthCm / 100.0;
    Bed.ShoreMaxWidthM = ShoreMaxWidthCm / 100.0;
    Bed.UpdateBounds();
    // A bank taller than its face is graded down to it, as far out as the designed ground stands over the slope.
    if (const UOpenGolfTerrainDefinition* Terrain = Area.Definition; Terrain && Bed.CrestReachM() > 0)
        Bed.GradeReachM = Bed.MeasureGradeReach([Terrain](FVector2D PointM) { return Terrain->HeightBeforeWaterBeds(PointM); });
    return Bed;
}

TArray<FOpenGolfWaterBed> AOpenGolfWaterBody::CollectBeds(const AOpenGolfTerrainArea& Area)
{
    TArray<const AOpenGolfWaterBody*> Bodies;
    if (UWorld* World = Area.GetWorld())
        for (TActorIterator<AOpenGolfWaterBody> It(World); It; ++It)
            if (IsValid(*It) && !It->IsActorBeingDestroyed())
                Bodies.Add(*It);
    // By name, so the definition does not change when nothing about the water has.
    Bodies.Sort([](const AOpenGolfWaterBody& A, const AOpenGolfWaterBody& B) { return A.GetFName().LexicalLess(B.GetFName()); });
    TArray<FOpenGolfWaterBed> Beds;
    const UOpenGolfTerrainDefinition* Terrain = Area.Definition;
    const FBox2D TerrainM = Terrain ? FBox2D(Terrain->MinimumM, Terrain->MaximumM) : FBox2D(ForceInit);
    for (const AOpenGolfWaterBody* Body : Bodies)
    {
        FOpenGolfWaterBed Bed = Body->MakeBed(Area);
        if (Bed.BoundsM.bIsValid && (!TerrainM.bIsValid || TerrainM.Intersect(Bed.BoundsM)))
            Beds.Add(MoveTemp(Bed));
    }
    return Beds;
}

FString AOpenGolfWaterBody::BedFingerprint() const
{
    FString Text = FString::Printf(TEXT("%s|%.1f|%.1f|%.1f"), *GetFName().ToString(), GetLevelCm(), BedDepthCm, BankWidthCm);
    // Only a cut or a shore adds to it, so water without them keeps the fingerprint it was saved with.
    if (LipWidthCm > 0)
        Text += FString::Printf(TEXT("|lip %.1f"), LipWidthCm);
    if (bNaturalBank)
        Text += TEXT("|natural");
    if (bNaturalBank && BankSlopeWidthCm > 0)
        Text += FString::Printf(TEXT("|face %.1f/%.1f/%.1f/%.1f"), BankSlopeWidthCm, FreeboardCm, BankFaceMinCm, BankFaceMaxCm);
    if (ShoreMinWidthCm > 0 || ShoreMaxWidthCm > 0)
        Text += FString::Printf(TEXT("|shore %.1f-%.1f"), ShoreMinWidthCm, ShoreMaxWidthCm);
    for (const FVector2D& Point : GetOutlineCm())
        Text += FString::Printf(TEXT("|%.0f,%.0f"), Point.X, Point.Y);
    return Text;
}

void AOpenGolfWaterBody::Refill()
{
    FilledEdges.Reset();
    bFilled = true;
    FloorCm = GetLevelCm() - MaxDepthCm;
    const TArray<FVector2D> Seed = GetOutlineCm();
    if (Seed.Num() < 3)
        return;
    if (!OpenGolfOutline::IsSimple(Seed))
        UE_LOG(LogOpenGolfWater, Warning, TEXT("%s: the water's outline crosses itself; untangle its points."), *GetActorNameOrLabel());

    UWorld* World = GetWorld();
    const FTerrainHeights Terrain(World);
    const double Level = GetLevelCm();
    OpenGolfWaterFill::FSettings Settings;
    Settings.SpillLimitCm = SpillLimitCm;
    Settings.SkirtCm = ShoreSkirtCm;
    const OpenGolfWaterFill::FResult Fill = OpenGolfWaterFill::Flood(Seed, Level,
        [&](const FVector2D& PointCm) { return GroundHeight(World, Terrain, PointCm, Level); }, Settings);
    for (const TArray<FVector2D>& Edge : Fill.EdgesCm)
        FilledEdges.AddDefaulted_GetRef().PointsCm = Edge;
    if (Fill.LowestGroundCm.IsSet())
        FloorCm = *Fill.LowestGroundCm;

    FString Warning;
    if (Fill.bSpilled)
        Warning = FString::Printf(TEXT("%s: the water spills over the bank near (%.0f, %.0f) cm and stops %.0f m past the outline. "
            "Fit Level To Banks, raise the bank there, or allow a larger Spill Limit."),
            *GetActorNameOrLabel(), Fill.SpillAtCm.X, Fill.SpillAtCm.Y, SpillLimitCm / 100.0);
    else if (FilledEdges.IsEmpty())
        Warning = FString::Printf(TEXT("%s: no ground inside the outline is below the water's level, so it holds no water. "
            "Carve its bed (Apply Edits, or sync the water beds) or lower the level."), *GetActorNameOrLabel());
    if (!Warning.IsEmpty() && Warning != LastFillWarning)
        UE_LOG(LogOpenGolfWater, Warning, TEXT("%s"), *Warning);
    LastFillWarning = Warning;
}

void AOpenGolfWaterBody::RebuildWater()
{
    Refill();
    FitLakes();
}

void AOpenGolfWaterBody::FitLakes()
{
#if WITH_EDITOR
    UWorld* World = GetWorld();
    // The plugin builds lakes in the editor only; a play world has the ones the level saved (or a copy of them).
    if (!World || !GIsEditor || World->IsPlayInEditor() || IsTemplate() || HasAnyFlags(RF_ClassDefaultObject | RF_NeedLoad))
        return;
    if (bIsEditorPreviewActor)
        return;
    Lakes.RemoveAll([](const TObjectPtr<AWaterBodyLake>& Lake) { return !IsValid(Lake); });
    // Every edge needs a lake; spare ones go.
    while (Lakes.Num() > FilledEdges.Num())
    {
        if (AWaterBodyLake* Spare = Lakes.Pop())
            Spare->Destroy();
    }
    if (FilledEdges.IsEmpty())
        return;
    EnsureWaterZone(World);

    UMaterialInterface* Look = WaterMaterial.IsNull()
        ? LoadObject<UMaterialInterface>(nullptr, DefaultMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet) : WaterMaterial.LoadSynchronous();
    if (!Look)
        Look = LoadObject<UMaterialInterface>(nullptr, PluginLakeMaterialPath);
    UMaterialInterface* Under = UnderwaterMaterial.IsNull()
        ? LoadObject<UMaterialInterface>(nullptr, DefaultUnderwaterPath) : UnderwaterMaterial.LoadSynchronous();
    const double Level = GetLevelCm();
    // Deep enough that the lake's collision, which finds a camera under the water, reaches the bed everywhere.
    const double Depth = FMath::Max(Level - FMath::Min(FloorCm, Level), 1.0) + CollisionBelowFloorCm;

    for (int32 Index = 0; Index < FilledEdges.Num(); ++Index)
    {
        const TArray<FVector2D>& Edge = FilledEdges[Index].PointsCm;
        FBox2D Plan(Edge);
        const FVector Location(Plan.GetCenter(), Level);
        if (!Lakes.IsValidIndex(Index))
        {
            FActorSpawnParameters Params;
            Params.ObjectFlags |= RF_Transactional;
            Params.OverrideLevel = GetLevel();
            Lakes.Add(World->SpawnActor<AWaterBodyLake>(AWaterBodyLake::StaticClass(), FTransform(Location), Params));
        }
        AWaterBodyLake* Lake = Lakes[Index];
        if (!Lake)
            continue;
        Lake->Modify();
        Lake->SetActorLabel(FString::Printf(TEXT("%s_Lake%d"), *GetActorLabel(), Index + 1));
        Lake->SetFolderPath(GetFolderPath().IsNone() ? FName(TEXT("Water")) : GetFolderPath());
        Lake->SetActorLocationAndRotation(Location, FRotator::ZeroRotator);
        Lake->Tags.AddUnique(WaterTag);

        UWaterBodyComponent* Body = Lake->GetWaterBodyComponent();
        UWaterSplineComponent* Spline = Lake->GetWaterSpline();
        if (!Body || !Spline)
            continue;
        Body->Modify();
        // Our terrain is not a Landscape, and it carves its own bed.
        Body->bAffectsLandscape = false;
        Body->CurveSettings.ChannelDepth = static_cast<float>(Depth);
        Body->SetWaterAndUnderWaterPostProcessMaterial(Look, Under);
        Body->SetWaterInfoMaterial(GetDefault<UWaterRuntimeSettings>()->GetDefaultWaterInfoMaterial());

        // The edge, straight between its points, flat at the level; the plugin wants it anticlockwise.
        TArray<FVector> Points;
        Points.Reserve(Edge.Num());
        for (const FVector2D& Point : Edge)
            Points.Add(FVector(Point - Plan.GetCenter(), 0.0));
        if (OpenFairway::Polygon::SignedArea(Edge) < 0.0)
            Algo::Reverse(Points);
        Spline->Modify();
        Spline->ResetSpline(Points);
        for (int32 Point = 0; Point < Spline->GetNumberOfSplinePoints(); ++Point)
            Spline->SetSplinePointType(Point, ESplinePointType::Linear, false);
        Spline->SetClosedLoop(true, false);
        Spline->UpdateSpline();
        if (UWaterSplineMetadata* Metadata = Lake->GetWaterSplineMetadata())
            for (FInterpCurvePoint<float>& Point : Metadata->Depth.Points)
                Point.OutVal = static_cast<float>(Depth);

        FOnWaterBodyChangedParams Changed;
        Changed.bShapeOrPositionChanged = true;
        Changed.bUserTriggered = true;
        Body->OnWaterBodyChanged(Changed);
    }
    // The zone covers the lakes as now drawn; the wind's waves and calm reach the new ones.
    EnsureWaterZone(World);
    if (UOpenGolfWaterWaves* Waves = World->GetSubsystem<UOpenGolfWaterWaves>())
        Waves->Apply();
#endif
}

AWaterZone* AOpenGolfWaterBody::EnsureWaterZone(UWorld* World)
{
#if WITH_EDITOR
    if (!World || !GIsEditor || World->IsPlayInEditor())
        return nullptr;
    FBox2D Water(ForceInit);
    for (TActorIterator<AOpenGolfWaterBody> It(World); It; ++It)
        if (IsValid(*It) && !It->IsActorBeingDestroyed())
            for (const FOpenGolfWaterEdge& Edge : It->GetFilledEdges())
                for (const FVector2D& Point : Edge.PointsCm)
                    Water += Point;
    if (Water.bIsValid)
        Water = Water.ExpandBy(ZoneMarginCm);
    // An ocean brings its own zone, already reaching past its shore, and the far sea beyond it.
    const AOpenGolfOcean* Sea = nullptr;
    for (TActorIterator<AOpenGolfOcean> It(World); It; ++It)
        if (IsValid(*It) && It->HasShore())
        {
            Water += It->ZoneCm;
            Sea = Sea ? Sea : *It;
        }
    if (!Water.bIsValid)
        return nullptr;

    AWaterZone* Zone = nullptr;
    for (TActorIterator<AWaterZone> It(World); It && !Zone; ++It)
        if (IsValid(*It))
            Zone = *It;
    if (!Zone)
    {
        FActorSpawnParameters Params;
        Params.ObjectFlags |= RF_Transactional;
        Zone = World->SpawnActor<AWaterZone>(AWaterZone::StaticClass(), FTransform(FVector(Water.GetCenter(), 0.0)), Params);
        if (!Zone)
            return nullptr;
        Zone->SetActorLabel(TEXT("WaterZone"));
        Zone->SetFolderPath(TEXT("Water"));
    }
    const FVector2D Size = Water.GetSize();
    const FVector Middle(Water.GetCenter(), Zone->GetActorLocation().Z);
    auto Texels = [](double SizeCm)
    {
        return FMath::Clamp(static_cast<int32>(FMath::RoundUpToPowerOfTwo(static_cast<uint32>(SizeCm / ZoneTexelCm))), MinZoneResolution, MaxZoneResolution);
    };
    const FIntPoint Resolution(Texels(Size.X), Texels(Size.Y));
    // The plugin does not export the resolution's getter; its stored value is read through reflection.
    const FStructProperty* ResolutionProperty = FindFProperty<FStructProperty>(AWaterZone::StaticClass(), TEXT("RenderTargetResolution"));
    const FIntPoint* Stored = ResolutionProperty ? ResolutionProperty->ContainerPtrToValuePtr<FIntPoint>(Zone) : nullptr;
    if (!Zone->GetActorLocation().Equals(Middle, 1.0) || !Zone->GetZoneExtent().Equals(Size, 1.0) || !Stored || *Stored != Resolution)
    {
        Zone->Modify();
        Zone->SetActorLocation(Middle);
        Zone->SetZoneExtent(Size);
        Zone->SetRenderTargetResolution(Resolution);
    }

    // The zone draws its ground from the terrain: the outer Landscapes on their own, the built surfaces through a
    // water terrain component each. Vegetation is not ground.
    for (TActorIterator<AOpenGolfTerrainArea> Area(World); Area; ++Area)
        for (AActor* Generated : Area->GeneratedActors)
        {
            auto* Surface = Cast<AStaticMeshActor>(Generated);
            if (!IsValid(Surface) || Surface->FindComponentByClass<UWaterTerrainComponent>())
                continue;
            const FBox Bounds = Surface->GetComponentsBoundingBox();
            if (!FBox2D(FVector2D(Bounds.Min), FVector2D(Bounds.Max)).Intersect(Water))
                continue;
            Surface->Modify();
            auto* Ground = NewObject<UWaterTerrainComponent>(Surface, NAME_None, RF_Transactional);
            Surface->AddInstanceComponent(Ground);
            Ground->RegisterComponent();
        }
    if (Sea)
    {
        Zone->SetFarMeshMaterial(Sea->GetFarMaterial());
        if (UWaterMeshComponent* Mesh = Zone->GetWaterMeshComponent(); Mesh && Mesh->FarDistanceMeshExtent != Sea->FarExtentCm)
        {
            Mesh->Modify();
            Mesh->FarDistanceMeshExtent = Sea->FarExtentCm;
        }
    }
    Zone->MarkForRebuild(EWaterZoneRebuildFlags::All);
    return Zone;
#else
    return nullptr;
#endif
}

void AOpenGolfWaterBody::FitLevelToBanks()
{
    UWorld* World = GetWorld();
    const TArray<FVector2D> Edge = GetOutlineCm();
    if (!World || Edge.Num() < 3)
        return;
    double Lowest = TNumericLimits<double>::Max();
    // A natural bank fits the ground as designed: its slope is laid down from the level, and the finer outline can fall
    // inside the previous coarse carve when the profile is applied.
    const FTerrainHeights Terrain(World, bNaturalBank);
    for (const FVector2D& Point : Edge)
        if (const TOptional<double> Ground = GroundHeight(World, Terrain, Point, GetLevelCm()))
            Lowest = FMath::Min(Lowest, *Ground);
    if (Lowest == TNumericLimits<double>::Max())
    {
        UE_LOG(LogOpenGolfWater, Warning, TEXT("%s: no ground under the outline to fit the water to."), *GetActorNameOrLabel());
        return;
    }
    Modify();
    Outline->Modify();
    // Keep every point where it is in plan while the actor moves to the new level; then lay the points on the surface.
    TArray<FVector> Points;
    for (int32 I = 0; I < Outline->GetNumberOfSplinePoints(); ++I)
        Points.Add(Outline->GetLocationAtSplinePoint(I, ESplineCoordinateSpace::World));
    FVector Location = GetActorLocation();
    Location.Z = Lowest - FreeboardCm;
    SetActorLocation(Location);
    for (int32 I = 0; I < Points.Num(); ++I)
    {
        Outline->SetLocationAtSplinePoint(I, FVector(Points[I].X, Points[I].Y, Location.Z), ESplineCoordinateSpace::World, false);
        FVector Arrive = Outline->GetArriveTangentAtSplinePoint(I, ESplineCoordinateSpace::World);
        FVector Leave = Outline->GetLeaveTangentAtSplinePoint(I, ESplineCoordinateSpace::World);
        Arrive.Z = Leave.Z = 0.0;
        Outline->SetTangentsAtSplinePoint(I, Arrive, Leave, ESplineCoordinateSpace::World, false);
    }
    Outline->UpdateSpline();
    RebuildWater();
#if WITH_EDITOR
    OnWaterEdited.Broadcast(this);
#endif
}

void AOpenGolfWaterBody::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    RebuildWater();
}

void AOpenGolfWaterBody::Destroyed()
{
#if WITH_EDITOR
    // Deleting the pond in the editor deletes its water; a play world ends with its own copies.
    if (GIsEditor && GetWorld() && !GetWorld()->IsGameWorld())
        for (AWaterBodyLake* Lake : Lakes)
            if (IsValid(Lake))
                Lake->Destroy();
#endif
    Super::Destroyed();
}

void AOpenGolfWaterBody::PostDuplicate(bool bDuplicateForPIE)
{
    Super::PostDuplicate(bDuplicateForPIE);
    if (!bDuplicateForPIE)
        Lakes.Reset();
}

void AOpenGolfWaterBody::BeginPlay()
{
    Super::BeginPlay();
    // A level saved before the water filled its bed: fill it now, for the ball at least.
    if (!bFilled)
        Refill();
    if (!FilledEdges.IsEmpty() && Lakes.IsEmpty())
        UE_LOG(LogOpenGolfWater, Warning, TEXT("%s: has no lakes to draw its water; rebuild it in the editor (RebuildWater.py) and save the level."),
            *GetActorNameOrLabel());
    if (UOpenFairwayWaterSubsystem* Water = GetWorld() ? GetWorld()->GetSubsystem<UOpenFairwayWaterSubsystem>() : nullptr)
    {
        for (const FOpenFairwayWaterVolume& Volume : MakeVolumes())
        {
            const int32 Handle = Water->Register(Volume);
            if (Handle != INDEX_NONE)
                WaterHandles.Add(Handle);
        }
        if (WaterHandles.IsEmpty())
            UE_LOG(LogOpenGolfWater, Warning, TEXT("%s: holds no water to play; draw its outline over its bed."), *GetActorNameOrLabel());
    }
}

void AOpenGolfWaterBody::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UOpenFairwayWaterSubsystem* Water = GetWorld() ? GetWorld()->GetSubsystem<UOpenFairwayWaterSubsystem>() : nullptr)
        for (const int32 Handle : WaterHandles)
            Water->Unregister(Handle);
    WaterHandles.Reset();
    Super::EndPlay(EndPlayReason);
}

#if WITH_EDITOR
void AOpenGolfWaterBody::PostEditMove(bool bFinished)
{
    Super::PostEditMove(bFinished);
    // The spline editor ends every point, tangent, insert and delete edit here too.
    if (bFinished)
        OnWaterEdited.Broadcast(this);
}

void AOpenGolfWaterBody::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
    Super::PostEditChangeProperty(Event);
    RebuildWater();
    if (Event.ChangeType != EPropertyChangeType::Interactive)
        OnWaterEdited.Broadcast(this);
}
#endif
