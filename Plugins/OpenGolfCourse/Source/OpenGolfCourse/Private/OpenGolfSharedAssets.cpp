// SPDX-License-Identifier: MIT
#include "OpenGolfSharedAssets.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "OpenGolfWaterEffects.h"

DEFINE_LOG_CATEGORY_STATIC(LogOpenGolfSharedAssets, Log, All);

namespace OpenGolfSharedAssetsDetail
{
    void WarnMissing(const FSoftObjectPath& Path)
    {
        UE_LOG(LogOpenGolfSharedAssets, Warning, TEXT("Shared asset %s did not load: it is missing, or the cook left it out."), *Path.ToString());
    }
}

TArray<FSoftObjectPath> UOpenGolfSharedAssets::CourseKitPaths()
{
    return {FSoftObjectPath(UOpenGolfWaterEffects::SplashSystemPath), FSoftObjectPath(OpenGolfRippleSim::ClassPath)};
}

void UOpenGolfSharedAssets::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Preload(CourseKitPaths());
}

void UOpenGolfSharedAssets::Deinitialize()
{
    for (const TSharedPtr<FStreamableHandle>& Handle : Handles)
        if (Handle.IsValid())
        {
            if (Handle->IsLoadingInProgress())
                Handle->CancelHandle();
            else
                Handle->ReleaseHandle();
        }
    Handles.Reset();
    Kept.Reset();
    Paths.Reset();
    Missing.Reset();
    Super::Deinitialize();
}

void UOpenGolfSharedAssets::Preload(const TArray<FSoftObjectPath>& NewPaths)
{
    TArray<FSoftObjectPath> Load;
    for (const FSoftObjectPath& Path : NewPaths)
        if (Path.IsValid() && !Paths.Contains(Path))
        {
            Paths.Add(Path);
            Load.Add(Path);
        }
    if (Load.IsEmpty())
        return;
    const double StartS = FPlatformTime::Seconds();
    TSharedPtr<FStreamableHandle> Handle = Streamable.RequestAsyncLoad(Load, FStreamableDelegate::CreateWeakLambda(this, [this, Load, StartS]
    {
        int32 Absent = 0;
        for (const FSoftObjectPath& Path : Load)
            if (!Path.ResolveObject())
            {
                ++Absent;
                Missing.Add(Path);
                OpenGolfSharedAssetsDetail::WarnMissing(Path);
            }
        UE_LOG(LogOpenGolfSharedAssets, Log, TEXT("SHARED_ASSETS loaded=%d missing=%d ms=%.0f"), Load.Num() - Absent, Absent,
            (FPlatformTime::Seconds() - StartS) * 1000.0);
    }), FStreamableManager::DefaultAsyncLoadPriority, false, false, TEXT("OpenGolfSharedAssets"));
    if (Handle.IsValid())
        Handles.Add(Handle);
}

bool UOpenGolfSharedAssets::IsLoaded() const
{
    for (const TSharedPtr<FStreamableHandle>& Handle : Handles)
        if (Handle.IsValid() && Handle->IsLoadingInProgress())
            return false;
    return true;
}

UObject* UOpenGolfSharedAssets::Get(const UObject* Context, const FSoftObjectPath& Path)
{
    if (!Path.IsValid())
        return nullptr;
    const UWorld* World = Context ? Context->GetWorld() : nullptr;
    const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
    if (UOpenGolfSharedAssets* Shared = Instance ? Instance->GetSubsystem<UOpenGolfSharedAssets>() : nullptr)
        return Shared->Find(Path);
    return LoadNow(Path);
}

UObject* UOpenGolfSharedAssets::Find(const FSoftObjectPath& Path)
{
    if (Paths.Contains(Path))
    {
        if (UObject* Loaded = Path.ResolveObject())
            return Loaded;
        // Still loading in the background: finish that rather than read it a second time.
        for (const TSharedPtr<FStreamableHandle>& Handle : Handles)
            if (Handle.IsValid() && Handle->IsLoadingInProgress())
                Handle->WaitUntilComplete();
        if (UObject* Loaded = Path.ResolveObject())
            return Loaded;
    }
    if (Missing.Contains(Path))
        return nullptr;
    // Nothing preloaded it, or nothing kept it: read it now, once, and keep it for the next world.
    Paths.Add(Path);
    UObject* Object = LoadNow(Path);
    if (Object)
        Kept.Add(Object);
    else
        Missing.Add(Path);
    return Object;
}

UObject* UOpenGolfSharedAssets::LoadNow(const FSoftObjectPath& Path)
{
    UObject* Object = LoadObject<UObject>(nullptr, *Path.ToString(), nullptr, LOAD_NoWarn | LOAD_Quiet);
    if (!Object)
        OpenGolfSharedAssetsDetail::WarnMissing(Path);
    return Object;
}
