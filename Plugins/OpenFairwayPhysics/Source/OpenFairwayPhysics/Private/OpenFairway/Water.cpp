// SPDX-License-Identifier: MIT
#include "OpenFairway/Water.h"
#include "OpenFairway/GolfPhysics.h"

namespace OpenFairway::Water
{
    namespace
    {
        constexpr float BallVolume = 4.0f / 3.0f * UE_PI * GolfPhysics::Radius * GolfPhysics::Radius * GolfPhysics::Radius;

        /** The ball plus the added mass of a sphere, half the water it displaces: what the water's forces accelerate. */
        float EffectiveMass(const FWaterParams& Params, float Volume = BallVolume)
        {
            return GolfPhysics::Mass + 0.5f * Params.DensityKgM3 * Volume;
        }

        /** Weight less buoyancy (N), downward. */
        float NetWeight(const FWaterParams& Params, float Volume = BallVolume)
        {
            return (GolfPhysics::Mass - Params.DensityKgM3 * Volume) * GolfPhysics::Gravity;
        }

        /** Drag force per speed squared (kg/m). */
        float DragFactor(const FWaterParams& Params, float Area = GolfPhysics::CrossSection)
        {
            return 0.5f * Params.DensityKgM3 * Params.DragCoefficient * Area;
        }

        /** Quadratic drag on a speed through the water, solved exactly over Dt: dv/dt = -K v^2 gives v / (1 + K v t). */
        FVector3f DragExactly(const FVector3f& Relative, float K, float Dt, float* OutPathM = nullptr)
        {
            const float Speed = Relative.Size();
            if (Speed <= UE_SMALL_NUMBER || K <= 0.0f)
            {
                if (OutPathM) *OutPathM = -1.0f;
                return Relative;
            }
            const float Decay = 1.0f + K * Speed * Dt;
            // Meanwhile it covers ln(1 + K v t) / K through the water.
            if (OutPathM) *OutPathM = FMath::Loge(Decay) / K;
            return Relative / Decay;
        }
    }

    float FullImmersion()
    {
        return 2.0f * GolfPhysics::Radius;
    }

    float SubmergedVolume(float ImmersionM)
    {
        const float R = GolfPhysics::Radius;
        const float H = FMath::Clamp(ImmersionM, 0.0f, 2.0f * R);
        return UE_PI * H * H * (3.0f * R - H) / 3.0f;
    }

    float SubmergedArea(float ImmersionM)
    {
        const float R = GolfPhysics::Radius;
        const float H = FMath::Clamp(ImmersionM, 0.0f, 2.0f * R);
        const float D = R - H;
        return R * R * FMath::Acos(FMath::Clamp(D / R, -1.0f, 1.0f)) - D * FMath::Sqrt(FMath::Max(2.0f * R * H - H * H, 0.0f));
    }

    float BallDensity()
    {
        return GolfPhysics::Mass / BallVolume;
    }

    float CriticalSkipAngleDeg(const FWaterParams& Params)
    {
        return 18.0f / FMath::Sqrt(BallDensity() / FMath::Max(Params.DensityKgM3, 1.0f));
    }

    float EntryAngleDeg(const FVector3f& Velocity)
    {
        const float Along = FVector2f(Velocity.X, Velocity.Z).Size();
        return Velocity.Y < 0.0f ? FMath::RadiansToDegrees(FMath::Atan2(-Velocity.Y, Along)) : 0.0f;
    }

    TOptional<FBallState> Skip(const FBallState& AtSurface, const FWaterParams& Params)
    {
        const FVector3f& V = AtSurface.Velocity;
        if (V.Y >= 0.0f || V.Size() < Params.SkipMinSpeedMps || EntryAngleDeg(V) >= CriticalSkipAngleDeg(Params))
            return {};
        FBallState Out = AtSurface;
        Out.Velocity = FVector3f(V.X * Params.SkipSpeedRetention, -V.Y * Params.SkipRestitution, V.Z * Params.SkipSpeedRetention);
        Out.Spin = AtSurface.Spin * Params.SkipSpeedRetention;
        return Out;
    }

    float TerminalSinkSpeed(const FWaterParams& Params)
    {
        const float Weight = NetWeight(Params);
        return Weight > 0.0f ? FMath::Sqrt(Weight / DragFactor(Params)) : 0.0f;
    }

    FBallState StepSubmerged(const FBallState& State, float Dt, const FWaterParams& Params, float ImmersionM, const FVector3f& FlowMps)
    {
        FBallState Out = State;
        const float Immersion = ImmersionM < 0.0f ? FullImmersion() : ImmersionM;
        const float Volume = SubmergedVolume(Immersion);
        const float Mass = EffectiveMass(Params, Volume);
        // Weight less buoyancy first, then drag over the whole step: dv/dt = -k v^2 has v = v0 / (1 + k v0 t), and the
        // ball covers ln(1 + k v0 t) / k meanwhile, so even a 60 m/s entry slows smoothly instead of reversing. The drag
        // is on the speed through the water; the water's own motion carries the ball along with it.
        const FVector3f Velocity = State.Velocity - FVector3f(0.0f, NetWeight(Params, Volume) / Mass * Dt, 0.0f);
        float PathM = 0.0f;
        const FVector3f Relative = DragExactly(Velocity - FlowMps, DragFactor(Params, SubmergedArea(Immersion)) / Mass, Dt, &PathM);
        Out.Velocity = Relative + FlowMps;
        Out.Position = State.Position + (PathM < 0.0f ? (Velocity - FlowMps) * Dt : Relative.GetSafeNormal() * PathM) + FlowMps * Dt;
        // The water takes the spin of the part that is in it.
        Out.Spin = State.Spin * FMath::Exp(-Params.SpinDecayPerS * Dt * Volume / BallVolume);
        return Out;
    }

    FBallState Wade(const FBallState& State, const FVector3f& FloorNormal, float ImmersionM, float Dt, const FWaterParams& Params, const FVector3f& FlowMps)
    {
        FBallState Out = State;
        const float Volume = SubmergedVolume(ImmersionM);
        if (Volume <= 0.0f)
            return Out;
        const float Mass = EffectiveMass(Params, Volume);
        // Buoyancy lifts against the weight: on a slope its part along the ground eases the ball down it.
        const FVector3f Normal = FloorNormal.GetSafeNormal();
        const FVector3f Up(0.0f, 1.0f, 0.0f);
        const FVector3f UpSlope = Up - Normal * FVector3f::DotProduct(Up, Normal);
        FVector3f Velocity = State.Velocity + UpSlope * (Params.DensityKgM3 * Volume * GolfPhysics::Gravity / Mass * Dt);
        // Drag on the submerged part, against its speed through the water, kept along the ground.
        Velocity = DragExactly(Velocity - FlowMps, DragFactor(Params, SubmergedArea(ImmersionM)) / Mass, Dt) + FlowMps;
        Out.Velocity = Velocity - Normal * FVector3f::DotProduct(Velocity, Normal);
        Out.Spin = State.Spin * FMath::Exp(-Params.SpinDecayPerS * Dt * Volume / BallVolume);
        return Out;
    }
}
