// SPDX-License-Identifier: MIT
#include "Course/CourseLoadProgress.h"
#include "AssetCompilingManager.h"
#include "Engine/Engine.h"
#include "IAssetCompilingManager.h"

namespace CourseLoad
{
    float Weight(ECourseLoadStage Stage)
    {
        switch (Stage)
        {
        case ECourseLoadStage::Map: return 0.5f;
        // The other half, shared by the stages after the level.
        case ECourseLoadStage::Hole:
        case ECourseLoadStage::Assets:
        case ECourseLoadStage::Turf:
        case ECourseLoadStage::Shaders:
        case ECourseLoadStage::Textures:
        case ECourseLoadStage::HoleMap: return 0.5f / (StageCount - 1);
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
        // A hole's squares take a few seconds on the workers; a slow machine starts with the rest still coming.
        case ECourseLoadStage::Turf: return 12.0;
        case ECourseLoadStage::Shaders: return 8.0;
        // An over-budget streaming pool always wants more, so this one is short.
        case ECourseLoadStage::Textures: return 4.0;
        // Past AUOpenGolfRange::HoleMapReadyTimeoutS, so a scene that never settles still gets its interim map.
        case ECourseLoadStage::HoleMap: return 12.0;
        default: return PostLoadCapS;
        }
    }

    FText StageName(ECourseLoadStage Stage, int32 HoleNumber)
    {
        switch (Stage)
        {
        case ECourseLoadStage::Map: return NSLOCTEXT("CourseLoading", "Map", "Loading the course");
        case ECourseLoadStage::Hole: return FText::Format(NSLOCTEXT("CourseLoading", "Hole", "Setting up hole {0}"), FText::AsNumber(HoleNumber));
        case ECourseLoadStage::Assets: return NSLOCTEXT("CourseLoading", "Assets", "Loading course assets");
        case ECourseLoadStage::Turf: return NSLOCTEXT("CourseLoading", "Turf", "Placing the grass");
        case ECourseLoadStage::Shaders: return NSLOCTEXT("CourseLoading", "Shaders", "Preparing shaders");
        case ECourseLoadStage::Textures: return NSLOCTEXT("CourseLoading", "Textures", "Streaming textures");
        case ECourseLoadStage::HoleMap: return NSLOCTEXT("CourseLoading", "HoleMap", "Drawing the hole map");
        default: return NSLOCTEXT("CourseLoading", "Ready", "Ready");
        }
    }

    FText StatusText(ECourseLoadStage Stage, int32 HoleNumber)
    {
        if (Stage == ECourseLoadStage::Done)
            return StageName(Stage, HoleNumber);
        return FText::Format(NSLOCTEXT("CourseLoading", "Working", "{0}…"), StageName(Stage, HoleNumber));
    }

    FText StatusText(ECourseLoadStage Stage, int32 HoleNumber, const FText& Preparing)
    {
        if (Preparing.IsEmpty() || Stage == ECourseLoadStage::Done)
            return StatusText(Stage, HoleNumber);
        // The shaders stage waits on just what the engine lists, so the list is its whole line; naming the stage as well
        // would read "Preparing shaders. Preparing Shaders …".
        if (Stage == ECourseLoadStage::Shaders)
            return FText::Format(NSLOCTEXT("CourseLoading", "PreparingOnly", "Preparing {0}."), Preparing);
        return FText::Format(NSLOCTEXT("CourseLoading", "Preparing", "{0}. Preparing {1}."), StageName(Stage, HoleNumber), Preparing);
    }

    FText ListText(TConstArrayView<FText> Items)
    {
        switch (Items.Num())
        {
        case 0: return FText::GetEmpty();
        case 1: return Items[0];
        case 2: return FText::Format(NSLOCTEXT("CourseLoading", "ListTwo", "{0} and {1}"), Items[0], Items[1]);
        default:
        {
            FText Head = Items[0];
            for (int32 Index = 1; Index < Items.Num() - 1; ++Index)
                Head = FText::Format(NSLOCTEXT("CourseLoading", "ListMiddle", "{0}, {1}"), Head, Items[Index]);
            return FText::Format(NSLOCTEXT("CourseLoading", "ListLast", "{0}, and {1}"), Head, Items.Last());
        }
        }
    }

    FText EnginePreparing(uint64& KindsMask, const FText& Previous)
    {
        // The managers the engine's own corner text walks, in its order; at most 64 kinds are told apart.
        const TArrayView<IAssetCompilingManager* const> Managers = FAssetCompilingManager::Get().GetRegisteredManagers();
        const int32 Count = FMath::Min(Managers.Num(), 64);
        uint64 Mask = 0;
        for (int32 Index = 0; Index < Count; ++Index)
            if (Managers[Index]->GetNumRemainingAssets() > 0)
                Mask |= uint64(1) << Index;
        if (Mask == KindsMask)
            return Previous;
        KindsMask = Mask;
        TArray<FText, TInlineAllocator<8>> Kinds;
        for (int32 Index = 0; Index < Count; ++Index)
            if (Mask & (uint64(1) << Index))
                // The plural form, as the engine shows it ("Static Meshes").
                Kinds.Add(FText::Format(Managers[Index]->GetAssetNameFormat(), FText::AsNumber(100)));
        return ListText(Kinds);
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

namespace
{
    int32 ScreenMessageHolds = 0;
    bool bScreenMessagesBeforeHold = true;
} // namespace

void CourseLoad::HoldScreenMessages()
{
    check(IsInGameThread());
    if (ScreenMessageHolds++ == 0)
    {
        bScreenMessagesBeforeHold = GAreScreenMessagesEnabled;
        GAreScreenMessagesEnabled = false;
    }
}

void CourseLoad::ReleaseScreenMessages()
{
    check(IsInGameThread());
    if (ensure(ScreenMessageHolds > 0) && --ScreenMessageHolds == 0)
        GAreScreenMessagesEnabled = bScreenMessagesBeforeHold;
}
