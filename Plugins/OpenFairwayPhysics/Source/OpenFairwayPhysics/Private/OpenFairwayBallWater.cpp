// SPDX-License-Identifier: MIT
// The ball actor meeting water (OpenFairwayWater.h): a ball in the air that reaches a registered surface skips off it or
// plunges in, and a plunged ball sinks under OpenFairway::Water until the bed stops it or it has sunk long enough. A ball
// rolling over the edge rolls on into the shallows, slowed by the water on the part of it that is under, and sinks once
// all of it is. Every force follows how deep it is in, and the water's current carries it.
#include "OpenFairwayBallInternal.h"

#include "Engine/World.h"
#include "OpenFairway/Water.h"
#include "OpenFairwayLog.h"

using namespace OpenFairway;
using namespace OpenFairwayBallDetail;

bool AOpenFairwayBall::TryEnterWater(const FVector& Start, const FVector& End, const FVector3f& PreviousVelocity, const FVector3f& PreviousSpin)
{
    UWorld* World = GetWorld();
    UOpenFairwayWaterSubsystem* Water = World ? World->GetSubsystem<UOpenFairwayWaterSubsystem>() : nullptr;
    if (!Water || !Water->HasVolumes())
        return false;
    const TOptional<TPair<float, int32>> Entry = Water->FindEntry(Start, End, GolfPhysics::Radius * CmPerM);
    const FOpenFairwayWaterVolume* Volume = Entry ? Water->Find(Entry->Value) : nullptr;
    if (!Volume)
        return false;
    const float Fraction = Entry->Key;
    if (!bOnGround)
    {
        // The water runs on under its banks: a ball that meets the ground before the water lands on the bank, and the
        // ground sweep that follows plays that contact.
        FHitResult Hit;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(OpenFairwayBallWaterBank), false, this);
        const FVector WetPoint = FMath::Lerp(Start, End, static_cast<double>(Fraction));
        if (World->SweepSingleByChannel(Hit, Start, WetPoint, FQuat::Identity, TraceChannel,
                FCollisionShape::MakeSphere(GolfPhysics::Radius * CmPerM - SafeMarginCm), Params) &&
            Hit.bBlockingHit && !Hit.bStartPenetrating)
            return false;
    }
    WaterParams = Volume->Settings.ToCore();
    WaterHandle = Entry->Value;
    WaterLevelCm = Volume->LevelCm;
    WaterFloorCm = Volume->LevelCm - FMath::Max(Volume->MaxDepthCm, 0.0);
    if (bOnGround)
    {
        // Rolling in over the edge: it rolls on, and UpdateWading slows it and sinks it once it is under.
        bWading = true;
        Result.bEnteredWater = true;
        Result.WaterEntryLocation = FMath::Lerp(Start, End, static_cast<double>(Fraction));
        Result.WaterBody = Volume->Owner;
        FOpenFairwayWaterEntry Event;
        Event.Location = Result.WaterEntryLocation;
        Event.VelocityMps = ToUnreal(Velocity);
        Event.LevelCm = static_cast<float>(Volume->LevelCm);
        Event.Body = Volume->Owner;
        UE_LOG(LogOpenFairway, Log, TEXT("Shot %d rolled into water at %.1f m/s."), Result.ShotNumber, Event.VelocityMps.Size());
        OnBallEnteredWater.Broadcast(Event);
        Water->OnWaterEntered.Broadcast(Event);
        return false;
    }
    SimLocation = FMath::Lerp(Start, End, static_cast<double>(Fraction));
    Velocity = FMath::Lerp(PreviousVelocity, Velocity, Fraction);
    Omega = FMath::Lerp(PreviousSpin, Omega, Fraction);
    // Carry ends where the ball first meets the water, skip or plunge.
    const bool bLanding = !Result.bLanded;
    if (bLanding)
        RecordLanding(CoreUp);

    FOpenFairwayWaterEntry Event;
    Event.Location = SimLocation;
    Event.VelocityMps = ToUnreal(Velocity);
    Event.AngleDeg = Water::EntryAngleDeg(Velocity);
    Event.LevelCm = static_cast<float>(Volume->LevelCm);
    Event.Body = Volume->Owner;
    if (const TOptional<FBallState> Skipped = Water::Skip({CorePosition(), Velocity, Omega}, WaterParams))
    {
        Velocity = Skipped->Velocity;
        Omega = Skipped->Spin;
        // Off the water as off a bounce: the next ground contact is a bounce, never the landing.
        BallState = EOpenFairwayBallState::Rollout;
        bOnGround = false;
        FloorNormal = CoreUp;
        ++Result.WaterSkips;
        Event.bSkipped = true;
        UE_LOG(LogOpenFairway, Log, TEXT("Shot %d skipped off water at %.1f m/s, %.1f deg."), Result.ShotNumber, Event.VelocityMps.Size(), Event.AngleDeg);
    }
    else
    {
        // The path ends at the splash.
        PresentAt(SimLocation);
        AddTracerPoint(true);
        bInWater = true;
        SubmergedS = 0.0f;
        BallState = EOpenFairwayBallState::Rollout;
        bOnGround = false;
        Result.bInWater = true;
        Result.bEnteredWater = true;
        Result.WaterEntryLocation = SimLocation;
        Result.WaterBody = Volume->Owner;
        UE_LOG(LogOpenFairway, Log, TEXT("Shot %d went into water at %.1f m/s, %.1f deg, carry %.1f yd."), Result.ShotNumber, Event.VelocityMps.Size(),
            Event.AngleDeg, Result.CarryM * YardsPerMeter);
    }
    UpdateResult();
    if (bLanding)
        BroadcastLanded();
    else
        PresentAt(SimLocation);
    OnBallEnteredWater.Broadcast(Event);
    Water->OnWaterEntered.Broadcast(Event);
    return true;
}

bool AOpenFairwayBall::StepUnderwater(float Dt)
{
    Result.ElapsedS += Dt;
    SubmergedS += Dt;
    const FBallState State{CorePosition(), Velocity, Omega};
    // As deep as its lowest point is under the surface: going in, the water's hold on it grows from nothing.
    const float RadiusM = GolfPhysics::Radius;
    const float ImmersionM = static_cast<float>(FMath::Clamp((WaterLevelCm - SimLocation.Z) / CmPerM + RadiusM, 0.0, 2.0 * RadiusM));
    const FBallState Next = Water::StepSubmerged(State, Dt, WaterParams, ImmersionM, FlowHere());
    Velocity = Next.Velocity;
    Omega = Next.Spin;
    const FVector Delta = ToUnreal(Next.Position - State.Position) * CmPerM;
    const float RadiusCm = GolfPhysics::Radius * CmPerM;
    // The bed (the ground under the surface) stops it.
    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(OpenFairwayBallUnderwater), false, this);
    const bool bBed = !Delta.IsNearlyZero(1e-4) &&
        GetWorld()->SweepSingleByChannel(Hit, SimLocation, SimLocation + Delta, FQuat::Identity, TraceChannel,
            FCollisionShape::MakeSphere(RadiusCm - SafeMarginCm), Params) && Hit.bBlockingHit;
    SimLocation = bBed ? (Hit.bStartPenetrating ? SimLocation : Hit.Location) : SimLocation + Delta;
    const bool bFloor = SimLocation.Z <= WaterFloorCm;
    if (bFloor)
        SimLocation.Z = WaterFloorCm;
    if (bBed || bFloor || SubmergedS >= WaterParams.MaxSubmergedS)
    {
        EnterRest();
        return false;
    }
    return true;
}

FVector3f AOpenFairwayBall::FlowHere() const
{
    const UWorld* World = GetWorld();
    const UOpenFairwayWaterSubsystem* Water = World ? World->GetSubsystem<UOpenFairwayWaterSubsystem>() : nullptr;
    const FOpenFairwayWaterVolume* Volume = Water ? Water->Find(WaterHandle) : nullptr;
    return Volume ? ToCore(Volume->FlowAt(SimLocation)) : FVector3f::ZeroVector;
}

bool AOpenFairwayBall::UpdateWading(float Dt)
{
    UWorld* World = GetWorld();
    const UOpenFairwayWaterSubsystem* Water = World ? World->GetSubsystem<UOpenFairwayWaterSubsystem>() : nullptr;
    if (!Water || !Water->HasVolumes())
    {
        bWading = false;
        return false;
    }
    const float RadiusCm = GolfPhysics::Radius * CmPerM;
    int32 Handle = INDEX_NONE;
    const double ImmersionCm = Water->ImmersionAt(SimLocation, RadiusCm, &Handle);
    const FOpenFairwayWaterVolume* Volume = Water->Find(Handle);
    if (!Volume || ImmersionCm <= 0.0)
    {
        // Rolled out again, or never in.
        bWading = false;
        return false;
    }
    if (!bWading)
    {
        // Wet without an entry (such as placed at the edge and putted): the same water, quietly.
        WaterParams = Volume->Settings.ToCore();
        WaterLevelCm = Volume->LevelCm;
        WaterFloorCm = Volume->LevelCm - FMath::Max(Volume->MaxDepthCm, 0.0);
        // A new stretch of water, even after rolling out of another one.
        Result.bEnteredWater = true;
        Result.WaterEntryLocation = SimLocation;
        Result.WaterBody = Volume->Owner;
        bWading = true;
    }
    else if (Handle != WaterHandle)
    {
        // Waded on into another body of water: its water from here.
        WaterParams = Volume->Settings.ToCore();
        WaterLevelCm = Volume->LevelCm;
        WaterFloorCm = Volume->LevelCm - FMath::Max(Volume->MaxDepthCm, 0.0);
        Result.WaterBody = Volume->Owner;
    }
    WaterHandle = Handle;
    // Only a rolling ball is held along the ground; one in the air over the shallows falls as it flies.
    if (bOnGround)
    {
        const FBallState Waded = Water::Wade({CorePosition(), Velocity, Omega}, FloorNormal, static_cast<float>(ImmersionCm / CmPerM), Dt, WaterParams,
            ToCore(Volume->FlowAt(SimLocation)));
        Velocity = Waded.Velocity;
        Omega = Waded.Spin;
    }
    if (ImmersionCm < 2.0 * RadiusCm - 0.01)
        return false;
    // All of it under: it sinks from here, and that is where it went into the water.
    bWading = false;
    bInWater = true;
    SubmergedS = 0.0f;
    bOnGround = false;
    BallState = EOpenFairwayBallState::Rollout;
    Result.bInWater = true;
    Result.WaterEntryLocation = SimLocation;
    Result.WaterBody = Volume->Owner;
    UE_LOG(LogOpenFairway, Log, TEXT("Shot %d rolled under the water."), Result.ShotNumber);
    PresentAt(SimLocation);
    AddTracerPoint(true);
    return true;
}
