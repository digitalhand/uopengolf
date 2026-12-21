// SPDX-License-Identifier: MIT
#include "Course/GolfCourseSubsystem.h"
#include "GolfCourseDefinition.h"
#include "Course/CourseDownloads.h"
#include "Course/RoundConditions.h"
#include "OpenGolfSettings.h"
#include "Interfaces/IPluginManager.h"
#include "Algo/Sort.h"
#include "AssetRegistry/AssetData.h"
#include "Engine/AssetManager.h"
#include "Engine/Texture2D.h"
#include "Engine/StreamableManager.h"
#include "Kismet/GameplayStatics.h"
#include "Subsystems/SubsystemCollection.h"

void UGolfCourseSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    auto* Downloads = Collection.InitializeDependency<UCourseDownloads>();
    UAssetManager* Manager = UAssetManager::GetIfInitialized();
    if (!Manager)
    {
        bStartupRequestsIssued = true;
        HandleLoaded();
        return;
    }
    ScanCoursePlugins(*Manager);
    TSet<FSoftObjectPath> PreviewPaths;
    if (Downloads)
        for (const auto& Pair : Downloads->Local())
        {
            const FSoftObjectPath Path(Pair.Value.Definition);
            if (auto* Definition = Cast<UGolfCourseDefinition>(Path.TryLoad()))
            {
                RegisterDownloadedCourse(*Definition);
                Courses.AddUnique(Definition);
                if (!Definition->Preview.IsNull())
                {
                    PreviewPaths.Add(Definition->Preview.ToSoftObjectPath());
                    InstalledPreviews.Add(Path, nullptr);
                }
            }
        }
    if (!PreviewPaths.IsEmpty())
        PreviewHandle = Manager->GetStreamableManager().RequestAsyncLoad(PreviewPaths.Array(),
            FStreamableDelegate::CreateUObject(this, &ThisClass::HandleLoaded));
    Handle = Manager->LoadPrimaryAssetsWithType(UGolfCourseDefinition::AssetType, {UGolfCourseDefinition::MenuBundle},
        FStreamableDelegate::CreateUObject(this, &ThisClass::HandleLoaded));
    bStartupRequestsIssued = true;
    HandleLoaded();
}

void UGolfCourseSubsystem::ScanCoursePlugins(UAssetManager& Manager)
{
    const FPrimaryAssetTypeInfo CourseInfo(UGolfCourseDefinition::AssetType, UGolfCourseDefinition::StaticClass(), false, false);
    for (const auto& Plugin : IPluginManager::Get().GetEnabledPluginsWithContent())
        if (Plugin->GetDescriptor().Category == TEXT("Golf courses"))
            Manager.ScanPathsForPrimaryAssets(UGolfCourseDefinition::AssetType, {Plugin->GetMountedAssetPath()}, &CourseInfo);
}

void UGolfCourseSubsystem::Deinitialize()
{
    if (Handle.IsValid())
        Handle->CancelHandle();
    Handle.Reset();
    if (PreviewHandle)
        PreviewHandle->CancelHandle();
    PreviewHandle.Reset();
    Courses.Empty();
    InstalledPreviews.Empty();
    Super::Deinitialize();
}

void UGolfCourseSubsystem::HandleLoaded()
{
    if (bLoaded || !bStartupRequestsIssued || (Handle && !Handle->HasLoadCompleted()) ||
        (PreviewHandle && !PreviewHandle->HasLoadCompleted()))
        return;
    bLoaded = true;
    if (UAssetManager* Manager = UAssetManager::GetIfInitialized())
    {
        TArray<UObject*> Loaded;
        Manager->GetPrimaryAssetObjectList(UGolfCourseDefinition::AssetType, Loaded);
        for (UObject* Object : Loaded)
            if (auto* Course = Cast<UGolfCourseDefinition>(Object))
                Courses.AddUnique(Course);
    }
    for (const auto& Course : Courses)
        if (auto* Preview = InstalledPreviews.Find(FSoftObjectPath(Course)))
            *Preview = Course->Preview.Get();
    PreviewHandle.Reset();
    SortCourses();
    OnCoursesLoaded.Broadcast();
}

void UGolfCourseSubsystem::SortCourses()
{
    Algo::Sort(Courses, [](const TObjectPtr<UGolfCourseDefinition>& A, const TObjectPtr<UGolfCourseDefinition>& B)
        { return A->DisplayName.CompareTo(B->DisplayName) < 0; });
}

void UGolfCourseSubsystem::RegisterDownloadedCourse(UGolfCourseDefinition& Course)
{
    if (UAssetManager* Manager = UAssetManager::GetIfInitialized())
        Manager->RegisterSpecificPrimaryAsset(Course.GetPrimaryAssetId(), FAssetData(&Course));
}

void UGolfCourseSubsystem::AddCourse(UGolfCourseDefinition& Course)
{
    RegisterDownloadedCourse(Course);
    InstalledPreviews.Add(FSoftObjectPath(&Course), Course.Preview.LoadSynchronous());
    Courses.AddUnique(&Course);
    SortCourses();
}

void UGolfCourseSubsystem::RemoveCourse(const FSoftObjectPath& Definition)
{
    InstalledPreviews.Remove(Definition);
    Courses.RemoveAll([&](const TObjectPtr<UGolfCourseDefinition>& Course) { return !Course || FSoftObjectPath(Course) == Definition; });
}

const UGolfCourseDefinition* UGolfCourseSubsystem::FindCourse(const FString& Options)
{
    const FString Name = UGameplayStatics::ParseOption(Options, PlayOption);
    UAssetManager* Manager = UAssetManager::GetIfInitialized();
    if (Name.IsEmpty() || !Manager)
        return nullptr;
    const FPrimaryAssetId Id(UGolfCourseDefinition::AssetType, FName(*Name));
    if (auto* Course = Manager->GetPrimaryAssetObject<UGolfCourseDefinition>(Id))
        return Course;
    // Launched straight into a round (?Course= on the command line) before the list loaded: a small asset, loaded now.
    const FSoftObjectPath Path = Manager->GetPrimaryAssetPath(Id);
    return Path.IsValid() ? Cast<UGolfCourseDefinition>(Path.TryLoad()) : nullptr;
}

FString UGolfCourseSubsystem::TravelOptions(const UGolfCourseDefinition& Course)
{
    return FString::Printf(TEXT("%s=%s"), PlayOption, *Course.GetPrimaryAssetId().PrimaryAssetName.ToString());
}

OpenGolfPlay::FOpenGolfRoundSetup UGolfCourseSubsystem::LastSetup(const UGolfCourseDefinition& Course) const
{
    const GolfSettings::FPreferences& Preferences = GolfSettings::Get();
    if (const FRememberedSetup* Remembered = Setups.Find(Course.GetFName()))
    {
        // The Game settings' radius is the starting choice: a change there since this setup wins over the last round's.
        OpenGolfPlay::FOpenGolfRoundSetup Setup = Remembered->GimmiePreference == Preferences.GimmieFeet
            ? Remembered->Setup : Remembered->Setup.WithGimmie(Preferences.GimmieFeet);
        Setup.FairwayStimpTenths = Preferences.FairwayStimpTenths;
        Setup.Validate(RoundConditions::HoleCount(Course), RoundConditions::TeeCount(Course));
        return Setup;
    }
    return RoundConditions::Defaults(Course, Preferences);
}

void UGolfCourseSubsystem::RememberSetup(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup)
{
    FRememberedSetup Remembered{Setup, GolfSettings::Get().GimmieFeet};
    // The group is picked afresh each time; only the round's choices are remembered.
    Remembered.Setup.Players.Reset();
    Setups.Add(Course.GetFName(), MoveTemp(Remembered));
}
