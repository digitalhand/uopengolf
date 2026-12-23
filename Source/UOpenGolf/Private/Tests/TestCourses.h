// SPDX-License-Identifier: MIT
// The courses tests play a round of without level travel.
#pragma once

#include "GolfCourseDefinition.h"
#include "UObject/Package.h"
#include "UOpenGolfRange.h"

namespace TestCourses
{
    /** Hunter Ranch's definition, from the HunterRanch course plugin; its map is TestMaps::HunterRanch. */
    inline const TCHAR* const HunterPath = TEXT("/HunterRanch/Course/DA_HunterRanch.DA_HunterRanch");

    /** Loads Hunter Ranch's definition (its map is never loaded); null when the plugin's content is missing. */
    inline const UGolfCourseDefinition* LoadHunter() { return LoadObject<UGolfCourseDefinition>(nullptr, HunterPath); }

    /**
     * A single-hole course with no layout, so it plays the open map's own range tee and cup (UGolfCourseDefinition::
     * Layout): a course round on any map without travelling to a course's map. Made once and kept for the session.
     */
    inline const UGolfCourseDefinition* RangeHole()
    {
        static UGolfCourseDefinition* Course = nullptr;
        if (!Course)
        {
            Course = NewObject<UGolfCourseDefinition>(GetTransientPackage(), TEXT("DA_TestRangeHole"), RF_Transient);
            Course->AddToRoot();
            Course->DisplayName = FText::FromString(TEXT("Test Hole"));
            Course->Holes = 1;
            Course->Par = AUOpenGolfRange::Par;
            Course->LengthM = AUOpenGolfRange::HoleDistanceM;
        }
        return Course;
    }
} // namespace TestCourses
