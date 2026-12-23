// SPDX-License-Identifier: MIT
#include "OpenGolfBoundaryEditorSubsystem.h"
#include "OpenGolfSurfaceBoundary.h"
#include "OpenGolfTerrain.h"
#include "OpenGolfWaterBody.h"
#include "Components/SplineComponent.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "OpenGolfBoundaries"

namespace OpenGolfBoundaryEditorDetail
{
    /** A regeneration that has not reported back by then is given up, so edits regenerate again. A full grass bake
     * gives up after 300 s (ApplyCourseGrass.BAKE_TIMEOUT_S) and reports first. */
    constexpr double WatchdogSeconds = 360;

    UWorld* EditorWorld()
    {
        return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
    }

    bool InEditorWorld(const UObject* Object)
    {
        const UWorld* World = Object ? Object->GetWorld() : nullptr;
        return World && World->WorldType == EWorldType::Editor && World == EditorWorld();
    }

    /** Headless runs (-unattended) regenerate only when asked, unless -OpenGolfAutoBoundaries says otherwise. */
    bool AutomaticAllowed()
    {
        return !IsRunningCommandlet() && (!FApp::IsUnattended() || FParse::Param(FCommandLine::Get(), TEXT("OpenGolfAutoBoundaries")));
    }
}

void UOpenGolfBoundaryEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UOpenGolfBoundaryEditorSubsystem::Tick), 0.1f);
    EditedHandle = AOpenGolfSurfaceBoundary::OnBoundaryEdited.AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnBoundaryEdited);
    RebuildHandle = AOpenGolfSurfaceBoundary::OnRebuildRequested.AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnRebuildRequested);
    WaterHandle = AOpenGolfWaterBody::OnWaterEdited.AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnWaterEdited);
    if (GEngine)
    {
        AddedHandle = GEngine->OnLevelActorAdded().AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnActorAddedOrDeleted);
        DeletedHandle = GEngine->OnLevelActorDeleted().AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnActorAddedOrDeleted);
    }
    PropertyHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnObjectPropertyChanged);
    MapOpenedHandle = FEditorDelegates::OnMapOpened.AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnMapOpened);
    SavedHandle = FEditorDelegates::PostSaveWorldWithContext.AddUObject(this, &UOpenGolfBoundaryEditorSubsystem::OnPostSaveWorld);
    if (GEditor)
        GEditor->RegisterForUndo(this);
}

void UOpenGolfBoundaryEditorSubsystem::Deinitialize()
{
    FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
    AOpenGolfSurfaceBoundary::OnBoundaryEdited.Remove(EditedHandle);
    AOpenGolfSurfaceBoundary::OnRebuildRequested.Remove(RebuildHandle);
    AOpenGolfWaterBody::OnWaterEdited.Remove(WaterHandle);
    if (GEngine)
    {
        GEngine->OnLevelActorAdded().Remove(AddedHandle);
        GEngine->OnLevelActorDeleted().Remove(DeletedHandle);
    }
    FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyHandle);
    FEditorDelegates::OnMapOpened.Remove(MapOpenedHandle);
    FEditorDelegates::PostSaveWorldWithContext.Remove(SavedHandle);
    if (GEditor)
        GEditor->UnregisterForUndo(this);
    Super::Deinitialize();
}

void UOpenGolfBoundaryEditorSubsystem::RequestCheck(bool bFull)
{
    bPending = true;
    bExplicitPending = true;
    bFullPending |= bFull;
    DueTime = FPlatformTime::Seconds() + GetDefault<UOpenGolfBoundarySettings>()->DelaySeconds;
}

void UOpenGolfBoundaryEditorSubsystem::RegenerationStarted(const FString& What)
{
    bRunning = true;
    RunStarted = FPlatformTime::Seconds();
    Notify(FText::Format(LOCTEXT("Regenerating", "Regenerating the turf: {0}"), FText::FromString(What)), SNotificationItem::CS_Pending, false);
}

void UOpenGolfBoundaryEditorSubsystem::RegenerationFinished(bool bSucceeded, const FString& Message, const FString& BuiltFingerprint, bool bUnsaved)
{
    bRunning = false;
    if (bSucceeded)
    {
        FailedFingerprint.Reset();
        bUnsavedRegeneration |= bUnsaved;
        UE_LOG(LogTemp, Display, TEXT("OPEN_GOLF_BOUNDARY_REGENERATED %s %s"), *BuiltFingerprint, *Message);
        Notify(FText::FromString(Message), SNotificationItem::CS_Success, true);
    }
    else
    {
        FailedFingerprint = AOpenGolfSurfaceBoundary::StateFingerprint(OpenGolfBoundaryEditorDetail::EditorWorld());
        UE_LOG(LogTemp, Error, TEXT("OPEN_GOLF_BOUNDARY_REGENERATION_FAILED %s"), *Message);
        Notify(FText::Format(LOCTEXT("Failed", "Turf not regenerated: {0}"), FText::FromString(Message)), SNotificationItem::CS_Fail, true);
    }
    // Edits made while it ran are picked up now; the state check keeps this from running again for nothing.
    bPending = true;
    DueTime = FPlatformTime::Seconds() + GetDefault<UOpenGolfBoundarySettings>()->DelaySeconds;
}

AOpenGolfTerrainArea* UOpenGolfBoundaryEditorSubsystem::BoundaryArea(UWorld* World)
{
    if (!World)
        return nullptr;
    bool bBoundaries = false;
    for (TActorIterator<AOpenGolfSurfaceBoundary> It(World); It && !bBoundaries; ++It)
        bBoundaries = IsValid(*It) && !It->IsActorBeingDestroyed();
    if (!bBoundaries)
        return nullptr;
    for (TActorIterator<AOpenGolfTerrainArea> It(World); It; ++It)
        if (IsValid(*It) && It->Definition)
            return *It;
    return nullptr;
}

bool UOpenGolfBoundaryEditorSubsystem::IsStale(UWorld* World, FString* Why)
{
    const AOpenGolfTerrainArea* Area = BoundaryArea(World);
    if (!Area)
        return false;
    const FString Current = AOpenGolfSurfaceBoundary::StateFingerprint(World);
    FString Reason;
    if (Area->BoundaryStateFingerprint != Current)
        Reason = Area->BoundaryStateFingerprint.IsEmpty()
            ? TEXT("the turf was never drawn from these boundaries, or its last regeneration did not finish")
            : TEXT("a boundary changed");
    else if (Area->Definition->BoundaryStateFingerprint != Current)
        Reason = TEXT("the terrain definition was saved from other boundaries");
    if (Why)
        *Why = Reason;
    return !Reason.IsEmpty();
}

bool UOpenGolfBoundaryEditorSubsystem::IsTurfStale() const
{
    return IsStale(OpenGolfBoundaryEditorDetail::EditorWorld());
}

void UOpenGolfBoundaryEditorSubsystem::PostUndo(bool bSuccess)
{
    if (OpenGolfBoundaryEditorDetail::AutomaticAllowed())
    {
        bPending = true;
        DueTime = FPlatformTime::Seconds() + GetDefault<UOpenGolfBoundarySettings>()->DelaySeconds;
    }
}

void UOpenGolfBoundaryEditorSubsystem::PostRedo(bool bSuccess)
{
    PostUndo(bSuccess);
}

void UOpenGolfBoundaryEditorSubsystem::OnBoundaryEdited(AOpenGolfSurfaceBoundary* Boundary)
{
    OnTurfSourceEdited(Boundary);
}

void UOpenGolfBoundaryEditorSubsystem::OnRebuildRequested(AOpenGolfSurfaceBoundary* Boundary)
{
    if (OpenGolfBoundaryEditorDetail::InEditorWorld(Boundary))
        RequestCheck(true);
}

FString UOpenGolfBoundaryEditorSubsystem::GetRegenerationScript() const
{
    return RegenerationScript.IsEmpty() ? FString() : FPaths::ConvertRelativePathToFull(FPaths::ProjectPluginsDir() / RegenerationScript);
}

void UOpenGolfBoundaryEditorSubsystem::OnWaterEdited(AOpenGolfWaterBody* Water)
{
    OnTurfSourceEdited(Water);
}

void UOpenGolfBoundaryEditorSubsystem::OnTurfSourceEdited(const AActor* Actor)
{
    if (OpenGolfBoundaryEditorDetail::AutomaticAllowed() && OpenGolfBoundaryEditorDetail::InEditorWorld(Actor))
    {
        bPending = true;
        DueTime = FPlatformTime::Seconds() + GetDefault<UOpenGolfBoundarySettings>()->DelaySeconds;
    }
}

void UOpenGolfBoundaryEditorSubsystem::OnActorAddedOrDeleted(AActor* Actor)
{
    if (Cast<AOpenGolfSurfaceBoundary>(Actor) || Cast<AOpenGolfWaterBody>(Actor))
        OnTurfSourceEdited(Actor);
}

void UOpenGolfBoundaryEditorSubsystem::OnObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& Event)
{
    // The actors' own settings arrive through OnBoundaryEdited and OnWaterEdited; this catches their splines' Details panel.
    if (Event.ChangeType == EPropertyChangeType::Interactive)
        return;
    if (const auto* Spline = Cast<USplineComponent>(Object))
        if (const AActor* Owner = Spline->GetOwner(); Cast<AOpenGolfSurfaceBoundary>(Owner) || Cast<AOpenGolfWaterBody>(Owner))
            OnTurfSourceEdited(Owner);
}

void UOpenGolfBoundaryEditorSubsystem::OnMapOpened(const FString& Filename, bool bAsTemplate)
{
    // A map saved without its terrain definition, or the other way round, regenerates on opening.
    if (OpenGolfBoundaryEditorDetail::AutomaticAllowed())
    {
        bPending = true;
        DueTime = FPlatformTime::Seconds() + 1.0;
    }
    bUnsavedRegeneration = false;
    FailedFingerprint.Reset();
}

void UOpenGolfBoundaryEditorSubsystem::OnPostSaveWorld(UWorld* World, FObjectPostSaveContext Context)
{
    if (Context.SaveSucceeded() && World && World == OpenGolfBoundaryEditorDetail::EditorWorld() && bUnsavedRegeneration && BoundaryArea(World))
    {
        // Saving packages from inside the level save is not safe: commit on the next tick.
        bUnsavedRegeneration = false;
        bCommitPending = true;
    }
}

bool UOpenGolfBoundaryEditorSubsystem::Blocked() const
{
    if (!GEditor || GEditor->PlayWorld || GEditor->IsPlaySessionInProgress() || GEditor->IsTransactionActive() || GUndo || UE::IsSavingPackage() ||
        IsGarbageCollecting())
        return true;
    // A drag in the viewport is still under way.
    return FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPressedMouseButtons().Num() > 0;
}

bool UOpenGolfBoundaryEditorSubsystem::Tick(float DeltaSeconds)
{
    using namespace OpenGolfBoundaryEditorDetail;
    const double Now = FPlatformTime::Seconds();
    if (bRunning)
    {
        if (Now - RunStarted > WatchdogSeconds)
            RegenerationFinished(false, TEXT("the regeneration did not report back within 6 minutes; see the Output Log"), FString(), false);
        return true;
    }
    if (bCommitPending && !Blocked())
    {
        bCommitPending = false;
        UWorld* World = EditorWorld();
        const FString Script = GetRegenerationScript();
        if (World && !Script.IsEmpty())
            GEditor->Exec(World, *FString::Printf(TEXT("py \"%s\" --saved"), *Script));
    }
    if (!bPending || Now < DueTime)
        return true;
    if (Blocked())
    {
        DueTime = Now + 0.25;
        return true;
    }
    const bool bFull = bFullPending, bExplicit = bExplicitPending;
    bPending = bFullPending = bExplicitPending = false;
    UWorld* World = EditorWorld();
    if (!BoundaryArea(World))
        return true;
    if (!bFull)
    {
        FString Why;
        if (!IsStale(World, &Why))
            return true;
        if (!bExplicit && !GetDefault<UOpenGolfBoundarySettings>()->bAutoRegenerate)
        {
            UE_LOG(LogTemp, Warning, TEXT("The turf is out of date (%s); automatic regeneration is off, so select Rebuild Training Surfaces."), *Why);
            return true;
        }
        if (!bExplicit && AOpenGolfSurfaceBoundary::StateFingerprint(World) == FailedFingerprint)
            return true;
        UE_LOG(LogTemp, Display, TEXT("The turf regenerates: %s."), *Why);
    }
    Run(World, bFull);
    return true;
}

void UOpenGolfBoundaryEditorSubsystem::Run(UWorld* World, bool bFull)
{
    using namespace OpenGolfBoundaryEditorDetail;
    const FString Script = GetRegenerationScript();
    if (Script.IsEmpty())
    {
        RegenerationFinished(false, TEXT("the project names no regeneration script (RegenerationScript in DefaultEditor.ini)"), FString(), false);
        return;
    }
    // The script reports back through RegenerationStarted and RegenerationFinished; it may finish before Exec returns.
    if (!GEditor->Exec(World, *FString::Printf(TEXT("py \"%s\" %s"), *Script, bFull ? TEXT("") : TEXT("--auto"))))
        RegenerationFinished(false, FString::Printf(TEXT("Python could not run %s; enable the Python Editor Script Plugin"),
            *FPaths::GetCleanFilename(Script)), FString(), false);
}

void UOpenGolfBoundaryEditorSubsystem::Notify(const FText& Text, int32 State, bool bDone)
{
    if (!FSlateApplication::IsInitialized() || FApp::IsUnattended())
        return;
    TSharedPtr<SNotificationItem> Item = Notification.Pin();
    if (!Item)
    {
        FNotificationInfo Info(Text);
        Info.bFireAndForget = false;
        Info.bUseThrobber = true;
        Info.ExpireDuration = 4.0f;
        Info.FadeOutDuration = 1.0f;
        Item = FSlateNotificationManager::Get().AddNotification(Info);
        Notification = Item;
    }
    if (!Item)
        return;
    Item->SetText(Text);
    Item->SetCompletionState(static_cast<SNotificationItem::ECompletionState>(State));
    if (bDone)
    {
        Item->ExpireAndFadeout();
        Notification.Reset();
    }
}

#undef LOCTEXT_NAMESPACE
