// SPDX-License-Identifier: MIT
// The water core (OpenFairway/Water.h) on its own: entry angle, skip, sink, partial immersion, current and wading. The
// ball actor's use of it is WaterBallTest.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "OpenFairway/GolfPhysics.h"
#include "OpenFairway/Water.h"

using namespace OpenFairway;

namespace
{
    /** Speed (m/s) at AngleDeg below the surface, heading downrange. */
    FVector3f Entering(float Speed, float AngleDeg)
    {
        const float Angle = FMath::DegreesToRadians(AngleDeg);
        return FVector3f(FMath::Cos(Angle), -FMath::Sin(Angle), 0.0f) * Speed;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterEntryTest, "UOpenGolf.Physics.Water.Entry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterEntryTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("A golf ball is about 1130 kg/m^3"), Water::BallDensity(), 1129.0f, 5.0f);
    TestEqual(TEXT("Its critical skip angle is about 17 deg"), Water::CriticalSkipAngleDeg(), 16.94f, 0.05f);
    TestEqual(TEXT("Entry angle of a 30 deg descent"), Water::EntryAngleDeg(Entering(20.0f, 30.0f)), 30.0f, 0.01f);
    TestEqual(TEXT("A rising ball has no entry angle"), Water::EntryAngleDeg(FVector3f(10.0f, 1.0f, 0.0f)), 0.0f);

    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSkipTest, "UOpenGolf.Physics.Water.Skip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterSkipTest::RunTest(const FString& Parameters)
{
    const FVector3f Backspin(0.0f, 0.0f, 300.0f);
    const TOptional<FBallState> Flat = Water::Skip({FVector3f::ZeroVector, Entering(40.0f, 8.0f), Backspin});
    TestTrue(TEXT("A fast, flat entry skips"), Flat.IsSet());
    if (Flat)
    {
        TestTrue(TEXT("It leaves the water rising"), Flat->Velocity.Y > 0.0f);
        TestTrue(TEXT("It leaves slower"), Flat->Velocity.Size() < 40.0f);
        TestTrue(TEXT("It keeps heading downrange"), Flat->Velocity.X > 0.0f);
        TestTrue(TEXT("It loses spin"), Flat->Spin.Size() < Backspin.Size());
    }
    TestFalse(TEXT("A steep entry plunges"), Water::Skip({FVector3f::ZeroVector, Entering(40.0f, 25.0f), Backspin}).IsSet());
    TestFalse(TEXT("Just past the critical angle plunges"),
        Water::Skip({FVector3f::ZeroVector, Entering(40.0f, Water::CriticalSkipAngleDeg() + 0.1f), Backspin}).IsSet());
    TestFalse(TEXT("A slow, flat entry plunges"), Water::Skip({FVector3f::ZeroVector, Entering(10.0f, 5.0f), Backspin}).IsSet());

    // Each skip is slower and flatter than the last, so a run of skips ends in a plunge.
    FVector3f Velocity = Entering(60.0f, 6.0f);
    int32 Skips = 0;
    while (const TOptional<FBallState> Next = Water::Skip({FVector3f::ZeroVector, Velocity, FVector3f::ZeroVector}))
    {
        // Back at the surface after its hop: the same angle it left at, falling.
        Velocity = FVector3f(Next->Velocity.X, -Next->Velocity.Y, Next->Velocity.Z);
        if (++Skips > 20)
            break;
    }
    TestTrue(FString::Printf(TEXT("A low, fast shot skips a few times, then sinks (%d skips)"), Skips), Skips >= 2 && Skips <= 8);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterSinkTest, "UOpenGolf.Physics.Water.Sink",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterSinkTest::RunTest(const FString& Parameters)
{
    const float Dt = GolfPhysics::SimulationDt;
    TestEqual(TEXT("A golf ball sinks at about 0.4 m/s"), Water::TerminalSinkSpeed(), 0.40f, 0.02f);

    FBallState Still;
    for (float T = 0.0f; T < 3.0f; T += Dt)
        Still = Water::StepSubmerged(Still, Dt);
    TestEqual(TEXT("A ball let go under water settles to the sink speed"), Still.Velocity.Size(), Water::TerminalSinkSpeed(), 0.01f);
    TestTrue(TEXT("It sinks straight down"), Still.Velocity.Y < 0.0f && FMath::Abs(Still.Velocity.X) < 1e-4f);

    for (const float Entry : {30.0f, 70.0f})
    {
        FBallState Ball{FVector3f::ZeroVector, Entering(Entry, 40.0f), FVector3f(0.0f, 0.0f, 500.0f)};
        float Travel = 0.0f, Time = 0.0f;
        bool bFinite = true;
        while (Ball.Velocity.Size() > 1.0f && Time < 2.0f)
        {
            const FBallState Next = Water::StepSubmerged(Ball, Dt);
            Travel += (Next.Position - Ball.Position).Size();
            bFinite &= Next.Velocity.Size() <= Ball.Velocity.Size() + 1e-3f;
            Ball = Next;
            Time += Dt;
        }
        TestTrue(FString::Printf(TEXT("A %.0f m/s entry slows below 1 m/s within 1.5 m (%.2f m)"), Entry, Travel), Travel > 0.2f && Travel < 1.5f);
        TestTrue(TEXT("It only ever slows: the drag step never overshoots"), bFinite);
        TestTrue(TEXT("The water takes its spin"), Ball.Spin.Size() < 500.0f);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterImmersionTest, "UOpenGolf.Physics.Water.Immersion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterImmersionTest::RunTest(const FString& Parameters)
{
    const float R = GolfPhysics::Radius;
    const float Whole = 4.0f / 3.0f * UE_PI * R * R * R;
    TestEqual(TEXT("The whole ball is two radii deep"), Water::FullImmersion(), 2.0f * R, 1e-6f);
    TestEqual(TEXT("A dry ball displaces nothing"), Water::SubmergedVolume(0.0f), 0.0f);
    TestEqual(TEXT("Half in displaces half the ball"), Water::SubmergedVolume(R), Whole / 2.0f, Whole * 1e-4f);
    TestEqual(TEXT("All in displaces the ball"), Water::SubmergedVolume(2.0f * R), Whole, Whole * 1e-4f);
    TestEqual(TEXT("Deeper is still the ball"), Water::SubmergedVolume(5.0f * R), Whole, Whole * 1e-4f);
    TestEqual(TEXT("A dry ball has no wetted section"), Water::SubmergedArea(0.0f), 0.0f);
    TestEqual(TEXT("Half in wets half its section"), Water::SubmergedArea(R), UE_PI * R * R / 2.0f, R * R * 1e-4f);
    TestEqual(TEXT("All in wets all of it"), Water::SubmergedArea(2.0f * R), UE_PI * R * R, R * R * 1e-4f);

    // Both grow smoothly with depth, with no jump anywhere on the way in.
    bool bSmooth = true;
    float LastVolume = 0.0f, LastArea = 0.0f;
    for (int32 Step = 1; Step <= 200; ++Step)
    {
        const float H = 2.0f * R * Step / 200.0f;
        const float Volume = Water::SubmergedVolume(H), Area = Water::SubmergedArea(H);
        bSmooth &= Volume >= LastVolume && Area >= LastArea && Volume - LastVolume < Whole * 0.02f && Area - LastArea < UE_PI * R * R * 0.03f;
        LastVolume = Volume;
        LastArea = Area;
    }
    TestTrue(TEXT("Volume and section grow smoothly as the ball goes in"), bSmooth);

    const float Dt = GolfPhysics::SimulationDt;
    const FBallState Moving{FVector3f::ZeroVector, Entering(20.0f, 30.0f), FVector3f(0.0f, 0.0f, 400.0f)};
    const FBallState Default = Water::StepSubmerged(Moving, Dt);
    const FBallState Full = Water::StepSubmerged(Moving, Dt, Water::FWaterParams(), Water::FullImmersion());
    TestTrue(TEXT("Fully under is the whole-ball step exactly"), Default.Velocity.Equals(Full.Velocity, 0.0f) && Default.Spin.Equals(Full.Spin, 0.0f));
    const FBallState Half = Water::StepSubmerged(Moving, Dt, Water::FWaterParams(), R);
    TestTrue(TEXT("Half in, the water slows it less"), Half.Velocity.Size() > Full.Velocity.Size());
    TestTrue(TEXT("And takes less of its spin"), Half.Spin.Size() > Full.Spin.Size());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterCurrentTest, "UOpenGolf.Physics.Water.Current",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterCurrentTest::RunTest(const FString& Parameters)
{
    const float Dt = GolfPhysics::SimulationDt;
    const FVector3f Flow(1.0f, 0.0f, 0.0f);
    FBallState Still, Carried;
    for (float T = 0.0f; T < 3.0f; T += Dt)
    {
        Still = Water::StepSubmerged(Still, Dt, Water::FWaterParams(), -1.0f, FVector3f::ZeroVector);
        Carried = Water::StepSubmerged(Carried, Dt, Water::FWaterParams(), -1.0f, Flow);
    }
    TestEqual(TEXT("Still water lets a sinking ball fall straight"), Still.Velocity.X, 0.0f, 1e-5f);
    TestEqual(TEXT("A 1 m/s current carries it at its own speed"), Carried.Velocity.X, 1.0f, 0.02f);
    TestEqual(TEXT("It sinks as fast as in still water"), Carried.Velocity.Y, Still.Velocity.Y, 0.02f);
    TestTrue(TEXT("Downstream"), Carried.Position.X > 1.0f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterWadeTest, "UOpenGolf.Physics.Water.Wade",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterWadeTest::RunTest(const FString& Parameters)
{
    const float Dt = GolfPhysics::SimulationDt;
    const float R = GolfPhysics::Radius;
    const FVector3f Flat(0.0f, 1.0f, 0.0f);
    const FBallState Rolling{FVector3f::ZeroVector, FVector3f(2.0f, 0.0f, 0.0f), FVector3f(0.0f, 0.0f, -2.0f / R)};
    const FBallState Dry = Water::Wade(Rolling, Flat, 0.0f, Dt);
    TestTrue(TEXT("Out of the water it is untouched"), Dry.Velocity.Equals(Rolling.Velocity, 0.0f) && Dry.Spin.Equals(Rolling.Spin, 0.0f));

    const FBallState Shallow = Water::Wade(Rolling, Flat, 0.5f * R, Dt);
    const FBallState Deep = Water::Wade(Rolling, Flat, 1.5f * R, Dt);
    TestTrue(TEXT("Wading slows it"), Shallow.Velocity.Size() < Rolling.Velocity.Size());
    TestTrue(TEXT("Deeper water slows it more"), Deep.Velocity.Size() < Shallow.Velocity.Size());
    TestTrue(TEXT("It stays on the ground"), FMath::IsNearlyZero(Deep.Velocity.Y, 1e-6f));
    TestTrue(TEXT("The water takes some of its spin"), Deep.Spin.Size() < Rolling.Spin.Size());

    // On a bank sloping down into the water, buoyancy eases the ball down it rather than up.
    const FVector3f Bank = FVector3f(0.2f, 1.0f, 0.0f).GetSafeNormal();
    const FBallState Resting = Water::Wade(FBallState(), Bank, R, Dt);
    TestTrue(TEXT("Buoyancy pushes up the slope, against gravity's pull down it"), Resting.Velocity.X < 0.0f);
    TestTrue(TEXT("Along the bank"), FMath::IsNearlyZero(FVector3f::DotProduct(Resting.Velocity, Bank), 1e-6f));

    const FBallState Pushed = Water::Wade(FBallState(), Flat, R, Dt, Water::FWaterParams(), FVector3f(1.0f, 0.0f, 0.0f));
    TestTrue(TEXT("A current pushes a ball standing in it"), Pushed.Velocity.X > 0.0f);
    return true;
}

#endif
