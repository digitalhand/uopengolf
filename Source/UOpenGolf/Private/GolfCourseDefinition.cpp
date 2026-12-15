// SPDX-License-Identifier: MIT
#include "GolfCourseDefinition.h"
#include "OpenFairwayTypes.h"
#include "OpenFairway/GolfPhysics.h"
#include "OpenGolfOutOfBounds.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfWaterBody.h"
#include "Play/OpenGolfLieRules.h"

const FPrimaryAssetType UGolfCourseDefinition::AssetType(TEXT("GolfCourse"));
const FName UGolfCourseDefinition::MenuBundle(TEXT("Menu"));

const UOpenGolfLieRules& UGolfCourseDefinition::GetLieRules() const
{
    return LieRules ? *LieRules : *GetDefault<UOpenGolfLieRules>();
}

EGolfPenalty UGolfCourseDefinition::PenaltyAt(FVector BallLocation) const
{
    const FVector2D Point(BallLocation);
    return InBoundsCm.Num() >= 3 && !UOpenGolfTerrainDefinition::Contains(InBoundsCm, Point) ? EGolfPenalty::OutOfBounds
        : EGolfPenalty::None;
}

EGolfPenalty OpenGolfPlay::PenaltyAt(const UWorld* World, const UGolfCourseDefinition* Course, int32 HoleNumber,
    const FOpenFairwayShotResult& Result, FVector BallLocation)
{
    if (Result.bHoled)
        return EGolfPenalty::None;
    constexpr double BallRadiusCm = OpenFairway::GolfPhysics::Radius * 100.0;
    const TOptional<bool> ByLines = AOpenGolfOutOfBounds::IsOutOfBounds(World, HoleNumber, FVector2D(BallLocation), BallRadiusCm);
    if (ByLines.IsSet() ? *ByLines : Course && Course->PenaltyAt(BallLocation) == EGolfPenalty::OutOfBounds)
        return EGolfPenalty::OutOfBounds;
    // Only a ball in the water: one at rest dry inside the penalty line is played as it lies.
    return Result.bInWater ? EGolfPenalty::Water : EGolfPenalty::None;
}

FText OpenGolfPlay::HazardName(EGolfPenalty Hazard)
{
    switch (Hazard)
    {
    case EGolfPenalty::Water: return NSLOCTEXT("OpenGolfPlay", "WaterHazard", "Water Hazard");
    case EGolfPenalty::OutOfBounds: return NSLOCTEXT("OpenGolfPlay", "OutOfBounds", "Out of Bounds");
    default: return FText::GetEmpty();
    }
}

const FGolfCourseTee* FGolfCourseHole::FindTee(FName SetName) const
{
    const FGolfCourseTee* Tee = Tees.FindByPredicate([SetName](const FGolfCourseTee& Candidate) { return Candidate.SetName == SetName; });
    return Tee ? Tee : (Tees.IsEmpty() ? nullptr : &Tees[0]);
}

int32 UGolfCourseDefinition::TeeSetYards(FName SetName) const
{
    int32 Yards = 0;
    for (const FGolfCourseHole& Hole : Layout)
        if (const FGolfCourseTee* Tee = Hole.FindTee(SetName))
            Yards += Tee->PublishedYards;
    return Yards;
}
