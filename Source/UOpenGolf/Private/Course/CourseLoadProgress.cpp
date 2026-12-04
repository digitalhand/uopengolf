// SPDX-License-Identifier: MIT
#include "Course/CourseLoadProgress.h"

namespace CourseLoad
{
    float Weight(ECourseLoadStage Stage)
    {
        switch (Stage)
        {
        case ECourseLoadStage::Map: return 0.5f;
        case ECourseLoadStage::Hole:
        case ECourseLoadStage::Assets:
        case ECourseLoadStage::Shaders:
        case ECourseLoadStage::Textures:
        case ECourseLoadStage::HoleMap: return 0.1f;
        default: return 0.0f;
        }
    }

    float FractionBefore(ECourseLoadStage Stage)
    {
        if (Stage == ECourseLoadStage::Done)
            return 1.0f;
        float Fraction = 0.0f;
        for (int32 Index = 0; Index < static_cast<int32>(Stage); ++Index)
            Fraction += Weight(static_cast<ECourseLoadStage>(Index));
        return Fraction;
    }

    double StageTimeoutS(ECourseLoadStage Stage)
    {
        switch (Stage)
        {
        case ECourseLoadStage::Hole: return 10.0;
        case ECourseLoadStage::Assets: return 8.0;
        case ECourseLoadStage::Shaders: return 8.0;
        // An over-budget streaming pool always wants more, so this one is short.
        case ECourseLoadStage::Textures: return 4.0;
        // Past AUOpenGolfRange::HoleMapReadyTimeoutS, so a scene that never settles still gets its interim map.
        case ECourseLoadStage::HoleMap: return 12.0;
        default: return PostLoadCapS;
        }
    }

    FText StatusText(ECourseLoadStage Stage, int32 HoleNumber)
    {
        switch (Stage)
        {
        case ECourseLoadStage::Map: return NSLOCTEXT("CourseLoading", "Map", "Loading the course…");
        case ECourseLoadStage::Hole: return FText::Format(NSLOCTEXT("CourseLoading", "Hole", "Setting up hole {0}…"), FText::AsNumber(HoleNumber));
        case ECourseLoadStage::Assets: return NSLOCTEXT("CourseLoading", "Assets", "Loading course assets…");
        case ECourseLoadStage::Shaders: return NSLOCTEXT("CourseLoading", "Shaders", "Preparing shaders…");
        case ECourseLoadStage::Textures: return NSLOCTEXT("CourseLoading", "Textures", "Streaming textures…");
        case ECourseLoadStage::HoleMap: return NSLOCTEXT("CourseLoading", "HoleMap", "Drawing the hole map…");
        default: return NSLOCTEXT("CourseLoading", "Ready", "Ready");
        }
    }

    FText StepText(ECourseLoadStage Stage)
    {
        if (Stage == ECourseLoadStage::Done)
            return FText::GetEmpty();
        return FText::Format(NSLOCTEXT("CourseLoading", "Step", "{0} of {1}"), FText::AsNumber(static_cast<int32>(Stage) + 1), FText::AsNumber(StageCount));
    }

    FText MonitorText(ELaunchMonitorConnectionState State)
    {
        switch (State)
        {
        case ELaunchMonitorConnectionState::Ready: return NSLOCTEXT("CourseLoading", "MonitorReady", "Launch monitor ready");
        case ELaunchMonitorConnectionState::Connected: return NSLOCTEXT("CourseLoading", "MonitorConnected", "Launch monitor connected");
        case ELaunchMonitorConnectionState::Connecting: return NSLOCTEXT("CourseLoading", "MonitorConnecting", "Connecting to the launch monitor…");
        case ELaunchMonitorConnectionState::Scanning: return NSLOCTEXT("CourseLoading", "MonitorScanning", "Looking for the launch monitor…");
        default: return NSLOCTEXT("CourseLoading", "MonitorOff", "Launch monitor not connected");
        }
    }
} // namespace CourseLoad
