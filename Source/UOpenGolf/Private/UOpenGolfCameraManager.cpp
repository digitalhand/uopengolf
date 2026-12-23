// SPDX-License-Identifier: MIT
#include "UOpenGolfCameraManager.h"

#include "Engine/World.h"
#include "OpenGolfTerrain.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfRange.h"

void AUOpenGolfCameraManager::DoUpdateCamera(float DeltaTime)
{
    Super::DoUpdateCamera(DeltaTime);
    const auto* Mode = GetWorld()->GetAuthGameMode<AUOpenGolfGameMode>();
    const AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
    if (!Range || !IsValid(Range->Terrain))
        return;
    FMinimalViewInfo View = GetCameraCacheView();
    const FVector Raised = Range->Terrain->KeepAbove(View.Location, MinClearanceCm);
    if (Raised.Z > View.Location.Z)
    {
        View.Location = Raised;
        FillCameraCache(View);
    }
}
