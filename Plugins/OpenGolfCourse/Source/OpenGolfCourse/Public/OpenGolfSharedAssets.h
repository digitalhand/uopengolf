// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "OpenGolfSharedAssets.generated.h"

/**
 * Assets every round uses that no course map holds: the wind widget, the target rings' and green grid's materials, the
 * water splash and the ripple simulation. A travel's garbage collection drops what only the old world held, so each was
 * read from disk again, on the game thread, as the next world began. The game instance loads them in the background as
 * it starts, while the menu shows, and keeps them until it ends.
 *
 * The course kit preloads its own (CourseKitPaths) and the game adds its paths with Preload. Each use reads its asset
 * through Get.
 */
UCLASS()
class OPENGOLFCOURSE_API UOpenGolfSharedAssets : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    /** The water splash and the Water plugin's ripple simulation (UOpenGolfWaterEffects). */
    static TArray<FSoftObjectPath> CourseKitPaths();

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Loads Paths in the background, and keeps each from then on. */
    void Preload(const TArray<FSoftObjectPath>& NewPaths);
    /** Every preloaded path has loaded, or failed to. */
    bool IsLoaded() const;
    /** Every path kept, preloaded or not. */
    const TSet<FSoftObjectPath>& GetPaths() const { return Paths; }

    /**
     * The asset at Path. In a game it is the kept one: waited for while its background load runs, and loaded now and
     * kept from then on when nothing preloaded it. Without a game instance (an editor level, a commandlet) it is loaded
     * as before. Null, with a warning, when there is no such asset, as when the cook left it out.
     */
    static UObject* Get(const UObject* Context, const FSoftObjectPath& Path);
    template <class T>
    static T* Get(const UObject* Context, const FSoftObjectPath& Path)
    {
        return Cast<T>(Get(Context, Path));
    }

private:
    UObject* Find(const FSoftObjectPath& Path);
    static UObject* LoadNow(const FSoftObjectPath& Path);

    FStreamableManager Streamable;
    TArray<TSharedPtr<FStreamableHandle>> Handles;
    TSet<FSoftObjectPath> Paths;
    /** Paths with no asset, warned about once and not read again. */
    TSet<FSoftObjectPath> Missing;
    /** Loaded by Get because nothing preloaded them, or nothing had kept them. */
    UPROPERTY(Transient)
    TArray<TObjectPtr<UObject>> Kept;
};
