// SPDX-License-Identifier: MIT
#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "Interfaces/IHttpRequest.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Course/CourseLibraryStorage.h"
#include "CourseDownloads.generated.h"

struct FCoursePackFile
{
    FString Name;
    int64 Size = 0;
    FString Hash;
};

struct FCoursePack
{
    FString Id, Name, Version, Definition, GameVersion, Compatibility;
    TArray<FCoursePackFile> Files;
    int64 DownloadBytes() const;
};

/**
 * Downloadable courses: a public catalog (catalog.json at [CourseDownloads] BaseUrl), and the packs installed under
 * Saved/InstalledCourses/<id>/<version>. A download is staged and checked against its SHA-256 before it replaces
 * anything. A new course is mounted and playable at once; an update of a mounted course and an uninstall finish at the
 * next start, because a mounted pack's files stay open.
 *
 * installed.json names the version that last opened (mounted, and its course definition loaded); pending.json names a
 * downloaded version that has not opened yet. A start opens the pending version first and, only once it opens, makes
 * it the installed one and deletes the others. A version that does not open is deleted and named in "rejected", and
 * the installed version keeps playing.
 *
 * The library's folder can move (FCourseLibraryStorage). A move queued in Settings runs at the next start on a worker
 * thread, with its progress in Message(); the installed courses open when it finishes.
 */
UCLASS()
class UCourseDownloads : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    const FString& ActiveDirectory() const { return Storage.Active; }
    const FString& PendingDirectory() const { return Storage.Pending; }
    const FString& StorageMessage() const { return Storage.Message; }
    bool IsDefaultDirectory() const { return Storage.IsDefault(); }
    bool IsLibraryAvailable() const { return Storage.Available(); }
    /** No download or library move is running, so the library's folder can be changed. */
    bool CanChangeDirectory() const { return Pending.Id.IsEmpty() && !IsMovingLibrary(); }
    /** The library is being moved or its previous folder cleared, on a worker thread. */
    bool IsMovingLibrary() const { return LibraryProgress.IsValid(); }
    FString QueueDirectory(const FString& Parent);
    FString CancelDirectoryMove();
    void Refresh();
    void Install(const FString& Id);
    void Uninstall(const FString& Id);
    bool IsInstalled(const FString& Id) const { return Installed.Contains(Id) || Incompatible.Contains(Id); }
    /**
     * The build has this course without a download, as it has every course plugin in the editor. The catalog does
     * not offer it: a download would mount a pack over the course's own content.
     */
    bool IsBuiltIn(const FCoursePack& Pack) const;
    bool IsCurrent(const FCoursePack& Pack) const;
    bool NeedsUpdate(const FString& Id) const { return Incompatible.Contains(Id); }
    const TMap<FString, FCoursePack>& IncompatiblePacks() const { return Incompatible; }
    /** This catalog version was downloaded before and did not open, so it is not offered again. */
    bool WasRejected(const FCoursePack& Pack) const;
    /** These local packs can be reinstalled until the next start deletes their files. */
    const TMap<FString, FCoursePack>& PendingRemovals() const { return Removed; }
    bool IsPendingRemoval(const FString& Id) const { return Removed.Contains(Id); }
    bool Busy() const { return Request.IsValid() || !Pending.Id.IsEmpty() || IsMovingLibrary(); }
    /** The course being downloaded, or empty. */
    const FString& DownloadingId() const { return Pending.Id; }
    const TArray<FCoursePack>& Entries() const { return Catalog; }
    const FCoursePack* FindEntry(const FString& Id) const { return Catalog.FindByPredicate([&](const FCoursePack& P) { return P.Id == Id; }); }
    /** The installed pack whose course definition is ObjectPath, or null for a course that came with the game. */
    const FCoursePack* FindInstalledDefinition(const FString& ObjectPath) const;
    /** The latest result for the player, or the library move's progress while it runs. */
    FString Message() const;
    const TMap<FString, FCoursePack>& Local() const { return Installed; }
    DECLARE_MULTICAST_DELEGATE(FChanged);
    FChanged Changed;
#if WITH_DEV_AUTOMATION_TESTS
    /** Tests only: opens the library of SavedDirectory without mounting anything. */
    void StartLibraryForTests(const FString& SavedDirectory);
    void SetCatalogForTests(TArray<FCoursePack> Entries) { Catalog = MoveTemp(Entries); }
    void StopLibraryForTests();
#endif
private:
    /** Opens the installed courses under Root. */
    void StartLibrary();
    /** Runs the library's waiting work on a worker thread. */
    void BeginLibraryWork();
    void FinishLibraryWork(const FCourseLibraryResult& Result, bool bMoved);
    void NextFile();
    void Commit();
    void Finish(const FString& Message);
    void StartInstalled(const FString& Id);
    bool IsCompatible(const FCoursePack& Pack) const;
    void StampLegacyReceipt(const FString& Path, FCoursePack& Pack) const;
    bool ReadReceipt(const FString& Path, const FString& Id, FCoursePack& Out) const;
    bool WriteReceipt(const FString& Path, const FCoursePack& Pack) const;
    /** Makes the pending receipt the installed one. */
    bool Promote(const FString& Id) const;
    void Reject(const FCoursePack& Pack, bool bDeleteFiles);
    /** Mounts the pack and loads its course definition; a pack that does not open is unmounted again. */
    class UGolfCourseDefinition* Open(const FCoursePack& Pack);
    bool Mount(const FCoursePack& Pack);
    void Unmount(const FCoursePack& Pack);
    void RemoveOtherVersions(const FString& Id, const FString& Keep) const;
    FString Directory(const FCoursePack& Pack) const;
    FCourseLibraryStorage Storage;
    FString Root, BaseUrl, GameVersion, Status, Staging;
    FString Compatibility;
    TArray<FString> LegacyGameVersions;
    TMap<FString, FCoursePack> Incompatible;
    TMap<FString, FCoursePack> Installed;
    TArray<FCoursePack> Catalog;
    FCoursePack Pending;
    TMap<FString, FCoursePack> Removed;
    /** Course id to the version that was downloaded but did not open. */
    TMap<FString, FString> Rejected;
    /** Packs mounted in this session; their files cannot be replaced until the next start. */
    TMap<FString, FCoursePack> Mounted;
    int32 FileIndex = 0;
    FHttpRequestPtr Request;
    TSharedPtr<FCourseLibraryProgress, ESPMode::ThreadSafe> LibraryProgress;
    TFuture<void> LibraryTask;
    bool bRefreshAfterLibraryWork = false;
};
