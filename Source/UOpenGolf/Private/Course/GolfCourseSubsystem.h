// SPDX-License-Identifier: MIT
#pragma once

#include "Play/OpenGolfRoundSetup.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GolfCourseSubsystem.generated.h"

class UAssetManager;
class UGolfCourseDefinition;
class UTexture2D;
struct FStreamableHandle;

/**
 * The installed courses, found through the Asset Manager (type GolfCourse) and loaded with their menu previews when the
 * game instance starts. It lives as long as the game instance, so the list and previews survive level travel; its
 * streamable handle keeps the preview textures loaded for the browser's Slate brushes.
 *
 * Travel: a round opens the course's map with ?Course=<asset name>; leaving a round opens the default map with
 * ?Courses, which reopens the browser.
 */
UCLASS()
class UGolfCourseSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    /** URL option naming the course to play, by its definition's asset name. */
    static constexpr const TCHAR* PlayOption = TEXT("Course");
    /** URL option that opens the main menu at the Courses browser. */
    static constexpr const TCHAR* BrowserOption = TEXT("Courses");

    DECLARE_MULTICAST_DELEGATE(FOnCoursesLoaded);
    /** Fires once, when the list and its previews have loaded. */
    FOnCoursesLoaded OnCoursesLoaded;
    /** Fires when the preview of a course added after startup (AddCourse) has loaded. */
    FSimpleMulticastDelegate OnPreviewLoaded;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** The installed courses sorted by name; empty until IsLoaded. */
    const TArray<TObjectPtr<UGolfCourseDefinition>>& GetCourses() const { return Courses; }
    bool IsLoaded() const { return bLoaded; }

    /** The course a URL's PlayOption names, loaded now if it is not loaded yet; null when the URL names none or no such course. */
    static const UGolfCourseDefinition* FindCourse(const FString& Options);

    /** The URL options that start a round of Course. */
    static FString TravelOptions(const UGolfCourseDefinition& Course);

    /** Registers the courses of the enabled course plugins (category "Golf courses"), which only the editor has. */
    static void ScanCoursePlugins(UAssetManager& Manager);

    /** Registers a downloaded course and retains its menu preview. */
    void AddCourse(UGolfCourseDefinition& Course);
    /** Takes an uninstalled course off the playable list. */
    void RemoveCourse(const FSoftObjectPath& Definition);

    /**
     * The setup the Round setup page opens with: the player's last one for Course this session, else its defaults. A
     * Gimmie radius changed in the Game settings since that setup was started replaces its Gimmie.
     */
    OpenGolfPlay::FOpenGolfRoundSetup LastSetup(const UGolfCourseDefinition& Course) const;
    /** Keeps Setup as Course's starting choice for the rest of the session (not saved to disk). */
    void RememberSetup(const UGolfCourseDefinition& Course, const OpenGolfPlay::FOpenGolfRoundSetup& Setup);
    /** The group of the round being started, carried through level travel (the URL options hold only its choices). */
    TArray<OpenGolfPlay::FOpenGolfRoundPlayer> TravelRoster;

private:
    friend class FCoursePreviewLoadTest;
    void RegisterDownloadedCourse(UGolfCourseDefinition& Course);
    /**
     * Keeps Course's menu preview for as long as the course is installed. One not in memory yet loads in the
     * background, and OnPreviewLoaded fires when it arrives.
     */
    void RetainPreview(UGolfCourseDefinition& Course);
    void HandleLoaded();
    void SortCourses();

    UPROPERTY(Transient)
    TArray<TObjectPtr<UGolfCourseDefinition>> Courses;
    // Runtime-registered packs supply their menu previews directly.
    UPROPERTY(Transient)
    TMap<FSoftObjectPath, TObjectPtr<UTexture2D>> InstalledPreviews;
    TSharedPtr<FStreamableHandle> Handle;
    TSharedPtr<FStreamableHandle> PreviewHandle;
    /** Previews of courses added after startup that are still loading, by definition; see RetainPreview. */
    TMap<FSoftObjectPath, TSharedPtr<FStreamableHandle>> PreviewLoads;
    bool bStartupRequestsIssued = false;
    bool bLoaded = false;
    struct FRememberedSetup
    {
        OpenGolfPlay::FOpenGolfRoundSetup Setup;
        /** The Game settings' Gimmie radius when Setup was started. */
        int32 GimmiePreference = 0;
    };
    /** The last setup started for each course, by its definition's asset name. */
    TMap<FName, FRememberedSetup> Setups;
};
