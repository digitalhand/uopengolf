// SPDX-License-Identifier: MIT
#include "OpenGolfWaterEffects.h"
#include "OpenFairwayWater.h"
#include "OpenGolfSharedAssets.h"
#include "OpenGolfWaterLog.h"
#include "OpenGolfWindSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "WaterBodyActor.h"

namespace
{
    /** Height (cm) at T s of a drop leaving the surface upward at Vz cm/s, under gravity and linear air drag. */
    double HeightAt(double Vz, double T)
    {
        using namespace OpenGolfSplash;
        const double K = DropDragPerS, G = GravityCmS2;
        return (Vz + G / K) * (1.0 - FMath::Exp(-K * T)) / K - G * T / K;
    }

    /** The hole a ball opens in the water (radius, cm): a few ball radii, wider the faster it comes in. */
    double CavityRadiusCm(double SpeedMps)
    {
        return OpenGolfSplash::BallRadiusCm * (1.5 + 0.55 * FMath::Sqrt(FMath::Max(SpeedMps, 0.0)));
    }
}

OpenGolfSplash::FShape OpenGolfSplash::ShapeFor(float SpeedMps, bool bSkipped, float AngleDeg)
{
    const double Speed = FMath::Max(static_cast<double>(SpeedMps), 0.1);
    FShape Shape;
    if (bSkipped)
    {
        // A spray thrown on ahead, low and fanned about the ball's path, and a little froth where it touched.
        Shape.SprayCount = FMath::Clamp(static_cast<int32>(6 + Speed / 4), 6, 18);
        Shape.SpraySpeedCmS = static_cast<float>(60.0 * FMath::Pow(Speed, 0.7));
        Shape.FoamCm = static_cast<float>(2.0 * CavityRadiusCm(Speed));
        return Shape;
    }
    // The crown around the hole the ball opens, then the jet that rises as it closes.
    Shape.CrownCount = FMath::Clamp(static_cast<int32>(14 + Speed * 0.8), 14, 48);
    Shape.CrownSpeedCmS = static_cast<float>(25.0 * FMath::Pow(Speed, 0.75) + 60.0);
    // A ball coming in flatter carries the hole downrange, and the crown leans that way.
    const double Angle = FMath::DegreesToRadians(FMath::Clamp(static_cast<double>(AngleDeg), 0.0, 90.0));
    Shape.Lean = static_cast<float>(0.1 + 0.3 * FMath::Cos(Angle));
    // Fine drops shed from the crown's rim, faster than its big drops: many, small and pale.
    Shape.FineSprayCount = 4 * Shape.CrownCount;
    Shape.FineSpraySpeedCmS = 1.15f * Shape.CrownSpeedCmS;
    Shape.JetCount = FMath::Clamp(static_cast<int32>(6 + Speed * 0.3), 6, 18);
    Shape.JetSpeedCmS = static_cast<float>(100.0 + 8.0 * Speed);
    Shape.MistCount = Speed > 18.0 ? FMath::Clamp(static_cast<int32>((Speed - 18.0) / 2.5) + 1, 1, 10) : 0;
    // The air dragged down with the ball comes up across about twice the hole's width.
    Shape.FoamCm = static_cast<float>(4.4 * CavityRadiusCm(Speed));
    return Shape;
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

double OpenGolfSplash::RangeCm(double SpeedCmS, double ElevationDeg)
{
    const double Vx = SpeedCmS * FMath::Cos(FMath::DegreesToRadians(ElevationDeg));
    const double T = FlightS(SpeedCmS, ElevationDeg);
    return Vx / DropDragPerS * (1.0 - FMath::Exp(-DropDragPerS * T));
}

OpenGolfSplash::FRipple OpenGolfSplash::RippleFor(float SpeedMps, bool bSkipped, float AngleDeg)
{
    return RippleFor(SpeedMps, bSkipped, AngleDeg, ShapeFor(SpeedMps, false, AngleDeg));
}

OpenGolfSplash::FRipple OpenGolfSplash::RippleFor(float SpeedMps, bool bSkipped, float AngleDeg, const FShape& Plunge)
{
    const double Speed = FMath::Max(static_cast<double>(SpeedMps), 0.0);
    FRipple Ripple;
    Ripple.RadiusCm = static_cast<float>(CavityRadiusCm(Speed));
    // Calibrated on the pond by eye: a 12 m/s chip pushes at 2, a full shot at about 4.
    Ripple.Strength = static_cast<float>(FMath::Clamp(2.0 * FMath::Pow(FMath::Max(Speed, 0.5) / 12.0, 0.6), 0.3, 4.5));
    if (Speed < SplashMinMps)
        return Ripple;
    if (bSkipped)
    {
        // A lighter touch, skidding along the surface for a hand's length before it lifts off.
        Ripple.Strength *= 0.5f;
        Ripple.RadiusCm *= 0.8f;
        Ripple.TrailCm = static_cast<float>(FMath::Clamp(0.6 * Speed, 6.0, 30.0));
        Ripple.TrailStrength = 0.6f * Ripple.Strength;
        return Ripple;
    }
    // An oblique ball carries the hole downrange, by about the hole's width at 45 degrees.
    const double Angle = FMath::DegreesToRadians(FMath::Clamp(static_cast<double>(AngleDeg), 5.0, 90.0));
    const double Trail = 0.8 * Ripple.RadiusCm * FMath::Min(FMath::Cos(Angle) / FMath::Sin(Angle), 1.5);
    if (Trail >= 2.0)
    {
        Ripple.TrailCm = static_cast<float>(Trail);
        Ripple.TrailStrength = 0.4f * Ripple.Strength;
    }
    // The drops land as FXS_WaterSplash flies them: the slowest, lowest crown drops first, the jet's last; within the
    // reach of the fastest, lowest crown drops.
    Ripple.DropStartS = static_cast<float>(FlightS(0.6 * Plunge.CrownSpeedCmS, 55.0));
    const double LastDown = FMath::Max(FlightS(Plunge.CrownSpeedCmS, 80.0), 0.12 + FlightS(Plunge.JetSpeedCmS, 90.0));
    Ripple.DropLifeS = static_cast<float>(FMath::Max(LastDown - Ripple.DropStartS, 0.1));
    Ripple.DropRadiusCm = static_cast<float>(RangeCm(Plunge.CrownSpeedCmS, 55.0) + Ripple.RadiusCm);
    const double AreaM2 = UE_DOUBLE_PI * FMath::Square(Ripple.DropRadiusCm / 100.0);
    Ripple.DropsPerM2 = static_cast<float>(FMath::Clamp((Plunge.CrownCount + Plunge.JetCount) / AreaM2, 5.0, 80.0));
    Ripple.DropStrength = static_cast<float>(FMath::Min(0.3 + 0.004 * Speed, 0.5));
    return Ripple;
}

namespace
{
    using OpenGolfRippleSim::EDrop;
    using OpenGolfRippleSim::EImpulse;
    using OpenGolfRippleSim::ESetting;

    /** A name lower-cased without spaces: the plugin's fields have spaces in the editor and none in a packaged game. */
    FString Loose(const FString& Name)
    {
        FString Out;
        Out.Reserve(Name.Len());
        for (const TCHAR Char : Name)
            if (!FChar::IsWhitespace(Char))
                Out.AppendChar(FChar::ToLower(Char));
        return Out;
    }

    enum class EKind : uint8 { Number, Flag, Vector, Struct };

    bool Fits(const FProperty* Field, EKind Kind)
    {
        switch (Kind)
        {
        case EKind::Number: return CastField<FNumericProperty>(Field) != nullptr;
        case EKind::Flag: return CastField<FBoolProperty>(Field) != nullptr;
        case EKind::Vector:
            if (const FStructProperty* Struct = CastField<FStructProperty>(Field))
                return Struct->Struct == TBaseStructure<FVector>::Get();
            return false;
        case EKind::Struct: return CastField<FStructProperty>(Field) != nullptr;
        }
        return false;
    }

    /** Looks up each of Names on Struct into Out, noting under Owner each that is missing or not of its Kind. */
    template <int32 N>
    void BindFields(const UStruct* Struct, const TCHAR* const (&Names)[N], const EKind (&Kinds)[N], FProperty* (&Out)[N], const FString& Owner,
        TArray<FString>& Missing)
    {
        for (int32 Index = 0; Index < N; ++Index)
        {
            FProperty* Field = OpenGolfRippleSim::FindField(Struct, Names[Index]);
            Out[Index] = Fits(Field, Kinds[Index]) ? Field : nullptr;
            if (!Out[Index])
                Missing.Add(FString::Printf(TEXT("%s.%s"), *Owner, Names[Index]));
        }
    }

    void SetNumber(const FProperty* Field, void* Container, double Value)
    {
        const FNumericProperty* Number = CastFieldChecked<FNumericProperty>(Field);
        void* At = Number->ContainerPtrToValuePtr<void>(Container);
        if (Number->IsFloatingPoint())
            Number->SetFloatingPointPropertyValue(At, Value);
        else
            Number->SetIntPropertyValue(At, static_cast<int64>(FMath::RoundToDouble(Value)));
    }

    void SetBool(const FProperty* Field, void* Container, bool bValue)
    {
        CastFieldChecked<FBoolProperty>(Field)->SetPropertyValue_InContainer(Container, bValue);
    }

    FVector& VectorIn(const FProperty* Field, void* Container)
    {
        return *Field->ContainerPtrToValuePtr<FVector>(Container);
    }

    /** One push on the ripple simulation through its Blueprint function; with Drops, the drops' splashes after it. */
    void ApplyImpulse(AActor& Sim, const OpenGolfRippleSim::FBinding& Bound, const FVector& At, float RadiusCm, float Strength,
        const OpenGolfSplash::FRipple* Drops)
    {
        UFunction* Function = Bound.Impulse;
        uint8* Buffer = static_cast<uint8*>(FMemory_Alloca_Aligned(Function->ParmsSize, Function->GetMinAlignment()));
        FMemory::Memzero(Buffer, Function->ParmsSize);
        for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
            It->InitializeValue_InContainer(Buffer);
        void* Settings = Bound.Param->ContainerPtrToValuePtr<void>(Buffer);
        VectorIn(Bound[EImpulse::WorldPosition], Settings) = At;
        SetNumber(Bound[EImpulse::ForceRadius], Settings, RadiusCm);
        SetNumber(Bound[EImpulse::ForceStrength], Settings, Strength);
        SetNumber(Bound[EImpulse::Lifetime], Settings, OpenGolfRippleSim::ImpulseLifeS);
        SetNumber(Bound[EImpulse::StrengthOverLifePower], Settings, 0.0);
        void* Splashes = Bound[EImpulse::TimedWaterDropSplashes]->ContainerPtrToValuePtr<void>(Settings);
        SetBool(Bound[EDrop::EnableWaterDropsEffect], Splashes, Drops != nullptr);
        if (Drops)
        {
            SetNumber(Bound[EDrop::EffectRadius], Splashes, Drops->DropRadiusCm);
            SetNumber(Bound[EDrop::Strength], Splashes, Drops->DropStrength);
            SetNumber(Bound[EDrop::WaterDropsPerSquareMeter], Splashes, Drops->DropsPerM2);
            SetNumber(Bound[EDrop::StartTimeOffset], Splashes, Drops->DropStartS);
            SetNumber(Bound[EDrop::Lifetime], Splashes, Drops->DropLifeS);
            SetNumber(Bound[EDrop::StrengthOverLifePower], Splashes, 1.0);
        }
        Sim.ProcessEvent(Function, Buffer);
        for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
            It->DestroyValue_InContainer(Buffer);
    }
}

int32 OpenGolfRippleSim::IdleFrames(double FrameRate)
{
    return FMath::CeilToInt32(IdleAfterS * FMath::Clamp(FrameRate, 30.0, 240.0));
}

FProperty* OpenGolfRippleSim::FindField(const UStruct* Struct, const TCHAR* Name)
{
    if (!Struct)
        return nullptr;
    const FString Want = Loose(Name);
    for (TFieldIterator<FProperty> It(Struct); It; ++It)
        if (Loose(Struct->GetAuthoredNameForField(*It)) == Want || Loose(It->GetName()) == Want)
            return *It;
    return nullptr;
}

UFunction* OpenGolfRippleSim::FindFunction(const UClass* Class, const TCHAR* Name)
{
    if (!Class)
        return nullptr;
    const FString Want = Loose(Name);
    for (TFieldIterator<UFunction> It(Class); It; ++It)
        if (Loose(It->GetName()) == Want)
            return *It;
    return nullptr;
}

bool OpenGolfRippleSim::Bind(const UClass* SimClass, FBinding& Out, TArray<FString>& Missing)
{
    Out = FBinding();
    Missing.Reset();
    if (!SimClass)
    {
        Missing.Add(ClassPath);
        return false;
    }
    using enum EKind;
    static constexpr EKind SettingKinds[] = {Flag, Flag, Number, Number, Number, Number, Number, Number, Vector};
    static constexpr EKind ImpulseKinds[] = {Vector, Number, Number, Number, Number, Struct};
    static constexpr EKind DropKinds[] = {Flag, Number, Number, Number, Number, Number, Number};
    const FString ClassName = SimClass->GetName();
    BindFields(SimClass, SettingNames, SettingKinds, Out.Settings, ClassName, Missing);

    Out.Impulse = FindFunction(SimClass, ImpulseFunctionName);
    if (Out.Impulse)
        for (TFieldIterator<FProperty> It(Out.Impulse); It && It->HasAnyPropertyFlags(CPF_Parm) && !Out.Param; ++It)
            Out.Param = CastField<FStructProperty>(*It);
    if (!Out.Param)
    {
        Missing.Add(FString::Printf(TEXT("%s.%s(impulse struct)"), *ClassName, ImpulseFunctionName));
        return false;
    }
    BindFields(Out.Param->Struct, ImpulseNames, ImpulseKinds, Out.ImpulseFields, Out.Param->Struct->GetName(), Missing);
    if (const FStructProperty* Timed = CastField<FStructProperty>(Out[EImpulse::TimedWaterDropSplashes]))
        BindFields(Timed->Struct, DropNames, DropKinds, Out.DropFields, Timed->Struct->GetName(), Missing);
    if (UFunction* Clear = FindFunction(SimClass, ClearFunctionName); Clear && Clear->ParmsSize == 0)
        Out.Clear = Clear;
    return Missing.IsEmpty();
}

bool UOpenGolfWaterEffects::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UOpenGolfWaterEffects::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    SplashSystem = UOpenGolfSharedAssets::Get<UNiagaraSystem>(this, FSoftObjectPath(SplashSystemPath));
    if (!SplashSystem)
        UE_LOG(LogOpenGolfWater, Warning, TEXT("%s is missing: water entries will not splash. Build it with course_water.splash()."), SplashSystemPath);
    if (auto* Water = Collection.InitializeDependency<UOpenFairwayWaterSubsystem>())
        EntryHandle = Water->OnWaterEntered.AddUObject(this, &UOpenGolfWaterEffects::HandleEntry);
}

void UOpenGolfWaterEffects::Deinitialize()
{
    if (UOpenFairwayWaterSubsystem* Water = GetWorld() ? GetWorld()->GetSubsystem<UOpenFairwayWaterSubsystem>() : nullptr)
        Water->OnWaterEntered.Remove(EntryHandle);
    Super::Deinitialize();
}

void UOpenGolfWaterEffects::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    // The simulation hands its surface to every water body as it begins play, so it must be there before a ball is.
    if (TActorIterator<AWaterBody>(&World))
        EnsureRippleSim();
}

AActor* UOpenGolfWaterEffects::EnsureRippleSim()
{
    if (RippleSim.IsValid())
        return RippleSim.Get();
    UWorld* World = GetWorld();
    if (!World || bRippleSimUnavailable)
        return nullptr;
    if (!RippleSimClass)
    {
        UClass* Class = UOpenGolfSharedAssets::Get<UClass>(this, FSoftObjectPath(OpenGolfRippleSim::ClassPath));
        if (Class && !Class->IsChildOf<AActor>())
            Class = nullptr;
        TArray<FString> Missing;
        if (!Class)
        {
            UE_LOG(LogOpenGolfWater, Warning, TEXT("%s is missing: water entries will splash without rings."), OpenGolfRippleSim::ClassPath);
        }
        else if (!OpenGolfRippleSim::Bind(Class, RippleBinding, Missing))
        {
            UE_LOG(LogOpenGolfWater, Warning, TEXT("The ripple simulation is missing fields this sets (%s): water entries will splash without rings."),
                *FString::Join(Missing, TEXT(", ")));
        }
        if (!Class || !Missing.IsEmpty())
        {
            bRippleSimUnavailable = true;
            return nullptr;
        }
        RippleSimClass = Class;
    }
    FVector At = FVector::ZeroVector;
    if (TActorIterator<AWaterBody> Body(World); Body)
        At = Body->GetActorLocation();
    FActorSpawnParameters Params;
    Params.bDeferConstruction = true;
    Params.ObjectFlags |= RF_Transient;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* Sim = World->SpawnActor<AActor>(RippleSimClass, FTransform(At), Params);
    if (!Sim)
        return nullptr;
    // Its construction script works out its step and reach from these, so they go in before it runs.
    const OpenGolfRippleSim::FBinding& Bound = RippleBinding;
    SetBool(Bound[ESetting::FollowPlayer], Sim, false);
    SetBool(Bound[ESetting::FixedTimeStep], Sim, true);
    SetNumber(Bound[ESetting::VirtualFPS], Sim, OpenGolfRippleSim::StepsPerS);
    SetNumber(Bound[ESetting::SimulationWorldSize], Sim, OpenGolfRippleSim::WorldSizeCm);
    SetNumber(Bound[ESetting::Resolution], Sim, OpenGolfRippleSim::Resolution);
    SetNumber(Bound[ESetting::TravelSpeed], Sim, OpenGolfRippleSim::TravelSpeed);
    SetNumber(Bound[ESetting::Damping], Sim, OpenGolfRippleSim::Damping);
    SetNumber(Bound[ESetting::FramesUntilSimulationIdle], Sim, OpenGolfRippleSim::IdleFrames(1.0 / FApp::GetDeltaTime()));
    VectorIn(Bound[ESetting::GridCenter], Sim) = At;
    Sim->FinishSpawning(FTransform(At));
    RippleSim = Sim;
    return Sim;
}

bool UOpenGolfWaterEffects::Ripple(const FOpenFairwayWaterEntry& Entry, const FVector& Direction, const OpenGolfSplash::FRipple& Shape)
{
    AActor* Sim = RippleSim.Get();
    if (!Sim)
        return false;
    const OpenGolfRippleSim::FBinding& Bound = RippleBinding;
    const FVector At(Entry.Location.X, Entry.Location.Y, Entry.LevelCm);
    // Bring the simulated square to the entry; far from where it was, the rings left there are cleared rather than
    // wrapped into it.
    FVector& Centre = VectorIn(Bound[ESetting::GridCenter], Sim);
    const double Off = FVector2D::Distance(FVector2D(Centre), FVector2D(At));
    if (Off > OpenGolfRippleSim::RecentreCm)
    {
        Sim->SetActorLocation(At);
        Centre = At;
        if (Off > OpenGolfRippleSim::ClearCm && Bound.Clear)
            Sim->ProcessEvent(Bound.Clear, nullptr);
    }
    // Placed while the level loaded, it could only guess the frame rate play runs at.
    SetNumber(Bound[ESetting::FramesUntilSimulationIdle], Sim, OpenGolfRippleSim::IdleFrames(1.0 / FApp::GetDeltaTime()));
    const bool bDrops = Shape.DropRadiusCm > 0.0f;
    ApplyImpulse(*Sim, Bound, At, Shape.RadiusCm, Shape.Strength, bDrops ? &Shape : nullptr);
    if (Shape.TrailCm > 0.0f)
        ApplyImpulse(*Sim, Bound, At + Direction * Shape.TrailCm, 0.8f * Shape.RadiusCm, Shape.TrailStrength, nullptr);
    ++Ripples;
    return true;
}

void UOpenGolfWaterEffects::HandleEntry(const FOpenFairwayWaterEntry& Entry)
{
    UWorld* World = GetWorld();
    if (!World)
        return;
    const float Speed = static_cast<float>(Entry.VelocityMps.Size());
    FVector Direction = FVector(Entry.VelocityMps.X, Entry.VelocityMps.Y, 0.0).GetSafeNormal();
    if (Direction.IsNearlyZero())
        Direction = FVector::ForwardVector;
    const OpenGolfSplash::FShape Shape = OpenGolfSplash::ShapeFor(Speed, Entry.bSkipped, Entry.AngleDeg);
    // Every entry rings the water, even a ball rolling gently in. A skip's rings use no splash shape; a plunge's drops
    // land as this splash flies them.
    Ripple(Entry, Direction, OpenGolfSplash::RippleFor(Speed, Entry.bSkipped, Entry.AngleDeg, Shape));
    if (!SplashSystem || Speed < OpenGolfSplash::SplashMinMps)
        return;
    // At the surface, under the ball's lowest point.
    const FVector At(Entry.Location.X, Entry.Location.Y, Entry.LevelCm);
    UNiagaraComponent* Splash = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, SplashSystem, At, FRotator::ZeroRotator, FVector::OneVector,
        true, false, ENCPoolMethod::AutoRelease);
    if (!Splash)
        return;
    const UOpenGolfWindSubsystem* Wind = World->GetSubsystem<UOpenGolfWindSubsystem>();
    Splash->SetVariableFloat(TEXT("User.CrownCount"), static_cast<float>(Shape.CrownCount));
    Splash->SetVariableFloat(TEXT("User.CrownSpeed"), Shape.CrownSpeedCmS);
    Splash->SetVariableFloat(TEXT("User.Lean"), Shape.Lean);
    Splash->SetVariableFloat(TEXT("User.FineSprayCount"), static_cast<float>(Shape.FineSprayCount));
    Splash->SetVariableFloat(TEXT("User.FineSpraySpeed"), Shape.FineSpraySpeedCmS);
    Splash->SetVariableFloat(TEXT("User.JetCount"), static_cast<float>(Shape.JetCount));
    Splash->SetVariableFloat(TEXT("User.JetSpeed"), Shape.JetSpeedCmS);
    Splash->SetVariableFloat(TEXT("User.SprayCount"), static_cast<float>(Shape.SprayCount));
    Splash->SetVariableFloat(TEXT("User.SpraySpeed"), Shape.SpraySpeedCmS);
    Splash->SetVariableFloat(TEXT("User.MistCount"), static_cast<float>(Shape.MistCount));
    // The froth is a 100 cm plane at scale 1.
    Splash->SetVariableFloat(TEXT("User.FoamScale"), Shape.FoamCm / 100.0f);
    Splash->SetVariableVec3(TEXT("User.Direction"), Direction);
    Splash->SetVariableVec3(TEXT("User.Wind"), Wind ? Wind->GetWindMps() : FVector::ZeroVector);
    Splash->Activate(true);
    LastSplash = Splash;
    ++Splashes;
}
