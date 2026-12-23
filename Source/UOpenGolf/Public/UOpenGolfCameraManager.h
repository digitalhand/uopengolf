// SPDX-License-Identifier: MIT
#pragma once

#include "Camera/PlayerCameraManager.h"
#include "UOpenGolfCameraManager.generated.h"

/**
 * Keeps every view above the terrain, whatever camera it comes from: a final view under the ground, or closer to it than
 * MinClearanceCm, is raised straight up. Cameras that follow play keep a larger distance of their own.
 */
UCLASS()
class UOPENGOLF_API AUOpenGolfCameraManager : public APlayerCameraManager
{
    GENERATED_BODY()

public:
    /** Small enough for a deliberate close-up at ground level. */
    static constexpr double MinClearanceCm = 10.0;

protected:
    virtual void DoUpdateCamera(float DeltaTime) override;
};
