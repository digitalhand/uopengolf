// SPDX-License-Identifier: MIT
#include "UOpenGolfHUD.h"
#include "OpenGolfSettings.h"
#include "UI/Common/HudStyle.h"
#include "BallPlacementComponent.h"
#include "OpenFairwayBall.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "UI/Common/HudLayers.h"
#include "UI/Hud/PlayModeBar.h"
#include "UI/Hud/RangeHud.h"
#include "UI/Wind/WindControl.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "UOpenGolfRange.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "OpenGolfFlagstickComponent.h"
#include "OpenGolfSharedAssets.h"
#include "OpenGolfWindIndicator.h"
#include "OpenGolfWindSubsystem.h"
#include "UI/Wind/WindDebug.h"

DEFINE_LOG_CATEGORY_STATIC(LogUOpenGolfHUD, Log, All);

namespace
{
    TAutoConsoleVariable<int32> CVarWindDebug(TEXT("uopengolf.WindDebug"), 0,
        TEXT("1 shows the wind against the Beaufort scale, the wind at grass, flag and crown height, and the flag's measured droop and flap rate."),
        ECVF_Default);
} // namespace

void AUOpenGolfHUD::BeginPlay()
{
    Super::BeginPlay();
    RefreshTheme();
}

void AUOpenGolfHUD::RefreshTheme()
{
    if (auto* Viewport = GetWorld()->GetGameViewport())
        for (TSharedPtr<SWidget>* Control : {&Widget, &PlayBar, &WindControl})
        {
            if (Control->IsValid()) Viewport->RemoveViewportWidgetContent(Control->ToSharedRef());
            Control->Reset();
        }
    WindWidget = nullptr;
    if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
    {
        AUOpenGolfPlayerController* Controller = Cast<AUOpenGolfPlayerController>(GetOwningPlayerController());
        UOpenGolfWindIndicator* Indicator = nullptr;
        TSharedPtr<SWidget> WindContent;
        if (UClass* WindClass = UOpenGolfSharedAssets::Get<UClass>(this, WindWidgetClass.ToSoftObjectPath()))
        {
            WindWidget = CreateWidget<UUserWidget>(Controller, WindClass);
            if (WindWidget)
            {
                WindContent = WindWidget->TakeWidget();
                Indicator = Cast<UOpenGolfWindIndicator>(WindWidget->WidgetTree->FindWidget(TEXT("WindIndicator")));
            }
        }
        else
        {
            // check_package_start.py fails a package on this line: the asset was left out of the cook.
            UE_LOG(LogUOpenGolfHUD, Error, TEXT("Wind indicator widget %s did not load; the wind HUD is hidden."), *WindWidgetClass.ToString());
        }
        ensureMsgf(Indicator, TEXT("The range wind Widget Blueprint must contain WindIndicator."));
        Widget = SNew(SRangeHud).Controller(Controller).WindIndicator(Indicator).WindContent(WindContent);
        // Below the test-shot panel, which hides this HUD while it is open.
        Viewport->AddViewportWidgetContent(Widget.ToSharedRef(), HudLayers::ShotHud);
        // Their controls take clicks, so they sit over the shot HUD but under the test-shot panel.
        PlayBar = SNew(SPlayModeBar).Controller(Controller);
        Viewport->AddViewportWidgetContent(PlayBar.ToSharedRef(), HudLayers::Controls);
        WindControl = SNew(SWindControl).Controller(Controller).WindIndicator(Indicator);
        Viewport->AddViewportWidgetContent(WindControl.ToSharedRef(), HudLayers::Controls);
    }
}

void AUOpenGolfHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (Widget.IsValid())
    {
        if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
        {
            Viewport->RemoveViewportWidgetContent(Widget.ToSharedRef());
        }
        Widget.Reset();
    }
    for (TSharedPtr<SWidget>* Control : {&PlayBar, &WindControl})
    {
        if (!Control->IsValid())
            continue;
        if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
            Viewport->RemoveViewportWidgetContent(Control->ToSharedRef());
        Control->Reset();
    }
    WindWidget = nullptr;
    Super::EndPlay(EndPlayReason);
}

FString AUOpenGolfHUD::GetFlagDistanceLabel(const AUOpenGolfGameMode& Mode, const AUOpenGolfPlayerController& Player) const
{
    const AOpenFairwayBall* Ball = Mode.GetBall();
    if (!Ball)
        return {};
    if (!Mode.IsCourseRound() && Player.IsPlacingBall())
    {
        FHitResult Ground;
        if (!Player.GetBallPlacement()->GetPreview(Ground) || !Mode.HasCupInPlayFrom(Ground.ImpactPoint))
            return {};
        const bool bOnGreen = Ball->ResolveSurface(Ground.GetComponent(), Ground.PhysMaterial.Get()) == EOpenFairwaySurface::Green;
        return GolfSettings::RoundDistance(Mode.DistanceToCupFromM(Ground.ImpactPoint), GolfSettings::ShortOnGreen(bOnGreen));
    }
    if ((!Mode.IsCourseRound() && !Mode.IsPractice()) || !Mode.HasCupInPlay())
        return {};
    return Ball->IsHoled() ? TEXT("In") : GolfSettings::RoundDistance(Mode.GetDistanceToCupM(), GolfSettings::ShortOnGreen(Ball->GetResult().Surface == EOpenFairwaySurface::Green));
}

void AUOpenGolfHUD::DrawHUD()
{
    Super::DrawHUD();
    const auto* PlayMode = GetWorld()->GetAuthGameMode<AUOpenGolfGameMode>();
    const auto* Player = Cast<AUOpenGolfPlayerController>(GetOwningPlayerController());
    if (Canvas && GEngine && bShowHUD && Player && !Player->IsMainMenuOpen() &&
        PlayMode && PlayMode->GetRange() && PlayMode->GetRange()->GetFlagstick())
    {
        const auto* Flag = PlayMode->GetRange()->GetFlagstick();
        FVector2D Screen;
        const FVector Anchor = Flag->GetComponentTransform().TransformPosition(FVector(0, 0, UOpenGolfFlagstickComponent::PoleHeightCm + 30));
        if (Player->ProjectWorldLocationToScreen(Anchor, Screen) && Screen.X >= 0 && Screen.X < Canvas->ClipX && Screen.Y >= 0 && Screen.Y < Canvas->ClipY)
        {
            const FString Label = GetFlagDistanceLabel(*PlayMode, *Player);
            if (!Label.IsEmpty())
            {
                float Width, Height;
                const float Scale = FMath::Max(1.0f, Canvas->ClipY / 1080.0f);
                GetTextSize(Label, Width, Height, GEngine->GetMediumFont(), Scale);
                DrawRect(HudStyle::TileColor(), Screen.X - Width / 2 - 6, Screen.Y - Height - 4, Width + 12, Height + 8);
                DrawText(Label, HudStyle::TextColor(), Screen.X - Width / 2, Screen.Y - Height, GEngine->GetMediumFont(), Scale);
            }
        }
    }
    if (CVarWindDebug.GetValueOnGameThread() == 0 || !Canvas || !GEngine)
        return;
    const UWorld* World = GetWorld();
    const UOpenGolfWindSubsystem* Wind = World ? World->GetSubsystem<UOpenGolfWindSubsystem>() : nullptr;
    if (!Wind)
        return;
    WindDebug::FInput Input;
    Input.WindMps = Wind->GetWindMps();
    Input.ReferenceHeightM = Wind->GetReferenceHeightM();
    Input.RoughnessM = Wind->GetRoughnessM();
    const AUOpenGolfGameMode* Mode = World->GetAuthGameMode<AUOpenGolfGameMode>();
    const AUOpenGolfRange* Range = Mode ? Mode->GetRange() : nullptr;
    if (const UOpenGolfFlagstickComponent* Flag = Range ? Range->GetFlagstick() : nullptr)
    {
        Input.bHasFlag = true;
        Input.FlagDroopDeg = Flag->GetMotion().DroopDeg;
        Input.FlagFlapHz = Flag->GetMotion().FlapHz;
    }
    // Left edge, below the top tiles; the canvas draws under the Slate HUD.
    UFont* Font = GEngine->GetMediumFont();
    const float Scale = FMath::Max(1.0f, Canvas->ClipY / 1080.0f);
    float Y = Canvas->ClipY * 0.3f;
    for (const FString& Line : WindDebug::Lines(Input))
    {
        DrawText(Line, FLinearColor::White, 24.0f, Y, Font, Scale);
        Y += Font->GetMaxCharHeight() * Scale * 1.2f;
    }
}
