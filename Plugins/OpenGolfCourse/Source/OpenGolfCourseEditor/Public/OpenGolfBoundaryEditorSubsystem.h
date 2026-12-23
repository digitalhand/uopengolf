// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "EditorSubsystem.h"
#include "EditorUndoClient.h"
#include "Engine/DeveloperSettings.h"
#include "Containers/Ticker.h"
#include "UObject/ObjectSaveContext.h"
#include "OpenGolfBoundaryEditorSubsystem.generated.h"

class AActor;
class AOpenGolfSurfaceBoundary;
class AOpenGolfTerrainArea;
class AOpenGolfWaterBody;
class SNotificationItem;
class UWorld;
struct FPropertyChangedEvent;

/** Editor Preferences > Plugins > Open Golf Boundaries: how the turf follows boundary edits. */
UCLASS(config = EditorPerProjectUserSettings, meta = (DisplayName = "Open Golf Boundaries"))
class OPENGOLFCOURSEEDITOR_API UOpenGolfBoundarySettings : public UDeveloperSettings
{
    GENERATED_BODY()
public:
    /** Regenerate the turf whenever a boundary edit ends. Off, only Rebuild Training Surfaces does. */
    UPROPERTY(config, EditAnywhere, Category = "Regeneration")
    bool bAutoRegenerate = true;

    /** How long after the last edit the turf regenerates, so a run of quick edits regenerates once. */
    UPROPERTY(config, EditAnywhere, Category = "Regeneration", meta = (ClampMin = "0.1", ClampMax = "10", Units = "s"))
    float DelaySeconds = 0.75f;

    virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
};

/**
 * Keeps the open level's turf in step with its spline boundaries (AOpenGolfSurfaceBoundary) and the lake beds its water bodies
 * (AOpenGolfWaterBody) carve into the ground. Every finished edit (a moved,
 * turned or scaled boundary, a changed point, tangent or setting, a duplicate, paste or delete, an undo or redo, and
 * opening the map) asks for a check. Once no edit or transaction is under way, Play has stopped and the delay has
 * passed, the check compares the boundaries' state (AOpenGolfSurfaceBoundary::StateFingerprint) with the one the turf was
 * drawn from, and when they differ runs the regeneration script (RegenerationScript) with --auto, which reports back
 * through RegenerationStarted and RegenerationFinished. A failed regeneration is not retried until the boundaries change
 * again. Rebuild Training Surfaces on a boundary runs the script with no arguments, a full rebuild.
 *
 * A regeneration saves the ground meshes, terrain definition and turf textures it makes, and leaves the map for you to
 * save; the definition remembers which boundaries it was drawn from, so a map closed unsaved regenerates on opening.
 * Saving the map then runs the script with --saved, which removes generated folders nothing uses.
 */
UCLASS(Config = Editor)
class OPENGOLFCOURSEEDITOR_API UOpenGolfBoundaryEditorSubsystem : public UEditorSubsystem, public FEditorUndoClient
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Asks for a check after the delay. Full rebuilds everything, as Rebuild Training Surfaces does, even when nothing changed. */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Boundaries")
    void RequestCheck(bool bFull = false);

    /** TrainingSplines.py has started regenerating. */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Boundaries")
    void RegenerationStarted(const FString& What);

    /**
     * TrainingSplines.py has finished: the turf now matches BuiltFingerprint, or Message says why it failed. Unsaved
     * marks a regeneration that left the map unsaved, so the next map save removes the folders it replaced.
     */
    UFUNCTION(BlueprintCallable, Category = "OpenGolf|Boundaries")
    void RegenerationFinished(bool bSucceeded, const FString& Message, const FString& BuiltFingerprint, bool bUnsaved);

    UFUNCTION(BlueprintPure, Category = "OpenGolf|Boundaries")
    bool IsRegenerating() const { return bRunning; }

    /** The terrain area in World whose turf the boundaries draw, if World has any boundary. */
    static AOpenGolfTerrainArea* BoundaryArea(UWorld* World);

    /** Whether World's turf no longer matches its boundaries; Why says what differs. */
    static bool IsStale(UWorld* World, FString* Why = nullptr);

    /** Whether a check is waiting to run. */
    UFUNCTION(BlueprintPure, Category = "OpenGolf|Boundaries")
    bool IsCheckPending() const { return bPending; }

    /** Whether the turf in the editor's world no longer matches its boundaries. */
    UFUNCTION(BlueprintPure, Category = "OpenGolf|Boundaries")
    bool IsTurfStale() const;

    /** The full path of the regeneration script (RegenerationScript); empty when the project names none. */
    FString GetRegenerationScript() const;

    // FEditorUndoClient
    virtual void PostUndo(bool bSuccess) override;
    virtual void PostRedo(bool bSuccess) override;

private:
    /**
     * The Python script that redraws the turf from the boundaries, relative to the project's Plugins folder. This
     * plugin is shared by every course, so the project names it: DefaultEditor.ini, section
     * [/Script/OpenGolfCourseEditor.OpenGolfBoundaryEditorSubsystem].
     */
    UPROPERTY(Config)
    FString RegenerationScript;

    void OnBoundaryEdited(AOpenGolfSurfaceBoundary* Boundary);
    /** Rebuild Training Surfaces on a boundary in the editor's world: a full rebuild after the delay. */
    void OnRebuildRequested(AOpenGolfSurfaceBoundary* Boundary);
    void OnWaterEdited(AOpenGolfWaterBody* Water);
    /** Any finished edit of an actor the turf is drawn from: a check after the delay. */
    void OnTurfSourceEdited(const AActor* Actor);
    void OnActorAddedOrDeleted(AActor* Actor);
    void OnObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& Event);
    void OnMapOpened(const FString& Filename, bool bAsTemplate);
    void OnPostSaveWorld(UWorld* World, FObjectPostSaveContext Context);
    bool Tick(float DeltaSeconds);
    bool Blocked() const;
    void Run(UWorld* World, bool bFull);
    void Notify(const FText& Text, int32 State, bool bDone);

    FTSTicker::FDelegateHandle TickHandle;
    FDelegateHandle EditedHandle, RebuildHandle, WaterHandle, AddedHandle, DeletedHandle, PropertyHandle, MapOpenedHandle, SavedHandle;
    double DueTime = 0;
    bool bPending = false;
    bool bFullPending = false;
    /** RequestCheck asked for this check, so it runs even with automatic regeneration off. */
    bool bExplicitPending = false;
    bool bRunning = false;
    double RunStarted = 0;
    /** The boundary state the last failed run started from; not retried until it changes. */
    FString FailedFingerprint;
    /** A regeneration left generated folders the next map save can remove. */
    bool bUnsavedRegeneration = false;
    bool bCommitPending = false;
    TWeakPtr<SNotificationItem> Notification;
};
