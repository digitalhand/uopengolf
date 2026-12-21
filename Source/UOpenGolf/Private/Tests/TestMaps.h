// SPDX-License-Identifier: MIT
// The maps tests load. Change a map's path here, in Config/DefaultEngine.ini and in Config/DefaultGame.ini together.
#pragma once

#include "CoreMinimal.h"

namespace TestMaps
{
    /**
     * The startup and Training map: GameDefaultMap and EditorStartupMap in Config/DefaultEngine.ini. The practice range
     * of Club Campestre San Jose (Plugins/TrainingRange, Docs/CourseDesign/training_range.md).
     */
    inline const TCHAR* const Range = TEXT("/TrainingRange/Course/L_TrainingRange");

    /** The bundled Savanna Range course's map: one par 4 with a pond, trees and spline boundaries. */
    inline const TCHAR* const SavannaRange = TEXT("/Game/UOpenGolf/Maps/L_SavannaRange");

    /** Hunter Ranch's course map, from the HunterRanch course plugin (Plugins/OpenGolfCourse/Scripts/build_course.py). */
    inline const TCHAR* const HunterRanch = TEXT("/HunterRanch/Course/L_HunterRanch");
} // namespace TestMaps
