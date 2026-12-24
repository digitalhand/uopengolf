// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "OpenFairwayTypes.h"
#include "OpenGolfSettings.h"

/** Text for the hole map and the flag marker: height changes, the marker's distance, and the lie in the map's header. */
namespace HoleMapLabels
{
    /** Heights read in metres when putts do: both are the short distances on and around the green. */
    inline bool MetricHeights() { return GolfSettings::Get().PuttingUnits != 0; }

    /** How a length in feet and inches is written. */
    enum class EFeet : uint8
    {
        /** Feet and inches: 5' 1", 2', 3". */
        Exact,
        /** One unit, for a glance: whole feet, or inches under a foot. */
        Rounded,
    };

    /** A length in metres as ' for feet and " for inches. */
    inline FString FeetText(double Meters, EFeet Style)
    {
        const double Length = FMath::Abs(Meters);
        const int32 Inches = FMath::RoundToInt32(Length * 39.3701);
        if (Inches < 12)
            return FString::Printf(TEXT("%d\""), Inches);
        if (Style == EFeet::Rounded)
            return FString::Printf(TEXT("%d'"), FMath::RoundToInt32(Length * 3.28084));
        const int32 Feet = Inches / 12, Rest = Inches % 12;
        return Rest == 0 ? FString::Printf(TEXT("%d'"), Feet) : FString::Printf(TEXT("%d' %d\""), Feet, Rest);
    }

    /**
     * The size of a height change of DeltaM metres, without its direction: feet and inches, as golfers read elevation, or
     * metres to 0.1 m. Empty when it rounds to nothing (under half an inch).
     */
    inline FString HeightAmount(double DeltaM, bool bMetric, EFeet Style = EFeet::Exact)
    {
        if (bMetric)
        {
            const double Metres = FMath::RoundToDouble(FMath::Abs(DeltaM) * 10) / 10;
            return Metres > 0 ? FString::Printf(TEXT("%.1f m"), Metres) : FString();
        }
        return FMath::RoundToInt32(FMath::Abs(DeltaM) * 39.3701) == 0 ? FString() : FeetText(DeltaM, Style);
    }

    /** A height change of DeltaM metres from the ball with its arrow: "▲ 5' 1\"" up, "▼ 2'" down. Empty when level. */
    inline FString HeightChange(double DeltaM, bool bMetric)
    {
        const FString Amount = HeightAmount(DeltaM, bMetric);
        return Amount.IsEmpty() ? Amount : (DeltaM > 0 ? TEXT("▲ ") : TEXT("▼ ")) + Amount;
    }

    /** The flag marker's distance: 17' where the green reads in feet, otherwise as every other distance ("42 yd"). */
    inline FString PinDistance(float Meters, bool bOnGreen)
    {
        const bool bShort = GolfSettings::ShortOnGreen(bOnGreen);
        return bShort && !MetricHeights() ? FeetText(Meters, EFeet::Rounded) : GolfSettings::RoundDistance(Meters, bShort);
    }

    /** The footer's elevation to the pin: HeightChange, or "Level" when that rounds to nothing. */
    inline FString ElevationText(double DeltaM, bool bMetric)
    {
        const FString Change = HeightChange(DeltaM, bMetric);
        return Change.IsEmpty() ? FString(TEXT("Level")) : Change;
    }

    /** The lie as a golfer names it, for the map's header. */
    inline const TCHAR* SurfaceName(EOpenFairwaySurface Surface)
    {
        switch (Surface)
        {
        case EOpenFairwaySurface::FairwaySoft: return TEXT("Soft fairway");
        case EOpenFairwaySurface::Rough: return TEXT("Rough");
        case EOpenFairwaySurface::Firm: return TEXT("Firm ground");
        case EOpenFairwaySurface::Green: return TEXT("Green");
        case EOpenFairwaySurface::Sand: return TEXT("Bunker");
        case EOpenFairwaySurface::Fringe: return TEXT("Fringe");
        default: return TEXT("Fairway");
        }
    }

    /**
     * The header's lie: holed, on the tee box, or the surface the ball is on. The header never names the ball's motion;
     * while the ball is in the air it keeps the lie the shot was hit from (SHoleMapPanel::Refresh).
     */
    inline const TCHAR* LieText(bool bHoled, bool bOnTee, EOpenFairwaySurface Surface)
    {
        if (bHoled)
            return TEXT("Holed");
        return bOnTee ? TEXT("Tee") : SurfaceName(Surface);
    }
} // namespace HoleMapLabels
