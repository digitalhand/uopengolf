// SPDX-License-Identifier: MIT
// How the gameplay ball plays on greens: putt distance with green speed, the landing buckets' bite, spin-back on the
// green but not the fairway, and slopes. The checks follow the putting, spin-back and landing-bucket regression tests of
// ogolf-physics, as relations on the gameplay profile; GameplayPins pins the exact distances.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "OpenFairway/ShotSimulator.h"

using namespace OpenFairway;

namespace GreenPlayTestDetail
{
    struct FShot
    {
        float Speed, Vla, Hla, BackSpin, SideSpin;
    };

    constexpr FShot Wedge{66.4f, 23.2f, -1.4f, 6399.0f, 793.0f};
    constexpr FShot MidIron{93.9f, 22.9f, -2.6f, 5375.0f, 0.0f};
    constexpr FShot Checked{75.054704f, 38.503029f, 1.3455229f, 10500.78f, 699.26617f};
    constexpr FShot Flop{68.054704f, 45.0f, 0.4455229f, 12000.0f, 140.26617f};
    constexpr FShot WoodLow{114.46167f, 6.949297f, -0.626495f, 1931.9213f, -47.751236f};
    constexpr FShot Drive{150.0f, 12.5f, 1.5f, 2300.0f, -400.0f};
    constexpr FShot Chip{24.676934f, 17.938442f, 20.353489f, 3203.8918f, 0.0f};

    FLaunchData MakeLaunch(const FShot& Shot)
    {
        FLaunchData Launch;
        Launch.SpeedMph = Shot.Speed;
        Launch.VerticalLaunchDeg = Shot.Vla;
        Launch.HorizontalLaunchDeg = Shot.Hla;
        Launch.BackSpinRpm = Shot.BackSpin;
        Launch.SideSpinRpm = Shot.SideSpin;
        return Launch;
    }

    /** A putt with no measured spin: it leaves the face sliding and skids before it rolls (GolfPhysics::LaunchSpin). */
    FLaunchData MakePutt(float SpeedMph, float VlaDeg = 0.0f)
    {
        FLaunchData Launch;
        Launch.SpeedMph = SpeedMph;
        Launch.VerticalLaunchDeg = VlaDeg;
        Launch.TotalSpinRpm = 0.0f;
        Launch.SpinAxisDeg = 0.0f;
        return Launch;
    }

    /** A ball measured leaving already rolling, as one leaves a stimpmeter: topspin (negative backspin) of speed / radius. */
    FLaunchData MakeRollingPutt(float SpeedMph)
    {
        FLaunchData Launch;
        Launch.SpeedMph = SpeedMph;
        Launch.VerticalLaunchDeg = 0.0f;
        Launch.BackSpinRpm = -SpeedMph * MpsPerMph / GolfPhysics::Radius / GolfPhysics::RadPerRpm;
        return Launch;
    }

    /** A putt with this much measured backspin (rpm). */
    FLaunchData MakeSpunPutt(float SpeedMph, float BackSpinRpm)
    {
        FLaunchData Launch;
        Launch.SpeedMph = SpeedMph;
        Launch.VerticalLaunchDeg = 0.0f;
        Launch.BackSpinRpm = BackSpinRpm;
        return Launch;
    }

    /** Ground tilted downhill along the target line by SlopeDeg (negative is uphill). */
    FVector3f SlopeNormal(float SlopeDeg)
    {
        const float Slope = FMath::DegreesToRadians(SlopeDeg);
        return FVector3f(FMath::Sin(Slope), FMath::Cos(Slope), 0.0f);
    }

    /** The gameplay ball on a green of this stimp, optionally with no landing bite. */
    FBallPhysicsProfile Ball(float StimpFeet = GreenSpeed::DefaultStimpFeet, bool bNeutralLanding = false)
    {
        FBallPhysicsProfile Profile;
        Profile.GreenStimpFeet = StimpFeet;
        if (bNeutralLanding)
        {
            for (FLandingResponse& Response : Profile.LandingResponses)
            {
                Response.SpinBiteScale = 0.0f;
            }
        }
        return Profile;
    }

    FShotSimulationResult Simulate(const FLaunchData& Launch, ESurface Surface, const FBallPhysicsProfile& Profile, float SlopeDeg = 0.0f)
    {
        return ShotSimulator::Simulate(Launch, Surface, Profile, FAirConditions(), ShotSimulator::DefaultMaxTimeSeconds, SlopeNormal(SlopeDeg));
    }

    float RolloutYd(const FShotSimulationResult& Result)
    {
        return (Result.TotalM - Result.CarryM) * YardsPerMeter;
    }

    float RollFeet(const FLaunchData& Putt, const FBallPhysicsProfile& Profile)
    {
        return Simulate(Putt, ESurface::Green, Profile).TotalM * FeetPerMeter;
    }

    constexpr float MetersPerInch = MetersPerFoot / 12.0f;

    /** How a putt's skid played out, read from the simulator's trace on level green. */
    struct FSkid
    {
        /** True once the contact stopped slipping: the ball rolls. */
        bool bRolls = false;
        float TrueRollM = 0.0f;
        float TrueRollTimeS = 0.0f;
        float RollSpeedMps = 0.0f;
        /** Speed 16 in out, where Quintic Ball Roll stops measuring. */
        float SpeedAt16InMps = 0.0f;
        /** Contact slip after the first ground step; -1 if the ball never touched the ground. */
        float FirstGroundSlipMps = -1.0f;
        float TotalM = 0.0f;
    };

    /** Plays the putt on level green and finds where it reaches true roll: the first ground step with no contact slip. */
    FSkid TrueRoll(const FLaunchData& Putt, const FBallPhysicsProfile& Profile)
    {
        constexpr float RollingSlipMps = 0.01f;
        FSkid Skid;
        FShotSimulationOptions Options;
        Options.Trace = [&Skid](const FPhysicsTraceSample& Sample)
        {
            const bool bGround = Sample.Phase == TEXT("Ground");
            if (!bGround && Sample.Phase != TEXT("Flight"))
            {
                return;
            }
            if (Skid.SpeedAt16InMps == 0.0f && Sample.State.Position.X >= 16.0f * MetersPerInch)
            {
                Skid.SpeedAt16InMps = Sample.State.Velocity.Size();
            }
            if (!bGround)
            {
                return;
            }
            if (Skid.FirstGroundSlipMps < 0.0f)
            {
                Skid.FirstGroundSlipMps = Sample.SlipMps;
            }
            if (!Skid.bRolls && Sample.SlipMps < RollingSlipMps)
            {
                Skid.bRolls = true;
                Skid.TrueRollM = Sample.State.Position.X;
                Skid.TrueRollTimeS = Sample.TimeS;
                Skid.RollSpeedMps = Sample.State.Velocity.Size();
            }
        };
        Skid.TotalM = ShotSimulator::Simulate(Putt, ESurface::Green, Profile, FAirConditions(), ShotSimulator::DefaultMaxTimeSeconds,
            FVector3f(0.0f, 1.0f, 0.0f), Options).TotalM;
        return Skid;
    }

    /** Velocity of a launch at this speed (mph) and vertical angle (deg), along +X. */
    FVector3f LaunchVelocity(float SpeedMph, float VlaDeg)
    {
        const float Speed = SpeedMph * MpsPerMph;
        const float Angle = FMath::DegreesToRadians(VlaDeg);
        return FVector3f(Speed * FMath::Cos(Angle), Speed * FMath::Sin(Angle), 0.0f);
    }

    /** Share of its rolling spin a launch with no measured spin leaves the face with, on level ground. */
    float LaunchRollShare(const FVector3f& Velocity)
    {
        const FVector3f Up(0.0f, 1.0f, 0.0f);
        const float Tangent = FVector3f(Velocity.X, 0.0f, Velocity.Z).Size();
        return GolfPhysics::LaunchSpin(Velocity, FVector3f::ZeroVector, Up, FBounceProfile()).Size() * GolfPhysics::Radius / Tangent;
    }
} // namespace GreenPlayTestDetail

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOpenFairwayGreenPlayTest, "UOpenGolf.Physics.GreenPlay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FOpenFairwayGreenPlayTest::RunTest(const FString& Parameters)
{
    using namespace GreenPlayTestDetail;
    constexpr float Stimp = GreenSpeed::DefaultStimpFeet;

    // A ball leaving a stimpmeter is rolling, and goes the stimp distance; faster rolling balls meet more resistance than
    // the square of the speed.
    const float StimpPutt = RollFeet(MakeRollingPutt(GreenSpeed::StimpmeterSpeedMps / MpsPerMph), Ball());
    TestEqual(TEXT("A ball rolling at stimpmeter speed rolls the stimp distance"), StimpPutt, Stimp, Stimp * 0.08f);
    for (float SpeedMph : {5.5f, 7.8f, 11.0f})
    {
        const float Feet = RollFeet(MakeRollingPutt(SpeedMph), Ball());
        const float Squared = Stimp * FMath::Square(SpeedMph * MpsPerMph / GreenSpeed::StimpmeterSpeedMps);
        AddInfo(FString::Printf(TEXT("%.1f mph rolling ball rolls %.2f ft (%.2f ft at constant deceleration)"), SpeedMph, Feet, Squared));
        TestTrue(FString::Printf(TEXT("%.1f mph rolling ball meets speed-dependent resistance"), SpeedMph), Feet < Squared);
    }

    // A putt with no measured spin leaves the face sliding: the green's grip turns it over, and it rolls on at about 5/7
    // of its pace, so it goes about half as far as a ball already rolling at that speed.
    for (float SpeedMph : {4.0f, 6.0f, 9.0f})
    {
        const float Skid = RollFeet(MakePutt(SpeedMph), Ball());
        const float Rolling = RollFeet(MakeRollingPutt(SpeedMph), Ball());
        AddInfo(FString::Printf(TEXT("%.1f mph putt: %.2f ft skidding from the face, %.2f ft started rolling (%.2f)"), SpeedMph, Skid, Rolling,
            Skid / Rolling));
        TestTrue(FString::Printf(TEXT("%.1f mph putt loses pace to its skid"), SpeedMph), Skid > 0.4f * Rolling && Skid < 0.65f * Rolling);
    }
    // A few rpm of measured spin either way plays about as a putt with none measured.
    const float NoSpin = RollFeet(MakePutt(6.0f), Ball());
    for (float BackSpinRpm : {20.0f, -40.0f})
    {
        const float Spun = RollFeet(MakeSpunPutt(6.0f, BackSpinRpm), Ball());
        AddInfo(FString::Printf(TEXT("6 mph putt with %.0f rpm backspin measured: %.2f ft (none measured: %.2f ft)"), BackSpinRpm, Spun, NoSpin));
        TestEqual(FString::Printf(TEXT("%.0f rpm measured plays as none measured"), BackSpinRpm), Spun, NoSpin, NoSpin * 0.1f);
    }
    // The manual shots' skid putt: 300 rpm of backspin skids longer and stops about a quarter shorter than none measured.
    {
        const float Straight = RollFeet(MakePutt(5.0f), Ball(10.0f));
        const float Skid = RollFeet(MakeSpunPutt(5.0f, 300.0f), Ball(10.0f));
        AddInfo(FString::Printf(TEXT("5 mph putt on stimp 10: %.2f ft with no spin, %.2f ft with 300 rpm backspin (%.2f)"), Straight, Skid, Skid / Straight));
        TestTrue(TEXT("300 rpm of backspin stops a 5 mph putt 15-35% shorter"), Skid > 0.65f * Straight && Skid < 0.85f * Straight);
    }
    // A measured putt: Quintic Ball Roll's ten 12 ft putts by a top-60 tour pro on a flat stimp-11 green (Hurrion et al.,
    // "Speed Changes Everything", WSCG 2016, Table 1). On average they left the face at 6.16 mph with 26 rpm of forward
    // roll at 2.14 deg; 16 in out they were at 4.22 mph (4.05-4.46), and they reached true roll 19.1 in out (15-23 in).
    {
        FLaunchData Quintic;
        Quintic.SpeedMph = 6.16f;
        Quintic.VerticalLaunchDeg = 2.14f;
        Quintic.BackSpinRpm = -26.43f;
        Quintic.SideSpinRpm = 0.0f;
        const FSkid Skid = TrueRoll(Quintic, Ball(11.0f));
        const float LaunchMps = Quintic.SpeedMph * MpsPerMph;
        const float SpeedDrop = 1.0f - Skid.RollSpeedMps / LaunchMps;
        AddInfo(FString::Printf(TEXT("Quintic putt (6.16 mph, stimp 11): %.1f ft total (a 12 ft putt), %.2f mph at 16 in (4.05-4.46 measured), true roll at "
                                     "%.1f in (15-23 measured) after %.3f s, %.0f%% speed drop to %.2f mph"),
            Skid.TotalM * FeetPerMeter, Skid.SpeedAt16InMps / MpsPerMph, Skid.TrueRollM / MetersPerInch, Skid.TrueRollTimeS, SpeedDrop * 100.0f,
            Skid.RollSpeedMps / MpsPerMph));
        TestTrue(TEXT("The Quintic putt reaches true roll"), Skid.bRolls);
        TestTrue(TEXT("The Quintic putt goes 12-16 ft: a 12 ft putt holed at tour pace"), Skid.TotalM * FeetPerMeter >= 12.0f && Skid.TotalM * FeetPerMeter <= 16.0f);
        TestTrue(TEXT("The Quintic putt is at 4.0-4.6 mph 16 in out"),
            Skid.SpeedAt16InMps / MpsPerMph >= 4.0f && Skid.SpeedAt16InMps / MpsPerMph <= 4.6f);
        TestTrue(TEXT("The Quintic putt loses 25-35% of its pace before true roll"), SpeedDrop >= 0.25f && SpeedDrop <= 0.35f);
        TestTrue(TEXT("The Quintic putt reaches true roll by 23 in"), Skid.bRolls && Skid.TrueRollM <= 23.0f * MetersPerInch);
    }
    // With no measured spin the roll speed is (5 v + 2 R w) / 7 of a solid sphere, about 0.73 of the launch speed, less
    // what rolling resistance and grass drag take during the skid.
    for (float SpeedMph : {4.0f, 6.0f, 9.0f})
    {
        const FSkid Skid = TrueRoll(MakePutt(SpeedMph), Ball());
        const float Ratio = Skid.RollSpeedMps / (SpeedMph * MpsPerMph);
        AddInfo(FString::Printf(TEXT("%.1f mph putt, no spin, stimp 10: true roll at %.1f in after %.3f s, at %.2f of launch speed; %.1f ft total"), SpeedMph,
            Skid.TrueRollM / MetersPerInch, Skid.TrueRollTimeS, Ratio, Skid.TotalM * FeetPerMeter));
        TestTrue(FString::Printf(TEXT("%.1f mph putt reaches true roll"), SpeedMph), Skid.bRolls);
        TestTrue(FString::Printf(TEXT("%.1f mph putt rolls on at 0.65-0.735 of its launch speed"), SpeedMph), Ratio >= 0.65f && Ratio <= 0.735f);
    }
    {
        const FSkid None = TrueRoll(MakePutt(5.0f), Ball());
        const FSkid Back = TrueRoll(MakeSpunPutt(5.0f, 300.0f), Ball());
        AddInfo(FString::Printf(TEXT("5 mph putt: true roll at %.1f in with no spin, %.1f in with 300 rpm backspin"), None.TrueRollM / MetersPerInch,
            Back.TrueRollM / MetersPerInch));
        TestTrue(TEXT("300 rpm of backspin skids longer than none"), None.bRolls && Back.bRolls && Back.TrueRollM > None.TrueRollM);
        const FSkid Rolling = TrueRoll(MakeRollingPutt(6.0f), Ball());
        TestTrue(FString::Printf(TEXT("A ball started rolling does not skid (slip %.4f m/s)"), Rolling.FirstGroundSlipMps),
            Rolling.FirstGroundSlipMps >= 0.0f && Rolling.FirstGroundSlipMps < 0.01f);
    }

    // Which launches the skid start reaches: only those with no measured spin, close to the ground and under 18 m/s.
    {
        const FVector3f Up(0.0f, 1.0f, 0.0f);
        const FVector3f Measured(0.0f, 0.0f, 3000.0f * GolfPhysics::RadPerRpm);
        TestTrue(TEXT("Measured spin is used as given"), GolfPhysics::LaunchSpin(LaunchVelocity(25.0f, 18.0f), Measured, Up, FBounceProfile()).Equals(Measured));
        TestEqual(TEXT("A putt with no measured spin leaves with PuttLaunchRollShare of its rolling spin"), LaunchRollShare(LaunchVelocity(6.0f, 0.0f)),
            GolfPhysics::PuttLaunchRollShare, 1e-4f);
        TestEqual(TEXT("A lofted chip with no measured spin leaves with none"), LaunchRollShare(LaunchVelocity(20.0f, 20.0f)), 0.0f);
        TestEqual(TEXT("A full-speed launch along the ground with no measured spin leaves with none"), LaunchRollShare(LaunchVelocity(45.0f, 0.0f)), 0.0f);
        float MaxShare = 0.0f;
        for (float SpeedMph : {2.0f, 4.0f, 8.0f, 15.0f, 20.0f, 25.0f, 30.0f, 35.0f, 40.0f, 45.0f})
        {
            for (float VlaDeg : {-2.0f, 0.0f, 2.0f, 5.0f, 10.0f, 20.0f})
            {
                MaxShare = FMath::Max(MaxShare, LaunchRollShare(LaunchVelocity(SpeedMph, VlaDeg)));
            }
        }
        TestTrue(FString::Printf(TEXT("No launch with no measured spin leaves with more than PuttLaunchRollShare of its rolling spin (%.4f)"), MaxShare),
            MaxShare <= GolfPhysics::PuttLaunchRollShare + 1e-5f);
    }
    for (float SpeedMph : {3.9f, 6.0f, 9.5f, 12.5f})
    {
        AddInfo(FString::Printf(TEXT("%.1f mph putt on stimp 11 goes %.1f ft (%.1f ft started rolling)"), SpeedMph, RollFeet(MakePutt(SpeedMph), Ball(11.0f)),
            RollFeet(MakeRollingPutt(SpeedMph), Ball(11.0f))));
    }
    const float Standard = RollFeet(MakePutt(6.0f), Ball());
    TestTrue(TEXT("A stimp-8 green rolls a putt under 90% as far"), RollFeet(MakePutt(6.0f), Ball(8.0f)) < Standard * 0.9f);
    TestTrue(TEXT("A stimp-13 green rolls a putt over 115% as far"), RollFeet(MakePutt(6.0f), Ball(13.0f)) > Standard * 1.15f);
    const float Flat = RollFeet(MakePutt(5.5f), Ball());
    TestEqual(TEXT("A few degrees of launch is still a putt"), RollFeet(MakePutt(5.5f, 3.0f), Ball()), Flat, Flat * 0.05f);
    TestEqual(TEXT("Green speed does not move a shot on the fairway"), Simulate(MakeLaunch(Chip), ESurface::Fairway, Ball(15.0f)).TotalM,
        Simulate(MakeLaunch(Chip), ESurface::Fairway, Ball(8.0f)).TotalM);

    // The landing buckets' bite shortens green roll-out; Run-bucket shots keep exactly the neutral bounce.
    const struct
    {
        const TCHAR* Name;
        FShot Shot;
        ELandingBucket Bucket;
    } BucketShots[] = {{TEXT("wedge"), Wedge, ELandingBucket::Check}, {TEXT("approach_mid_iron"), MidIron, ELandingBucket::Release}};
    for (const auto& Shot : BucketShots)
    {
        const FShotSimulationResult Green = Simulate(MakeLaunch(Shot.Shot), ESurface::Green, Ball());
        const float Neutral = RolloutYd(Simulate(MakeLaunch(Shot.Shot), ESurface::Green, Ball(Stimp, true)));
        const float Rollout = RolloutYd(Green);
        TestTrue(FString::Printf(TEXT("%s is in the %s bucket"), Shot.Name, LandingBucket::GetName(Shot.Bucket)), Green.LandingBucket == Shot.Bucket);
        TestTrue(FString::Printf(TEXT("%s bucket bite shortens green roll-out (%.2f vs neutral %.2f yd)"), Shot.Name, Rollout, Neutral), Rollout < Neutral);
    }
    for (const auto& Shot : {TPair<const TCHAR*, FShot>(TEXT("checked"), Checked), TPair<const TCHAR*, FShot>(TEXT("flop"), Flop)})
    {
        const FShotSimulationResult Green = Simulate(MakeLaunch(Shot.Value), ESurface::Green, Ball());
        const FShotSimulationResult Fairway = Simulate(MakeLaunch(Shot.Value), ESurface::Fairway, Ball());
        AddInfo(FString::Printf(TEXT("%s: green roll-out %.2f yd, fairway %.2f yd"), Shot.Key, RolloutYd(Green), RolloutYd(Fairway)));
        TestTrue(FString::Printf(TEXT("%s is in the Spinback bucket"), Shot.Key), Green.LandingBucket == ELandingBucket::Spinback);
        TestTrue(FString::Printf(TEXT("%s spins back on green"), Shot.Key), Green.bFirstImpactSpinback && RolloutYd(Green) < 0.0f);
        TestFalse(FString::Printf(TEXT("%s does not spin back on fairway"), Shot.Key), Fairway.bFirstImpactSpinback);
        TestTrue(FString::Printf(TEXT("%s has no fairway spin-back response"), Shot.Key), RolloutYd(Fairway) >= -0.1f);
        TestTrue(FString::Printf(TEXT("%s leaves green moving back (%.3f m/s) and fairway not (%.3f m/s)"), Shot.Key, Green.FirstImpactTangentOutMps,
                     Fairway.FirstImpactTangentOutMps),
            Green.FirstImpactTangentOutMps < 0.0f && Green.FirstImpactTangentOutMps < Fairway.FirstImpactTangentOutMps);
    }
    for (const FShot& Shot : {Drive, WoodLow, Chip})
    {
        for (const ESurface Surface : {ESurface::Green, ESurface::Fairway})
        {
            const FShotSimulationResult Bucketed = Simulate(MakeLaunch(Shot), Surface, Ball());
            TestTrue(TEXT("Run bucket"), Bucketed.LandingBucket == ELandingBucket::Run);
            TestEqual(FString::Printf(TEXT("%.1f mph Run shot on %s keeps the neutral roll-out"), Shot.Speed, SurfaceCatalog::GetName(Surface)),
                Bucketed.TotalM, Simulate(MakeLaunch(Shot), Surface, Ball(Stimp, true)).TotalM);
        }
    }

    // On a 10 degree green slope the flop still spins back; downhill finishes no shorter and uphill no longer than flat.
    const FShotSimulationResult FlatFlop = Simulate(MakeLaunch(Flop), ESurface::Green, Ball());
    const FShotSimulationResult Downhill = Simulate(MakeLaunch(Flop), ESurface::Green, Ball(), 10.0f);
    const FShotSimulationResult Uphill = Simulate(MakeLaunch(Flop), ESurface::Green, Ball(), -10.0f);
    AddInfo(FString::Printf(TEXT("Flop on green: flat %.2f yd, downhill %.2f yd, uphill %.2f yd total"), FlatFlop.TotalM * YardsPerMeter,
        Downhill.TotalM * YardsPerMeter, Uphill.TotalM * YardsPerMeter));
    TestTrue(TEXT("Flat green flop reverses on first impact"), FlatFlop.bFirstImpactSpinback && FlatFlop.FirstImpactTangentOutMps < 0.0f);
    TestTrue(TEXT("Downhill is not meaningfully shorter than flat"), Downhill.TotalM * YardsPerMeter >= FlatFlop.TotalM * YardsPerMeter - 0.25f);
    TestTrue(TEXT("Uphill is not meaningfully longer than flat"), Uphill.TotalM * YardsPerMeter <= FlatFlop.TotalM * YardsPerMeter + 0.25f);
    TestTrue(TEXT("Downhill travels at least as far after impact as uphill"), RolloutYd(Downhill) >= RolloutYd(Uphill) - 0.10f);

    const float FlatPutt = Simulate(MakePutt(6.0f), ESurface::Green, Ball()).TotalM;
    const FShotSimulationResult DownhillPutt = Simulate(MakePutt(6.0f), ESurface::Green, Ball(), 2.0f);
    const FShotSimulationResult UphillPutt = Simulate(MakePutt(6.0f), ESurface::Green, Ball(), -2.0f);
    AddInfo(FString::Printf(TEXT("6 mph putt: flat %.2f ft, 2 deg downhill %.2f ft, 2 deg uphill %.2f ft"), FlatPutt * FeetPerMeter,
        DownhillPutt.TotalM * FeetPerMeter, UphillPutt.TotalM * FeetPerMeter));
    TestTrue(TEXT("A downhill putt rolls farther and stops"), DownhillPutt.bAtRest && DownhillPutt.TotalM > FlatPutt);
    TestTrue(TEXT("An uphill putt rolls shorter and stops"), UphillPutt.bAtRest && UphillPutt.TotalM < FlatPutt);
    TestTrue(TEXT("Level ground is the default"),
        Simulate(MakePutt(6.0f), ESurface::Green, Ball(), 0.0f).TotalM == ShotSimulator::Simulate(MakePutt(6.0f), ESurface::Green, Ball()).TotalM);
    return true;
}

#endif
