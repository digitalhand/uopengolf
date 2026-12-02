// SPDX-License-Identifier: MIT
#pragma once
#include "GameFramework/GameUserSettings.h"
#include "OpenGolfGameUserSettings.generated.h"

UENUM()
enum class EOpenGolfUpscaling : uint8
{
    TSR,
    DLSSQuality,
    DLAA
};

USTRUCT()
struct FOpenGolfVideoFeatures
{
    GENERATED_BODY()

    UPROPERTY()
    EOpenGolfUpscaling Upscaling = EOpenGolfUpscaling::TSR;
    UPROPERTY()
    bool bEnhancedTSR = false;
    UPROPERTY()
    bool bLumen = false;
    UPROPERTY()
    bool bLumenReflections = false;
    UPROPERTY()
    bool bHardwareTracing = false;

    bool operator==(const FOpenGolfVideoFeatures&) const = default;
};

/**
 * Game user settings with a render resolution for desktop-sized window modes (borderless, and
 * fullscreen where the window system cannot switch modes). The engine's desired screen size
 * derives the resolution scale from it, both when applied and when settings load.
 */
UCLASS()
class UOPENGOLF_API UOpenGolfGameUserSettings : public UGameUserSettings
{
    GENERATED_BODY()
public:
    void ValidateSettings() override;
    void ApplyNonResolutionSettings() override;
    void ApplyUpscaling();
    FOpenGolfVideoFeatures GetVideoFeatures() const { return VideoFeatures; }
    void SetVideoFeatures(const FOpenGolfVideoFeatures& Features) { VideoFeatures = Features; }
    static bool SupportsUpscaling(EOpenGolfUpscaling Mode);
    EOpenGolfUpscaling GetActiveUpscaling() const;
    static bool SupportsLumen();
    static bool SupportsHardwareTracing();
    static bool IsLumenActive();
    static bool AreLumenReflectionsActive();
    static bool IsHardwareTracingActive();
    bool CanUseHDR() const;
    /** Why HDR cannot be turned on, for the menu: on Linux it needs Wayland HDR for the display. */
    static const TCHAR* GetHDRUnavailableReason();
    bool IsHDROutputActive() const;
    int32 GetHDRDisplayPeakNits() const;
    static int32 ResolveHDRPeakNits(int32 RequestedNits, int32 DisplayPeakNits);
    void ApplyHDR(bool bEnabled, int32 PeakNits, int32 SceneNits, int32 UINits, bool bSeparateUI);

    /** Render at Size inside the desktop-sized window; the GPU scales the result to the display. */
    void SetRenderResolution(FIntPoint Size);
    /** Render at the window size again; the resolution scale is then set directly. */
    void ClearRenderResolution();
    bool UsesRenderResolution() const { return bUseDesiredScreenHeight; }
    /** The render resolution in use, otherwise the screen resolution. */
    FIntPoint GetRenderResolution() const;

private:
    UPROPERTY(Config)
    FOpenGolfVideoFeatures VideoFeatures;

    EOpenGolfUpscaling ActiveUpscaling = EOpenGolfUpscaling::TSR;
};
