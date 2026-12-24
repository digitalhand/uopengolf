// SPDX-License-Identifier: MIT
#include "UI/Hud/PinMarker.h"

#include "BallPlacementComponent.h"
#include "Engine/World.h"
#include "HoleMap/HoleMapLabels.h"
#include "OpenFairwayBall.h"
#include "OpenGolfFlagstickComponent.h"
#include "UI/Common/HudProjection.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"

namespace PinMarkerDetail
{
    /** The pointer's tip above the pole's top. */
    constexpr float AbovePoleCm = 30.0f;
    /** The marker stays this far inside the top of the view. */
    constexpr float TopInset = 4.0f;

    /** The distance from From, and the cup's height above the ground there. */
    DistanceMarker::FLabel LabelFrom(const AUOpenGolfGameMode& Mode, const FVector& From, bool bOnGreen, bool bMoving)
    {
        DistanceMarker::FLabel Label;
        Label.Distance = HoleMapLabels::PinDistance(Mode.DistanceToCupFromM(From), bOnGreen);
        // The range's cup, not the mode's: the mode's depends on where the ball is now, which a placement preview is not.
        const AUOpenGolfRange* Range = Mode.GetRange();
        const TOptional<double> RiseM = Range ? Range->GetHeightChangeM(FVector2D(From), FVector2D(Range->GetCupLocation())) : TOptional<double>();
        if (!RiseM)
            return Label;
        if (bMoving)
        {
            Label.Elevation = TEXT("—");
            return Label;
        }
        Label.Elevation = HoleMapLabels::HeightAmount(*RiseM, HoleMapLabels::MetricHeights(), HoleMapLabels::EFeet::Rounded);
        if (Label.Elevation.IsEmpty())
            Label.Elevation = TEXT("0");
        else
            Label.Direction = *RiseM > 0 ? 1 : -1;
        return Label;
    }
} // namespace PinMarkerDetail

TOptional<DistanceMarker::FLabel> PinMarker::Read(const AUOpenGolfGameMode& Mode, const AUOpenGolfPlayerController& Player)
{
    const AOpenFairwayBall* Ball = Mode.GetBall();
    if (!Ball)
        return {};
    if (!Mode.IsCourseRound() && Player.IsPlacingBall())
    {
        FHitResult Ground;
        if (!Player.GetBallPlacement()->GetPreview(Ground) || !Mode.HasCupInPlayFrom(Ground.ImpactPoint))
            return {};
        const bool bOnGreen = Ball->ResolveSurface(Ground.GetComponent(), Ground.PhysMaterial.Get()) == EOpenFairwaySurface::Green;
        return PinMarkerDetail::LabelFrom(Mode, Ground.ImpactPoint, bOnGreen, false);
    }
    if ((!Mode.IsCourseRound() && !Mode.IsPractice()) || !Mode.HasCupInPlay())
        return {};
    if (Ball->IsHoled())
        return DistanceMarker::FLabel{TEXT("In")};
    return PinMarkerDetail::LabelFrom(Mode, Ball->GetActorLocation(), Ball->GetResult().Surface == EOpenFairwaySurface::Green, Ball->IsMoving());
}

void SPinMarker::Construct(const FArguments& Args)
{
    Controller = Args._Controller;
    SetTag(TEXT("PinMarker"));
    SetVisibility(EVisibility::HitTestInvisible);
    // Repainted every frame: the camera moves without anything in the widget changing.
    ForceVolatile(true);
}

int32 SPinMarker::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect&, FSlateWindowElementList& OutDrawElements, int32 LayerId,
    const FWidgetStyle&, bool) const
{
    const AUOpenGolfPlayerController* Player = Controller.Get();
    const UWorld* World = Player ? Player->GetWorld() : nullptr;
    const AUOpenGolfGameMode* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
    const AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
    const UOpenGolfFlagstickComponent* Flag = Range ? Range->GetFlagstick() : nullptr;
    if (!Flag)
        return LayerId;

    const FVector Anchor =
        Flag->GetComponentTransform().TransformPosition(FVector(0, 0, UOpenGolfFlagstickComponent::PoleHeightCm + PinMarkerDetail::AbovePoleCm));
    const TOptional<FVector2D> At = HudProjection::ToLocal(*Player, AllottedGeometry, Anchor);
    const FVector2D ViewSize(AllottedGeometry.GetLocalSize());
    if (!At || At->X < 0 || At->X >= ViewSize.X || At->Y < 0 || At->Y >= ViewSize.Y)
        return LayerId;
    const TOptional<DistanceMarker::FLabel> Label = PinMarker::Read(*Mode, *Player);
    if (!Label)
        return LayerId;

    const DistanceMarker::FLayout Layout = DistanceMarker::LayOut(*Label);
    const FVector2f Tip(static_cast<float>(At->X), FMath::Max(static_cast<float>(At->Y), Layout.Size.Y + PinMarkerDetail::TopInset));
    DistanceMarker::Draw(OutDrawElements, AllottedGeometry, LayerId, Brush, Tip, *Label, Layout);
    return LayerId + 1;
}
