// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"

/** Asset paths for the course kit. Content lives under the plugin's /OpenGolfCourse mount. */
namespace OpenGolfCourse
{
    inline const TCHAR* FairwayMaterialPath = TEXT("/OpenGolfCourse/Surfaces/MI_Fairway.MI_Fairway");
    inline const TCHAR* RoughMaterialPath = TEXT("/OpenGolfCourse/Surfaces/MI_Rough.MI_Rough");
    inline const TCHAR* GreenMaterialPath = TEXT("/OpenGolfCourse/Surfaces/MI_Green.MI_Green");
    inline const TCHAR* TurfMaterialPath = TEXT("/OpenGolfCourse/Surfaces/M_Turf.M_Turf");
    inline const TCHAR* FlagstickMeshPath = TEXT("/OpenGolfCourse/Flagstick/SM_Flagstick.SM_Flagstick");
    inline const TCHAR* FlagMaterialPath = TEXT("/OpenGolfCourse/Flagstick/MI_Flag_Red.MI_Flag_Red");
    inline const TCHAR* GolfBallMeshPath = TEXT("/OpenGolfCourse/Ball/SM_GolfBall.SM_GolfBall");
    /** The stand golf bag (decoration), with its M_GolfBag instances; the range shows it beside the Training tee. */
    inline const TCHAR* GolfBagMeshPath = TEXT("/OpenGolfCourse/GolfBag/SM_GolfBag.SM_GolfBag");
    /** The world's wind for vegetation materials; written by UOpenGolfWindSubsystem. */
    inline const TCHAR* WindParameterCollectionPath = TEXT("/OpenGolfCourse/Wind/MPC_Wind.MPC_Wind");

    /** Object path of the physical material for a surface name, such as "Rough" for PM_Rough. */
    inline FString SurfacePhysicalMaterialPath(const FString& SurfaceName)
    {
        return FString::Printf(TEXT("/OpenGolfCourse/Surfaces/PM_%s.PM_%s"), *SurfaceName, *SurfaceName);
    }
}
