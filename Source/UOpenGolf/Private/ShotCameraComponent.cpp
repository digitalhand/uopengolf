// SPDX-License-Identifier: MIT
#include "ShotCameraComponent.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "OpenFairwayBall.h"
#include "OpenGolfSettings.h"
#include "OpenGolfTerrain.h"
#include "Play/OpenGolfPlayRules.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"

namespace ShotCameraDetail
{
    // Camera placement in centimeters.
    const FVector TeeCameraOffset(-600.0f, 0.0f, 220.0f);
    const FVector TeeCameraTarget(6000.0f, 0.0f, 0.0f);
    // Low behind the ball, in flight and at rest.
    const FVector FollowOffset(-700.0f, 0.0f, 135.0f);
    // Degrees the follow view is tilted up from the ball, so the ball sits below the frame centre
    // with the horizon in view.
    constexpr float FollowFramingPitch = 8.0f;
    constexpr float FollowSpeed = 2.5f;
    // Respond promptly near the cup, where a firm putt can cross the zoom region in under a second.
    const FVector CupZoomOffset(-250.0f, 0.0f, 80.0f);
    constexpr float CupZoomInSpeed = 6.0f;
    // Fast enough that a ball rolling on past the cup is back at the follow distance by about 8 ft past.
    constexpr float CupZoomOutSpeed = 3.0f;
    constexpr float CupCameraFollowSpeed = 10.0f;
    // The camera holds the tee view this long after the ball leaves the tee.
    constexpr float FollowDelaySeconds = 0.5f;
    constexpr float TeeReturnSeconds = 2.0f;
    // Short game: low and close behind the ball, looking along the putt at the cup's height.
    const FVector ShortGameCameraOffset(-280.0f, 0.0f, 95.0f);
    constexpr float ShortGameMinLookCm = 300.0f;
    // The follow camera never goes nearer the water than this, so it never looks from below the surface.
    constexpr float WaterCameraClearanceCm = 60.0f;
    // Nor nearer the terrain than this, in any of its views or on the way between them.
    constexpr double TerrainCameraClearanceCm = 60.0;
    constexpr float FieldOfViewDeg = 70.0f;
}

UShotCameraComponent::UShotCameraComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

const AUOpenGolfGameMode* UShotCameraComponent::GetMode() const
{
    const UWorld* World = GetWorld();
    return World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
}

void UShotCameraComponent::Start()
{
    UWorld* World = GetWorld();
    if (!World)
        return;
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Camera = World->SpawnActor<ACameraActor>(Params);
    if (!Camera)
        return;
    Camera->GetCameraComponent()->SetFieldOfView(ShotCameraDetail::FieldOfViewDeg);
    Camera->GetCameraComponent()->bConstrainAspectRatio = false;
    Update(0.0f, true);
    if (APlayerController* Player = Cast<APlayerController>(GetOwner()))
        Player->SetViewTarget(Camera);
}

bool UShotCameraComponent::IsShortGameView() const
{
    const AUOpenGolfGameMode* Mode = GetMode();
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Ball || (!Mode->IsCourseRound() && !Mode->IsPractice()) || !Mode->HasCupInPlay())
        return false;
    return OpenGolfPlay::IsShortGame(Mode->GetDistanceToCupM(), Ball->GetResult().Surface == EOpenFairwaySurface::Green);
}

void UShotCameraComponent::Update(float DeltaTime, bool bSnap)
{
    using namespace ShotCameraDetail;
    const AUOpenGolfGameMode* Mode = GetMode();
    const AOpenFairwayBall* Ball = Mode ? Mode->GetBall() : nullptr;
    if (!Camera || !Ball)
    {
        return;
    }

    bSnap = bSnap || GolfSettings::Get().ReducedMotion;
    const AOpenGolfTerrainArea* Terrain = Mode->GetRange() ? Mode->GetRange()->Terrain.Get() : nullptr;
    const auto AboveTerrain = [Terrain](const FVector& Spot)
    { return IsValid(Terrain) ? Terrain->KeepAbove(Spot, TerrainCameraClearanceCm) : Spot; };
    // A ball in the water is watched where it went in, never followed down under the surface.
    const FVector BallLocation = Ball->IsInWater() ? Ball->GetWaterEntryLocation() : Ball->GetActorLocation();
    // Both views sit behind the ball along the aim line.
    const FRotator Aim(0.0f, Ball->AimYawDeg, 0.0f);
    // At rest and waiting for the next shot.
    if (Mode->IsBallAtAddress())
    {
        const bool bShortGame = IsShortGameView();
        const FVector Desired = AboveTerrain(BallLocation + Aim.RotateVector(bShortGame ? ShortGameCameraOffset : TeeCameraOffset));
        // Along the putt, at the cup's height, so the ball sits low in the frame with the cup ahead.
        const FVector LookAt = bShortGame ? BallLocation + Aim.Vector() * FMath::Max(Mode->GetDistanceToCupM() * 100.0f, ShortGameMinLookCm) +
                                                FVector(0, 0, Mode->GetCupLocation().Z - BallLocation.Z)
                                          : BallLocation + Aim.RotateVector(TeeCameraTarget);
        // Aim from the final camera spot, never from the camera's path, so the view cannot flip
        // while the camera passes over the aim point on its way back.
        const FQuat TeeRotation = (LookAt - Desired).Rotation().Quaternion();
        if (bSnap)
        {
            bReturningToTee = false;
        }
        else if (!bCameraAtTee)
        {
            bReturningToTee = true;
            ReturnElapsed = 0.0f;
            ReturnStartLocation = Camera->GetActorLocation();
            ReturnStartRotation = Camera->GetActorQuat();
        }
        bCameraAtTee = true;
        // The glide starts from wherever the cup zoom left the camera.
        CupZoom = 0.0f;

        if (!bReturningToTee)
        {
            // The teed ball is still, so the camera holds its spot exactly and A/D turns orbit without lag.
            Camera->SetActorLocationAndRotation(Desired, TeeRotation);
            return;
        }
        ReturnElapsed += DeltaTime;
        const float Alpha = FMath::SmoothStep(0.0f, 1.0f, ReturnElapsed / TeeReturnSeconds);
        bReturningToTee = Alpha < 1.0f;
        // Over any hill on the straight line between the two.
        Camera->SetActorLocationAndRotation(AboveTerrain(FMath::Lerp(ReturnStartLocation, Desired, Alpha)), FQuat::Slerp(ReturnStartRotation, TeeRotation, Alpha));
        return;
    }

    if (GolfSettings::Get().FixedCamera || GolfSettings::Get().ReducedMotion) return;
    if (bCameraAtTee)
    {
        FollowDelayElapsed = 0.0f;
    }
    bCameraAtTee = false;
    bReturningToTee = false;
    if (!bSnap && FollowDelayElapsed < FollowDelaySeconds)
    {
        FollowDelayElapsed += DeltaTime;
        return;
    }
    UpdateCupZoom(*Ball, DeltaTime, bSnap);
    const FVector Desired = BallLocation + Aim.RotateVector(FMath::Lerp(FollowOffset, CupZoomOffset, CupZoom));
    const float CameraSpeed = FMath::Lerp(FollowSpeed, CupCameraFollowSpeed, CupZoom);
    FVector Location = bSnap ? Desired : FMath::VInterpTo(Camera->GetActorLocation(), Desired, DeltaTime, CameraSpeed);
    if (Ball->IsInWater())
        Location.Z = FMath::Max(Location.Z, Ball->GetWaterLevelCm() + WaterCameraClearanceCm);
    Location = AboveTerrain(Location);
    // Aim at the ball so it stays in frame while the camera catches up, then tilt up to frame it low.
    FRotator DesiredRotation = (BallLocation - Location).Rotation();
    DesiredRotation.Pitch += FollowFramingPitch;
    const FRotator Rotation = bSnap ? DesiredRotation : FMath::RInterpTo(Camera->GetActorRotation(), DesiredRotation, DeltaTime, CameraSpeed * 2.0f);
    Camera->SetActorLocationAndRotation(Location, Rotation);
}

void UShotCameraComponent::UpdateCupZoom(const AOpenFairwayBall& Ball, float DeltaTime, bool bSnap)
{
    using namespace ShotCameraDetail;
    // Close on a holed ball until it is teed up again. A moving ball only within CupZoomStartM of a cup, so the view
    // backs out as it rolls away, to the normal distance by 8 ft past, and once a miss stops.
    if (!GolfSettings::Get().CupZoom) { CupZoom = 0; return; }
    float Target = Ball.IsHoled() ? 1.0f : 0.0f;
    if (!Ball.IsHoled() && Ball.IsMoving())
    {
        // In 3D, so a shot flying over the flag does not close in.
        double NearestCm = TNumericLimits<double>::Max();
        for (const FVector& Cup : Ball.GetCupLocations())
            NearestCm = FMath::Min(NearestCm, FVector::Dist(Ball.GetActorLocation(), Cup));
        Target = OpenGolfPlay::CupZoomAmount(static_cast<float>(NearestCm / 100.0));
    }
    CupZoom = bSnap ? Target : FMath::FInterpTo(CupZoom, Target, DeltaTime, Target > CupZoom ? CupZoomInSpeed : CupZoomOutSpeed);
}
