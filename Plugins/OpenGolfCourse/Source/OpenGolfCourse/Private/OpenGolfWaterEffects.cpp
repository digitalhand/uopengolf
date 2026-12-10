// SPDX-License-Identifier: MIT
#include "OpenGolfWaterEffects.h"
#include "OpenFairwayWater.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

OpenGolfSplash::FShape OpenGolfSplash::ShapeFor(float SpeedMps, bool bSkipped)
{
    const double Speed = FMath::Max(static_cast<double>(SpeedMps), 0.1);
    FShape Shape;
    Shape.RingScale = FMath::Clamp(0.35f + SpeedMps / 40.0f, 0.35f, 1.0f) * (bSkipped ? 0.6f : 1.0f);
    if (bSkipped)
    {
        // A spray thrown on ahead, low and fanned about the ball's path.
        Shape.SprayCount = FMath::Clamp(static_cast<int32>(6 + Speed / 4), 6, 18);
        Shape.SpraySpeedCmS = static_cast<float>(60.0 * FMath::Pow(Speed, 0.7));
        return Shape;
    }
    // The crown around the hole the ball opens, then the jet that rises as it closes.
    Shape.CrownCount = FMath::Clamp(static_cast<int32>(14 + Speed * 0.8), 14, 48);
    Shape.CrownSpeedCmS = static_cast<float>(25.0 * FMath::Pow(Speed, 0.75) + 60.0);
    Shape.JetCount = FMath::Clamp(static_cast<int32>(4 + Speed * 0.2), 4, 12);
    Shape.JetSpeedCmS = static_cast<float>(100.0 + 8.0 * Speed);
    return Shape;
}

namespace
{
    /** Height (cm) at T s of a drop leaving the surface upward at Vz cm/s, under gravity and linear air drag. */
    double HeightAt(double Vz, double T)
    {
        using namespace OpenGolfSplash;
        const double K = DropDragPerS, G = GravityCmS2;
        return (Vz + G / K) * (1.0 - FMath::Exp(-K * T)) / K - G * T / K;
    }
}

double OpenGolfSplash::RiseCm(double SpeedCmS, double ElevationDeg)
{
    const double Vz = SpeedCmS * FMath::Sin(FMath::DegreesToRadians(ElevationDeg));
    if (Vz <= 0.0)
        return 0.0;
    const double Apex = FMath::Loge(1.0 + DropDragPerS * Vz / GravityCmS2) / DropDragPerS;
    return HeightAt(Vz, Apex);
}

double OpenGolfSplash::FlightS(double SpeedCmS, double ElevationDeg)
{
    const double Vz = SpeedCmS * FMath::Sin(FMath::DegreesToRadians(ElevationDeg));
    if (Vz <= 0.0)
        return 0.0;
    const double Apex = FMath::Loge(1.0 + DropDragPerS * Vz / GravityCmS2) / DropDragPerS;
    // Falling takes a little longer than rising against drag: search between the apex and four times it.
    double Up = Apex, Down = 4.0 * Apex;
    for (int32 Step = 0; Step < 50; ++Step)
    {
        const double Mid = 0.5 * (Up + Down);
        (HeightAt(Vz, Mid) > 0.0 ? Up : Down) = Mid;
    }
    return Down;
}

bool UOpenGolfWaterEffects::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UOpenGolfWaterEffects::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    SplashSystem = LoadObject<UNiagaraSystem>(nullptr, SplashSystemPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
    if (!SplashSystem)
        UE_LOG(LogTemp, Warning, TEXT("%s is missing: water entries will not splash. Build it with course_water.splash()."), SplashSystemPath);
    if (auto* Water = Collection.InitializeDependency<UOpenFairwayWaterSubsystem>())
        EntryHandle = Water->OnWaterEntered.AddUObject(this, &UOpenGolfWaterEffects::HandleEntry);
}

void UOpenGolfWaterEffects::Deinitialize()
{
    if (UOpenFairwayWaterSubsystem* Water = GetWorld() ? GetWorld()->GetSubsystem<UOpenFairwayWaterSubsystem>() : nullptr)
        Water->OnWaterEntered.Remove(EntryHandle);
    Super::Deinitialize();
}

void UOpenGolfWaterEffects::HandleEntry(const FOpenFairwayWaterEntry& Entry)
{
    UWorld* World = GetWorld();
    const float Speed = static_cast<float>(Entry.VelocityMps.Size());
    // A ball rolling gently over the edge slips in without a splash.
    if (!World || !SplashSystem || Speed < 1.5f)
        return;
    const OpenGolfSplash::FShape Shape = OpenGolfSplash::ShapeFor(Speed, Entry.bSkipped);
    // At the surface, under the ball's lowest point.
    const FVector At(Entry.Location.X, Entry.Location.Y, Entry.LevelCm);
    FVector Direction = FVector(Entry.VelocityMps.X, Entry.VelocityMps.Y, 0.0).GetSafeNormal();
    if (Direction.IsNearlyZero())
        Direction = FVector::ForwardVector;
    UNiagaraComponent* Splash = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SplashSystem, At, FRotator::ZeroRotator, FVector::OneVector,
        true, false, ENCPoolMethod::AutoRelease);
    if (!Splash)
        return;
    Splash->SetVariableFloat(TEXT("User.CrownCount"), static_cast<float>(Shape.CrownCount));
    Splash->SetVariableFloat(TEXT("User.CrownSpeed"), Shape.CrownSpeedCmS);
    Splash->SetVariableFloat(TEXT("User.JetCount"), static_cast<float>(Shape.JetCount));
    Splash->SetVariableFloat(TEXT("User.JetSpeed"), Shape.JetSpeedCmS);
    Splash->SetVariableFloat(TEXT("User.SprayCount"), static_cast<float>(Shape.SprayCount));
    Splash->SetVariableFloat(TEXT("User.SpraySpeed"), Shape.SpraySpeedCmS);
    Splash->SetVariableFloat(TEXT("User.RingScale"), Shape.RingScale);
    Splash->SetVariableVec3(TEXT("User.Direction"), Direction);
    Splash->Activate(true);
    LastSplash = Splash;
    ++Splashes;
}
