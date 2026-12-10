// SPDX-License-Identifier: MIT
// The pond's wind sea (FOpenGolfPondWaves): flat in a calm, waves that run downwind and grow with the wind and the fetch.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "OpenGolfWaterWaves.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWaterWavesTest, "UOpenGolf.Course.Water.Waves",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWaterWavesTest::RunTest(const FString& Parameters)
{
    constexpr double PondCm = 10000.0;
    for (const FVector2D Calm : {FVector2D::ZeroVector, FVector2D(0.3, 0.2)})
    {
        const FOpenGolfPondWaves Waves = FOpenGolfPondWaves::ForWind(Calm, PondCm);
        TestTrue(FString::Printf(TEXT("%.1f m/s leaves the pond flat"), Calm.Size()),
            Waves.bCalm && Waves.RippleScale == 0.0 && Waves.HeightCm == 0.0);
    }

    const FOpenGolfPondWaves Breeze = FOpenGolfPondWaves::ForWind(FVector2D(3.0, 0.0), PondCm);
    const FOpenGolfPondWaves Fresh = FOpenGolfPondWaves::ForWind(FVector2D(9.0, 0.0), PondCm);
    TestTrue(TEXT("A breeze makes waves"), !Breeze.bCalm && Breeze.HeightCm > 0.0);
    TestTrue(TEXT("Stronger wind, bigger and longer waves"), Fresh.HeightCm > Breeze.HeightCm && Fresh.WavelengthCm > Breeze.WavelengthCm);
    TestTrue(TEXT("Stronger wind, more ripple, full at 9 m/s"), Fresh.RippleScale > Breeze.RippleScale && Fresh.RippleScale == 1.0);
    TestTrue(FString::Printf(TEXT("9 m/s over a 100 m pond raises waves of a few centimetres (%.1f cm, %.0f cm long)"), Fresh.HeightCm, Fresh.WavelengthCm),
        Fresh.HeightCm > 1.0 && Fresh.HeightCm < 15.0 && Fresh.WavelengthCm > 30.0 && Fresh.WavelengthCm < 500.0);
    TestTrue(TEXT("A longer fetch builds bigger waves"), FOpenGolfPondWaves::ForWind(FVector2D(9.0, 0.0), 4.0 * PondCm).HeightCm > Fresh.HeightCm);

    TestEqual(TEXT("Waves run with the wind along +X"), Fresh.DirectionDeg, 0.0, 1e-6);
    TestEqual(TEXT("And along +Y"), FOpenGolfPondWaves::ForWind(FVector2D(0.0, 9.0), PondCm).DirectionDeg, 90.0, 1e-6);
    TestEqual(TEXT("Direction does not change their size"), FOpenGolfPondWaves::ForWind(FVector2D(0.0, 9.0), PondCm).HeightCm, Fresh.HeightCm, 1e-9);
    return true;
}

#endif
