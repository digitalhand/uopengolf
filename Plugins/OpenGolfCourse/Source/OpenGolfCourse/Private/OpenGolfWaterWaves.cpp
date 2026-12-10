// SPDX-License-Identifier: MIT
#include "OpenGolfWaterWaves.h"
#include "OpenGolfWaterBody.h"
#include "OpenGolfWindSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GerstnerWaterWaves.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "WaterBodyComponent.h"
#include "WaterBodyLakeActor.h"

namespace OpenGolfWaterWavesDetail
{
    constexpr double Gravity = 9.81;
    /** Waves on a pond: a few trains around the peak, spread either side of the wind. */
    constexpr int32 WaveTrains = 8;
    constexpr float SpreadDeg = 40.0f;
    constexpr float Steepness = 0.25f;
}

FOpenGolfPondWaves FOpenGolfPondWaves::ForWind(const FVector2D& WindMps, double FetchCm)
{
    using namespace OpenGolfWaterWavesDetail;
    FOpenGolfPondWaves Waves;
    const double U = WindMps.Size();
    if (U < CalmMps || !FMath::IsFinite(U))
        return Waves;
    Waves.bCalm = false;
    Waves.RippleScale = FMath::Clamp((U - CalmMps) / (FullRippleMps - CalmMps), 0.0, 1.0);
    Waves.DirectionDeg = FMath::RadiansToDegrees(FMath::Atan2(WindMps.Y, WindMps.X));
    const double FetchM = FMath::Max(FetchCm / 100.0, 1.0);
    const double Dimensionless = Gravity * FetchM / (U * U);
    Waves.HeightCm = 100.0 * 0.0016 * U * U / Gravity * FMath::Sqrt(Dimensionless);
    const double PeakHz = 3.5 * Gravity / U * FMath::Pow(Dimensionless, -0.33);
    Waves.WavelengthCm = 100.0 * Gravity / (2.0 * UE_DOUBLE_PI * PeakHz * PeakHz);
    return Waves;
}

const TArray<FName>& UOpenGolfWaterWaves::RippleParameters()
{
    static const TArray<FName> Names = {TEXT("Default Near Normal Strength"), TEXT("Default Distant Normal Strength"),
        TEXT("Default Distant Normal StrengthB")};
    return Names;
}

void UOpenGolfWaterWaves::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    if (UOpenGolfWindSubsystem* Wind = Collection.InitializeDependency<UOpenGolfWindSubsystem>())
        WindChanged = Wind->OnWindChanged.AddUObject(this, &UOpenGolfWaterWaves::Apply);
}

void UOpenGolfWaterWaves::Deinitialize()
{
    if (UOpenGolfWindSubsystem* Wind = GetWorld() ? GetWorld()->GetSubsystem<UOpenGolfWindSubsystem>() : nullptr)
        Wind->OnWindChanged.Remove(WindChanged);
    Super::Deinitialize();
}

bool UOpenGolfWaterWaves::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::Editor;
}

void UOpenGolfWaterWaves::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    Apply();
}

void UOpenGolfWaterWaves::Apply()
{
    UWorld* World = GetWorld();
    if (!World)
        return;
    const UOpenGolfWindSubsystem* Wind = World->GetSubsystem<UOpenGolfWindSubsystem>();
    const FVector2D WindMps = Wind ? FVector2D(Wind->GetWindMps()) : FVector2D::ZeroVector;
    for (TActorIterator<AOpenGolfWaterBody> It(World); It; ++It)
        for (AWaterBodyLake* Lake : It->GetLakes())
            if (IsValid(Lake))
                ApplyTo(*Lake, WindMps);
}

void UOpenGolfWaterWaves::PreviewWind(AOpenGolfWaterBody* Body, FVector2D WindMps)
{
    if (Body)
        for (AWaterBodyLake* Lake : Body->GetLakes())
            if (IsValid(Lake))
                ApplyTo(*Lake, WindMps);
}

void UOpenGolfWaterWaves::ApplyTo(AWaterBodyLake& Lake, const FVector2D& WindMps)
{
    using namespace OpenGolfWaterWavesDetail;
    UWaterBodyComponent* Body = Lake.GetWaterBodyComponent();
    if (!Body)
        return;
    // The fetch: how far the wind runs over this water.
    const FBox Bounds = Body->Bounds.GetBox();
    const FOpenGolfPondWaves Sea = FOpenGolfPondWaves::ForWind(WindMps, FVector2D(Bounds.GetSize()).Size());

    // Surface ripple: the material's own, scaled by the wind; nearly a mirror in a calm.
    if (UMaterialInstanceDynamic* Look = Body->GetWaterMaterialInstance())
    {
        const UMaterialInterface* Base = Look->Parent;
        for (const FName& Name : RippleParameters())
        {
            float Full = 0.0f;
            if (Base && Base->GetScalarParameterValue(FHashedMaterialParameterInfo(Name), Full))
                Look->SetScalarParameterValue(Name, Full * static_cast<float>(FMath::Max(Sea.RippleScale, 0.02)));
        }
    }

    if (Sea.bCalm)
    {
        if (Lake.GetWaterWaves())
            Lake.SetWaterWaves(nullptr);
        return;
    }
    // The lake's own waves, kept with it (an editor world saves them; play sets them again for its wind).
    UGerstnerWaterWaves* Waves = Cast<UGerstnerWaterWaves>(Lake.GetWaterWaves());
    if (!Waves || Waves->GetOuter() != &Lake)
    {
        Waves = NewObject<UGerstnerWaterWaves>(&Lake, NAME_None, RF_Transactional);
        Waves->GerstnerWaveGenerator = NewObject<UGerstnerWaterWaveGeneratorSimple>(Waves, NAME_None, RF_Transactional);
    }
    auto* Generator = Cast<UGerstnerWaterWaveGeneratorSimple>(Waves->GerstnerWaveGenerator);
    if (!Generator)
        Waves->GerstnerWaveGenerator = Generator = NewObject<UGerstnerWaterWaveGeneratorSimple>(Waves, NAME_None, RF_Transactional);
    // Wave trains around the peak; their amplitudes add to about half the significant height.
    const float Peak = static_cast<float>(Sea.WavelengthCm);
    const float Biggest = static_cast<float>(Sea.HeightCm / 2.0 / (WaveTrains / 3.0));
    Generator->NumWaves = WaveTrains;
    Generator->Seed = 7;
    Generator->MinWavelength = 0.5f * Peak;
    Generator->MaxWavelength = 1.6f * Peak;
    Generator->MinAmplitude = FMath::Max(0.15f * Biggest, 0.0001f);
    Generator->MaxAmplitude = FMath::Max(Biggest, 0.0001f);
    Generator->WindAngleDeg = static_cast<float>(FRotator::NormalizeAxis(Sea.DirectionDeg));
    Generator->DirectionAngularSpreadDeg = SpreadDeg;
    Generator->SmallWaveSteepness = Steepness;
    Generator->LargeWaveSteepness = Steepness * 0.6f;
    Waves->RecomputeWaves(false);
    Lake.SetWaterWaves(Waves);
}
