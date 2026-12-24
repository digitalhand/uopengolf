// SPDX-License-Identifier: MIT
#include "UOpenGolfRange.h"
#include "OpenGolfEnvironment.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "UObject/UObjectGlobals.h"
#include "Engine/World.h"
#include "Hole/OpenGolfCupComponent.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "OpenFairwayBall.h"
#include "OpenGolfFlagstickComponent.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfTurfStreamer.h"
#include "OpenGolfWindSubsystem.h"
#include "Play/OpenGolfPlayRules.h"
#include "UOpenGolfBall.h"
#include "UOpenGolfGameMode.h"
#include "GolfCourseDefinition.h"

namespace
{
    TAutoConsoleVariable<int32> CVarGrass3D(TEXT("uopengolf.Grass3D"), 1,
        TEXT("3D grass and ground cover on the terrain: 0 hides it, 1 shows it."), ECVF_Default);
    TAutoConsoleVariable<float> CVarWindMph(TEXT("uopengolf.WindMph"), 0.0f,
        TEXT("Wind speed in mph at 10 m for the range ball, flag and vegetation. Applied when it changes."), ECVF_Default);
    TAutoConsoleVariable<float> CVarWindFromDeg(TEXT("uopengolf.WindFromDeg"), 0.0f,
        TEXT("Direction the wind blows from, degrees clockwise from the target line: 0 headwind, 90 from the right, 180 tailwind."), ECVF_Default);
    TAutoConsoleVariable<float> CVarGreenStimp(TEXT("uopengolf.GreenStimp"), 10.0f,
        TEXT("Green speed for the range ball as a stimp reading in feet (8-15). Applied when it changes, from the next shot."), ECVF_Default);
    constexpr float CmPerM = 100.0f;
} // namespace

AUOpenGolfRange::AUOpenGolfRange()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = IdleTickIntervalS;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Tee"));
    RootComponent->SetMobility(EComponentMobility::Static);
    Cup = CreateDefaultSubobject<UOpenGolfCupComponent>(TEXT("Cup"));
    Cup->SetupAttachment(RootComponent);
}

template <typename T>
T* AUOpenGolfRange::AddLayoutComponent(FName Name, const TCHAR* Folder)
{
    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.ObjectFlags |= RF_Transactional;
    AActor* Actor = GetWorld()->SpawnActor<AActor>(Params);
    auto* Component = NewObject<T>(Actor, Name, RF_Transactional);
    Actor->SetRootComponent(Component);
    Actor->AddInstanceComponent(Component);
    Component->SetMobility(EComponentMobility::Static);
    Component->SetupAttachment(RootComponent);
    // Register after the layout has its final transforms, including in runtime fallback maps.
#if WITH_EDITOR
    Actor->SetActorLabel(Name.ToString());
    Actor->SetFolderPath(FName(Folder));
#endif
    LayoutActors.Add(Actor);
    return Component;
}

void AUOpenGolfRange::BuildDefaultLayout()
{
    LayoutActors.RemoveAll([](const TObjectPtr<AActor>& Actor)
        { return !IsValid(Actor); });
    if (!GetWorld() || IsTemplate() || !LayoutActors.IsEmpty())
        return;
    Modify();
    PostProcess = AddLayoutComponent<UPostProcessComponent>(TEXT("RangeView"), TEXT("Range/Lighting"));
    PostProcess->bUnbound = true;

    // The terrain area supplies the ground; AlignLayoutToTerrain puts the flag on it.
    Flagstick = AddLayoutComponent<UOpenGolfFlagstickComponent>(TEXT("Flagstick"), TEXT("Range/Targets"));
    Flagstick->SetRelativeLocation(FVector(HoleDistanceM * CmPerM, 0, 0));
    // Like the rest of the range, it is movable; its cloth child moves every frame.
    Flagstick->SetMobility(EComponentMobility::Movable);

    if (!AOpenGolfEnvironment::Find(GetWorld()))
    {
        auto* Environment = GetWorld()->SpawnActor<AOpenGolfEnvironment>();
#if WITH_EDITOR
        if (Environment)
        {
            Environment->SetActorLabel(TEXT("Environment_Daylight"));
            Environment->SetFolderPath(TEXT("Range/Lighting"));
        }
#endif
    }
    for (const auto& Actor : LayoutActors)
        Actor->RegisterAllComponents();
    RefreshPresentation();
}

void AUOpenGolfRange::BeginPlay()
{
    Super::BeginPlay();
    AppliedWindVarMph = CVarWindMph.GetValueOnGameThread();
    AppliedWindVarFromDeg = CVarWindFromDeg.GetValueOnGameThread();
    AppliedWindBall.Reset();
    ApplyWindSettings();
    BuildDefaultLayout();
    if (auto* Environment = AOpenGolfEnvironment::Find(GetWorld()))
        Environment->OnSettingsChanged.AddUObject(this, &AUOpenGolfRange::InvalidateHoleMap);
    RefreshPresentation();
    if (IsValid(Flagstick))
    {
        FVector Ground, Normal = FVector::UpVector;
        if (IsValid(Terrain) && Terrain->GroundAt(Flagstick->GetComponentLocation(), Ground, Normal, AUOpenGolfBall::ContactChannel))
            Flagstick->SetWorldLocation(Ground);
        Cup->PlaceAtFlagstick(Flagstick, Normal);
    }
    OriginalCup = Cup->GetFlagstick() ? Cup->GetCupDescriptor() : FOpenFairwayCup{GetTeeLocation(), FVector::UpVector};
    ApplyTurfMowing();
    // Captured on the first tick, once the flag stands on the ground and the grass switch is applied.
    InvalidateHoleMap();
}

FVector AUOpenGolfRange::GetCupLocation() const
{
    const UOpenGolfCupComponent* Active = GetCup();
    if (Active && Active->GetFlagstick())
        return Active->GetCupLocation();
    return IsValid(Flagstick) ? Flagstick->GetComponentLocation() : GetTeeLocation();
}

TOptional<double> AUOpenGolfRange::GetHeightChangeM(const FVector2D& From, const FVector2D& To) const
{
    return HoleMapHeights.IsValid() ? (HoleMapHeights.At(To) - HoleMapHeights.At(From)) / CmPerM : TOptional<double>();
}

FVector AUOpenGolfRange::GetTargetLineEnd() const
{
    if (IsPracticeRange())
        return GetActorLocation() + FVector(TargetLineM * CmPerM, 0, 0);
    return HasActorBegunPlay() ? OriginalCup.Position : GetCupLocation();
}

bool AUOpenGolfRange::IsOnTeePad(const FVector& Location) const
{
    const UOpenGolfTerrainDefinition* Definition = IsValid(Terrain) ? Terrain->Definition.Get() : nullptr;
    const UOpenGolfSurfacePreset* Ground = Definition
        ? Definition->SurfaceAt(FVector2D(Terrain->GetActorTransform().InverseTransformPosition(Location)) / CmPerM) : nullptr;
    return Ground && Ground->Surface == EOpenFairwaySurface::Fairway && Ground->bKeepVegetationOff;
}

const UOpenGolfCupComponent* AUOpenGolfRange::GetCupInPlay(const FVector& Location) const
{
    if (!IsPracticeRange() || TargetCup)
        return GetCup();
    // The tee's near end lies within a chip of the putting green, but shots from the tee go down the range.
    const double DistanceM = FVector::Dist2D(Location, GetCupLocation()) / CmPerM;
    return OpenGolfPlay::IsShortGame(DistanceM, false) && !IsOnTeePad(Location) ? Cup : nullptr;
}

void AUOpenGolfRange::PlaceTarget(const FOpenFairwayCup& Surface)
{
    if (!IsPracticeRange())
    {
        Cup->PlaceOnSurface(Surface, Flagstick);
        return;
    }
    if (!TargetCup)
    {
        FActorSpawnParameters Params;
        Params.Owner = this;
        Params.ObjectFlags |= RF_Transient;
        AActor* Actor = GetWorld()->SpawnActor<AActor>(Params);
        TargetFlagstick = NewObject<UOpenGolfFlagstickComponent>(Actor, TEXT("TargetFlagstick"));
        TargetFlagstick->SetMobility(EComponentMobility::Movable);
        Actor->SetRootComponent(TargetFlagstick);
        TargetCup = NewObject<UOpenGolfCupComponent>(Actor, TEXT("TargetCup"));
        TargetFlagstick->SetWorldLocation(Surface.Position);
        Actor->RegisterAllComponents();
        // The new flag takes the wind the other already flies in.
        bFlagWindApplied = false;
    }
    TargetCup->PlaceOnSurface(Surface, TargetFlagstick);
    SyncWindToScene();
}

void AUOpenGolfRange::ClearTarget()
{
    if (!TargetCup)
    {
        Cup->PlaceOnSurface(OriginalCup, Flagstick);
        return;
    }
    AActor* Actor = TargetCup->GetOwner();
    TargetCup = nullptr;
    TargetFlagstick = nullptr;
    Actor->Destroy();
}

void AUOpenGolfRange::UpdatePinLift(const FVector& BallLocation, float DeltaSeconds)
{
    for (UOpenGolfCupComponent* Each : {Cup.Get(), TargetCup.Get()})
        if (Each)
            Each->UpdatePinLift(BallLocation, DeltaSeconds);
}

void AUOpenGolfRange::SetCourseHole(FVector TeeLocation, FVector CupLocation, const TArray<FVector>& Routing)
{
    if (TargetCup)
        ClearTarget();
    CourseRouting = Routing;
    CourseTee = TeeLocation;
    FVector Ground, Normal = FVector::UpVector;
    if (IsValid(Terrain) && Terrain->GroundAt(CupLocation, Ground, Normal, AUOpenGolfBall::ContactChannel))
        CupLocation = Ground;
    OriginalCup = {CupLocation, Normal};
    Cup->PlaceOnSurface(OriginalCup, Flagstick);
    // Each hole's fairway is mown along its own tee-to-cup line.
    ApplyTurfMowing();
    InvalidateHoleMap();
    // Turf placed while playing readies the hole's squares first.
    if (UOpenGolfTurfStreamerSubsystem* Turf = GetWorld() ? GetWorld()->GetSubsystem<UOpenGolfTurfStreamerSubsystem>() : nullptr)
    {
        TArray<FVector> Path = {TeeLocation};
        Path.Append(Routing);
        Path.Add(GetCupLocation());
        Turf->SetHolePath(Path);
    }
}

FVector AUOpenGolfRange::GetTeeLocation() const
{
    const FVector Origin = CourseTee.Get(GetActorLocation());
    if (!IsValid(Terrain))
        return Origin;
    // The player controller asks every frame and the ground is fixed during Play; editing can rebuild it.
    const bool bCache = GetWorld() && GetWorld()->IsGameWorld();
    if (bCache && CachedTee.IsSet() && CachedTeeOrigin.Equals(Origin) && CachedTeeTerrain.Get() == Terrain)
        return CachedTee.GetValue();
    FVector Ground, Normal;
    if (!Terrain->GroundAt(Origin, Ground, Normal, AUOpenGolfBall::ContactChannel))
        return Origin;
    if (bCache)
    {
        CachedTee = Ground;
        CachedTeeOrigin = Origin;
        CachedTeeTerrain = Terrain;
    }
    return Ground;
}

void AUOpenGolfRange::AlignLayoutToTerrain()
{
    if (!IsValid(Terrain))
        return;
    InvalidateHoleMap();
    for (const auto& Actor : LayoutActors)
    {
        if (!IsValid(Actor))
            continue;
        TArray<USceneComponent*> Components;
        Actor->GetComponents(Components);
        for (auto* Component : Components)
        {
            FVector Ground, Normal;
            if (Component == Flagstick && Terrain->GroundAt(Component->GetComponentLocation(), Ground, Normal, AUOpenGolfBall::ContactChannel))
            {
                Component->Modify();
                Component->SetWorldLocation(Ground);
            }
        }
    }
}

void AUOpenGolfRange::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    ApplyTurfMowing();
    ApplyWindSettings();
    if (!LayoutActors.IsEmpty())
        RefreshPresentation();
}

void AUOpenGolfRange::PostRegisterAllComponents()
{
    Super::PostRegisterAllComponents();
    if (GetWorld() && GetWorld()->WorldType == EWorldType::Editor)
        ApplyTurfMowing();
}

void AUOpenGolfRange::ApplyTurfMowing()
{
    UWorld* World = GetWorld();
    if (TurfMowing && World && IsValid(Flagstick))
    {
        const FVector LineEnd = IsPracticeRange() ? GetTargetLineEnd() : Flagstick->GetComponentLocation();
        const FVector Direction = (LineEnd - CourseTee.Get(GetActorLocation())).GetSafeNormal2D();
        float CollarWidthM = 0;
        if (IsValid(Terrain))
            for (const UOpenGolfVegetationPreset* Preset : Terrain->CourseGrassPresets)
                if (Preset && Preset->Surface == EOpenFairwaySurface::Rough && !Preset->bFillVisualFairwayCollar)
                    CollarWidthM = FMath::Max(CollarWidthM, Preset->VisualFairwayCollarWidthM);
        World->GetParameterCollectionInstance(TurfMowing)->SetVectorParameterValue(
            TEXT("MowingDirection"), FLinearColor(Direction.X, Direction.Y, CollarWidthM, 0));
    }
}

void AUOpenGolfRange::RefreshPresentation()
{
    if (!IsValid(PostProcess))
        return;
    bGrassEnabled = false;
    bTerrainGrassApplied = false;
    // A fast follow camera smears the ground with motion blur; the fixed exposure keeps
    // the sunlit grass from washing out.
    FPostProcessSettings& View = PostProcess->Settings;
    View.bOverride_MotionBlurAmount = true;
    View.MotionBlurAmount = 0.0f;
    View.bOverride_AutoExposureBias = true;
    View.AutoExposureBias = ExposureBiasEV;
    UpdateGrass();
    TArray<USkyLightComponent*> Lights;
    GetLayoutComponents(Lights);
    for (auto* Light : Lights)
        Light->RecaptureSky();
    bFlagWindApplied = false;
    SyncWindToScene();
}

void AUOpenGolfRange::ApplyWindSettings()
{
    UWorld* World = GetWorld();
    if (!World)
        return;

    if (World->IsGameWorld() && HasActorBegunPlay())
    {
        const float Mph = CVarWindMph.GetValueOnGameThread();
        const float FromDeg = CVarWindFromDeg.GetValueOnGameThread();
        if (Mph != AppliedWindVarMph || FromDeg != AppliedWindVarFromDeg)
        {
            WindSpeedMph = Mph;
            WindFromDeg = FromDeg;
            AppliedWindVarMph = Mph;
            AppliedWindVarFromDeg = FromDeg;
        }
    }
    WindSpeedMph = FMath::IsFinite(WindSpeedMph) ? FMath::Max(0.0f, WindSpeedMph) : 0.0f;
    WindFromDeg = FMath::IsFinite(WindFromDeg) ? FRotator::ClampAxis(WindFromDeg) : 0.0f;
    const AUOpenGolfGameMode* Mode = World->GetAuthGameMode<AUOpenGolfGameMode>();
    // A course round keeps the wind picked in its setup, whatever the console, Details or the HUD set.
    float RoundMph = 0.0f;
    float RoundFromDeg = 0.0f;
    if (Mode && Mode->GetRoundWind(RoundMph, RoundFromDeg))
    {
        WindSpeedMph = RoundMph;
        WindFromDeg = RoundFromDeg;
    }
    AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Ball)
        return;
    if (AppliedWindBall.Get() == Ball && WindSpeedMph == AppliedRangeWindMph && WindFromDeg == AppliedRangeWindFromDeg)
        return;
    Ball->WindSpeedMph = WindSpeedMph;
    Ball->WindFromDeg = WindFromDeg;
    AppliedRangeWindMph = WindSpeedMph;
    AppliedRangeWindFromDeg = WindFromDeg;
    AppliedWindBall = Ball;
}

void AUOpenGolfRange::SetWind(float SpeedMph, float FromDeg)
{
    WindSpeedMph = SpeedMph;
    WindFromDeg = FromDeg;
    ApplyWindSettings();
    SyncWindToScene();
}

void AUOpenGolfRange::ApplyGreenConsoleVariable()
{
    // Only a change applies, so the default never overwrites a stimp set on the ball another way.
    const float StimpFeet = CVarGreenStimp.GetValueOnGameThread();
    if (StimpFeet == AppliedGreenStimpVar)
        return;
    const AUOpenGolfGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
    AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Ball)
        return;
    Ball->GreenStimpFeet = OpenFairway::GreenSpeed::Clamp(StimpFeet);
    AppliedGreenStimpVar = StimpFeet;
}

void AUOpenGolfRange::SyncWindToScene()
{
    UWorld* World = GetWorld();
    if (!World)
        return;
    OpenFairway::FAirConditions PreviewAir;
    PreviewAir.WindSpeedMph = WindSpeedMph;
    PreviewAir.WindFromDeg = WindFromDeg;
    const FVector3f PreviewWind = PreviewAir.WindVelocity();
    const AUOpenGolfGameMode* Mode = World->GetAuthGameMode<AUOpenGolfGameMode>();
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    // The ball's wind and height profile, which a moving shot keeps from its launch; before there is a ball,
    // the saved wind. The flag and vegetation then meet the wind the ball flies through.
    const FVector Wind = Ball ? Ball->GetWindVelocityMps() : FVector(PreviewWind.X, PreviewWind.Z, PreviewWind.Y);
    const float AirDensity = Ball ? Ball->GetAirDensityKgM3() : PreviewAir.Density();
    const float ReferenceHeightM = Ball ? Ball->GetWindReferenceHeightM() : PreviewAir.WindReferenceHeightM;
    const float RoughnessM = Ball ? Ball->GetWindRoughnessM() : PreviewAir.WindRoughnessM;
    // Vegetation animates in any Realtime viewport, so outside Play it sees wind only while previewing.
    if (UOpenGolfWindSubsystem* WorldWind = World->GetSubsystem<UOpenGolfWindSubsystem>())
        WorldWind->SetWind(World->IsGameWorld() || bPreviewWindInEditor ? Wind : FVector::ZeroVector, AirDensity, ReferenceHeightM, RoughnessM);

    if (!IsValid(Flagstick))
        return;
    Flagstick->bTickInEditor = World->WorldType == EWorldType::Editor && bPreviewWindInEditor;
    // The flag meets the wind at its own height, below the 10 m reading the controls author.
    constexpr float FlagHeightM = UOpenGolfFlagstickComponent::FlagCentreHeightCm / 100.0f;
    const FVector FlagWind = Wind * OpenFairway::WindProfile::Factor(FlagHeightM, ReferenceHeightM, RoughnessM);
    if (bFlagWindApplied && FlagWind.Equals(AppliedWindMps, 0.01) && FMath::IsNearlyEqual(AirDensity, AppliedAirDensityKgM3, 0.001f))
        return;
    Flagstick->SetWind(FlagWind, AirDensity);
    if (TargetFlagstick)
        TargetFlagstick->SetWind(FlagWind, AirDensity);
    bFlagWindApplied = true;
    AppliedWindMps = FlagWind;
    AppliedAirDensityKgM3 = AirDensity;
}

void AUOpenGolfRange::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (GetWorld() && !GetWorld()->IsGameWorld())
    {
        ApplyWindSettings();
        SyncWindToScene();
        return;
    }
    UpdateGrass();
    // After the grass switch, so the picture shows the vegetation as it is drawn.
    UpdateHoleMap();
    ApplyWindSettings();
    ApplyGreenConsoleVariable();
    SyncWindToScene();
}

int32 AUOpenGolfRange::GetGrassInstanceCount() const
{
    int32 Count = 0;
    if (!IsValid(Terrain))
        return Count;
    for (AActor* Actor : Terrain->GeneratedActors)
    {
        if (!IsValid(Actor) || !Actor->ActorHasTag(AOpenGolfTerrainArea::VegetationTag))
            continue;
        TArray<UInstancedStaticMeshComponent*> Components;
        Actor->GetComponents(Components);
        for (auto* Component : Components)
            if (Component->IsVisible())
                Count += Component->GetInstanceCount();
    }
    return Count;
}

void AUOpenGolfRange::UpdateGrass()
{
    if (!IsValid(Terrain))
        return;
    const bool bWanted = CVarGrass3D.GetValueOnGameThread() != 0;
    // Applying touches every vegetation component, so it runs again only when the switch changes.
    if (bTerrainGrassApplied && bWanted == bGrassEnabled)
        return;
    for (const auto& Actor : Terrain->GeneratedActors)
    {
        if (!IsValid(Actor) || !Actor->ActorHasTag(AOpenGolfTerrainArea::VegetationTag))
            continue;
        TArray<UInstancedStaticMeshComponent*> Instances;
        Actor->GetComponents(Instances);
        for (auto* Component : Instances)
            Component->SetVisibility(bWanted);
    }
    if (bGrassEnabled != bWanted)
        InvalidateHoleMap();
    bGrassEnabled = bWanted;
    bTerrainGrassApplied = true;
}
