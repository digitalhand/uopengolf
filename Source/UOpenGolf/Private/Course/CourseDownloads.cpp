// SPDX-License-Identifier: MIT
#include "Course/CourseDownloads.h"
#include "Course/GolfCourseSubsystem.h"
#include "Engine/GameInstance.h"
#include "GolfCourseDefinition.h"
#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "Engine/AssetManager.h"
#include "GameUpdateHash.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DEFINE_LOG_CATEGORY_STATIC(LogCourseDownloads, Log, All);

namespace
{
    /** In Saved/InstalledCourses/<id>: the version that opened, a downloaded one not opened yet, and one that failed. */
    const TCHAR* const InstalledReceipt = TEXT("installed.json");
    const TCHAR* const PendingReceipt = TEXT("pending.json");
    const TCHAR* const RejectedMarker = TEXT("rejected");

    FString Platform() { return FPlatformProperties::IniPlatformName(); }
    bool Token(const FString& S)
    {
        if (S.IsEmpty() || S.Len() > 80) return false;
        for (TCHAR C : S)
            if (!FChar::IsAlnum(C) && C != '_' && C != '-') return false;
        return true;
    }
    bool ParsePack(const TSharedPtr<FJsonObject>& Json, FCoursePack& Out)
    {
        FString Target;
        const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
        if (!Json || !Json->TryGetStringField(TEXT("platform"), Target) || Target != Platform() ||
            !Json->TryGetStringField(TEXT("id"), Out.Id) || !Token(Out.Id) ||
            !Json->TryGetStringField(TEXT("version"), Out.Version) || !Token(Out.Version) ||
            !Json->TryGetStringField(TEXT("name"), Out.Name) || !Json->TryGetStringField(TEXT("game_version"), Out.GameVersion) ||
            !Json->TryGetStringField(TEXT("definition"), Out.Definition) || !Out.Definition.StartsWith(TEXT("/") + Out.Id + TEXT("/")) ||
            !FPackageName::IsValidObjectPath(Out.Definition) || !Json->TryGetArrayField(TEXT("files"), Files)) return false;
        if (Json->HasField(TEXT("course_compatibility")) &&
            (!Json->TryGetStringField(TEXT("course_compatibility"), Out.Compatibility) || !Token(Out.Compatibility)))
            return false;
        TSet<FString> Seen;
        for (const auto& Value : *Files)
        {
            const TSharedPtr<FJsonObject>* Obj;
            FCoursePackFile F;
            if (!Value->TryGetObject(Obj) || !(*Obj)->TryGetStringField(TEXT("name"), F.Name) ||
                !(F.Name == TEXT("Course.pak") || F.Name == TEXT("Course.utoc") || F.Name == TEXT("Course.ucas")) ||
                Seen.Contains(F.Name) || !(*Obj)->TryGetNumberField(TEXT("size"), F.Size) || F.Size <= 0 ||
                !(*Obj)->TryGetStringField(TEXT("sha256"), F.Hash) || F.Hash.Len() != 64) return false;
            Seen.Add(F.Name);
            Out.Files.Add(MoveTemp(F));
        }
        return Seen.Contains(TEXT("Course.pak")) && Seen.Contains(TEXT("Course.utoc")) == Seen.Contains(TEXT("Course.ucas"));
    }
    bool ReadJson(const FString& Text, TSharedPtr<FJsonObject>& Out)
    {
        return FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Out) && Out.IsValid();
    }

    // Published revisions are decimal labels. Compare as digits to support the full token length.
    FString RevisionDigits(const FString& Revision)
    {
        for (TCHAR C : Revision)
            if (C < '0' || C > '9') return {};
        int32 Start = 0;
        while (Start + 1 < Revision.Len() && Revision[Start] == '0') ++Start;
        return Revision.Mid(Start);
    }

    bool Prefer(const FCoursePack& Candidate, const FCoursePack& Current)
    {
        if (Candidate.Compatibility.IsEmpty() != Current.Compatibility.IsEmpty())
            return !Candidate.Compatibility.IsEmpty();
        const FString A = RevisionDigits(Candidate.Version), B = RevisionDigits(Current.Version);
        return A.Len() == B.Len() ? A > B : A.Len() > B.Len();
    }
}

int64 FCoursePack::DownloadBytes() const
{
    int64 Total = 0;
    for (const FCoursePackFile& File : Files)
        Total += File.Size;
    return Total;
}

FString UCourseDownloads::Directory(const FCoursePack& Pack) const { return Root / Pack.Id / Pack.Version; }

const FCoursePack* UCourseDownloads::FindInstalledDefinition(const FString& ObjectPath) const
{
    for (const auto& Pair : Mounted)
        if (Pair.Value.Definition == ObjectPath && Installed.Contains(Pair.Key))
            return &Pair.Value;
    return nullptr;
}

void UCourseDownloads::RemoveOtherVersions(const FString& Id, const FString& Keep) const
{
    TArray<FString> Folders;
    IFileManager::Get().FindFiles(Folders, *(Root / Id / TEXT("*")), false, true);
    for (const FString& Folder : Folders)
        if (Folder != Keep)
            IFileManager::Get().DeleteDirectory(*(Root / Id / Folder), false, true);
}
bool UCourseDownloads::IsBuiltIn(const FCoursePack& Pack) const
{
    // A downloaded course is registered with the Asset Manager too; only one that came with the build counts.
    if (Installed.Contains(Pack.Id) || Incompatible.Contains(Pack.Id) || Mounted.Contains(Pack.Id) || Removed.Contains(Pack.Id))
        return false;
    const UAssetManager* Manager = UAssetManager::GetIfInitialized();
    return Manager && Manager->GetPrimaryAssetIdForPath(FSoftObjectPath(Pack.Definition)).IsValid();
}

bool UCourseDownloads::IsCurrent(const FCoursePack& Pack) const
{
    const auto* Current = Installed.Find(Pack.Id);
    return Current && Current->Version == Pack.Version;
}

bool UCourseDownloads::IsCompatible(const FCoursePack& Pack) const
{
    if (!Pack.Compatibility.IsEmpty())
        return Pack.Compatibility == Compatibility;
    return Pack.GameVersion == GameVersion || LegacyGameVersions.Contains(Pack.GameVersion);
}

void UCourseDownloads::StampLegacyReceipt(const FString& Path, FCoursePack& Pack) const
{
    if (!Pack.Compatibility.IsEmpty() || Compatibility.IsEmpty()) return;
    Pack.Compatibility = Compatibility;
    if (!WriteReceipt(Path, Pack))
        UE_LOG(LogCourseDownloads, Warning, TEXT("Could not migrate course receipt %s."), *Path);
}

bool UCourseDownloads::WasRejected(const FCoursePack& Pack) const
{
    const FString* Version = Rejected.Find(Pack.Id);
    return Version && *Version == Pack.Version;
}

void UCourseDownloads::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Storage.Start(FPaths::ProjectSavedDir());
    Root = Storage.Active;
    GConfig->GetString(TEXT("CourseDownloads"), TEXT("BaseUrl"), BaseUrl, GGameIni);
    BaseUrl.RemoveFromEnd(TEXT("/"));
    GConfig->GetString(TEXT("CourseDownloads"), TEXT("CompatibilityVersion"), Compatibility, GGameIni);
    FString LegacyVersions;
    GConfig->GetString(TEXT("CourseDownloads"), TEXT("LegacyGameVersions"), LegacyVersions, GGameIni);
    LegacyVersions.ParseIntoArray(LegacyGameVersions, TEXT(","));
    for (FString& Version : LegacyGameVersions) Version.TrimStartAndEndInline();
    GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), GameVersion, GGameIni);
    if (Storage.NeedsWork())
    {
        BeginLibraryWork();
        return;
    }
    if (!Storage.Available()) { Status = Storage.Message; return; }
    StartLibrary();
}

void UCourseDownloads::StartLibrary()
{
    TArray<FString> Ids;
    auto& Files = IFileManager::Get();
    Files.FindFiles(Ids, *(Root / TEXT("*")), false, true);
    for (const auto& Id : Ids)
    {
        if (!Token(Id)) continue;
        const FString Folder = Root / Id;
        if (Files.FileExists(*(Folder / TEXT("remove"))))
        {
            Files.DeleteDirectory(*Folder, false, true);
            continue;
        }
        StartInstalled(Id);
    }
}

void UCourseDownloads::BeginLibraryWork()
{
    const bool bMove = !Storage.Pending.IsEmpty();
    LibraryProgress = MakeShared<FCourseLibraryProgress, ESPMode::ThreadSafe>();
    TFunction<void(const FString&)> BeforeCommit;
#if WITH_DEV_AUTOMATION_TESTS
    BeforeCommit = Storage.BeforeFileCommit;
#endif
    // The worker gets copies and the shared progress only; the result comes back to the game thread.
    LibraryTask = Async(EAsyncExecution::Thread,
        [Places = Storage.Places(), State = Storage.Snapshot(), Progress = LibraryProgress.ToSharedRef(), BeforeCommit,
            Weak = TWeakObjectPtr<UCourseDownloads>(this), bMove]
        {
            FCourseLibraryResult Result = CourseLibrary::RunStartupWork(Places, State, *Progress, BeforeCommit);
            AsyncTask(ENamedThreads::GameThread, [Weak, Result = MoveTemp(Result), bMove]
            {
                if (UCourseDownloads* Self = Weak.Get()) Self->FinishLibraryWork(Result, bMove);
            });
        });
    // Clearing the previous folder leaves the active library alone, so its courses open now. A move opens them later.
    if (!bMove) StartLibrary();
}

void UCourseDownloads::FinishLibraryWork(const FCourseLibraryResult& Result, bool bMoved)
{
    // Deinitialize already waited for the worker and dropped its result.
    if (!LibraryProgress.IsValid()) return;
    LibraryProgress.Reset();
    LibraryTask = TFuture<void>();
    Storage.Apply(Result);
    Status = Result.Message;
    if (bMoved)
    {
        Root = Storage.Active;
        if (!Storage.Available())
        {
            if (Status.IsEmpty()) Status = Storage.Message;
        }
        else
        {
            StartLibrary();
            // The course list was built before the library opened, so its courses join it now.
            if (UGolfCourseSubsystem* Courses = GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>())
                for (const auto& Pair : Installed)
                    if (auto* Course = Cast<UGolfCourseDefinition>(FSoftObjectPath(Pair.Value.Definition).TryLoad()))
                        Courses->AddCourse(*Course);
        }
    }
    const bool bRefresh = bRefreshAfterLibraryWork;
    bRefreshAfterLibraryWork = false;
    Changed.Broadcast();
    if (bRefresh) Refresh();
}

FString UCourseDownloads::Message() const
{
    if (!LibraryProgress.IsValid()) return Status;
    if (Storage.Pending.IsEmpty()) return TEXT("Clearing the previous course library…");
    const int32 Total = LibraryProgress->Total.Load(), Done = LibraryProgress->Done.Load();
    if (Total <= 0) return TEXT("Moving the course library…");
    return FString::Printf(TEXT("Moving the course library: file %d of %d"), FMath::Min(Done + 1, Total), Total);
}

#if WITH_DEV_AUTOMATION_TESTS
void UCourseDownloads::StartLibraryForTests(const FString& SavedDirectory)
{
    Storage.Start(SavedDirectory);
    Root = Storage.Active;
}

void UCourseDownloads::StopLibraryForTests()
{
    Storage.Close();
}
#endif

void UCourseDownloads::StartInstalled(const FString& Id)
{
    auto& Files = IFileManager::Get();
    const FString Folder = Root / Id;
    FString RejectedVersion;
    if (FFileHelper::LoadFileToString(RejectedVersion, *(Folder / RejectedMarker)))
    {
        RejectedVersion.TrimStartAndEndInline();
        if (Token(RejectedVersion))
            Rejected.Add(Id, RejectedVersion);
    }
    FCoursePack Working, Update;
    const bool bWorking = ReadReceipt(Folder / InstalledReceipt, Id, Working);
    const bool bPending = ReadReceipt(Folder / PendingReceipt, Id, Update);
    if (bWorking && !IsCompatible(Working))
        Incompatible.Add(Id, Working);
    else if (bPending && !IsCompatible(Update))
        Incompatible.Add(Id, Update);
    if (bPending && IsCompatible(Update))
    {
        if (Open(Update))
        {
            StampLegacyReceipt(Folder / PendingReceipt, Update);
            Incompatible.Remove(Id);
            Installed.Add(Id, Update);
            // The installed version stays on disk until the receipt names its replacement.
            if (Promote(Id))
            {
                Rejected.Remove(Id);
                Files.Delete(*(Folder / RejectedMarker), false, true, true);
                RemoveOtherVersions(Id, Update.Version);
            }
            return;
        }
        UE_LOG(LogCourseDownloads, Warning, TEXT("%s version %s did not open; %s."), *Id, *Update.Version,
            bWorking ? *FString::Printf(TEXT("keeping version %s"), *Working.Version) : TEXT("it is not installed"));
        Reject(Update, !bWorking || Update.Version != Working.Version);
    }
    if (!bWorking || !IsCompatible(Working))
        return;
    if (!Open(Working))
    {
        // Nothing is deleted: the files may open again after a game repair, and Uninstall still removes them.
        UE_LOG(LogCourseDownloads, Error, TEXT("Installed %s version %s did not open; its files are kept."), *Id, *Working.Version);
        return;
    }
    StampLegacyReceipt(Folder / InstalledReceipt, Working);
    Incompatible.Remove(Id);
    Installed.Add(Id, Working);
    // An interrupted download leaves its staging folder behind.
    if (!bPending || IsCompatible(Update))
        RemoveOtherVersions(Id, Working.Version);
}

bool UCourseDownloads::ReadReceipt(const FString& Path, const FString& Id, FCoursePack& Out) const
{
    FString JsonText;
    TSharedPtr<FJsonObject> Json;
    return FFileHelper::LoadFileToString(JsonText, *Path) && ReadJson(JsonText, Json) && ParsePack(Json, Out) &&
           Out.Id == Id;
}

bool UCourseDownloads::WriteReceipt(const FString& Path, const FCoursePack& Pack) const
{
    TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
    Json->SetStringField(TEXT("id"), Pack.Id);
    Json->SetStringField(TEXT("name"), Pack.Name);
    Json->SetStringField(TEXT("version"), Pack.Version);
    Json->SetStringField(TEXT("game_version"), Pack.GameVersion);
    if (!Pack.Compatibility.IsEmpty())
        Json->SetStringField(TEXT("course_compatibility"), Pack.Compatibility);
    Json->SetStringField(TEXT("definition"), Pack.Definition);
    Json->SetStringField(TEXT("platform"), Platform());
    TArray<TSharedPtr<FJsonValue>> Objects;
    for (const auto& File : Pack.Files)
    {
        auto Obj = MakeShared<FJsonObject>();
        Obj->SetStringField(TEXT("name"), File.Name);
        Obj->SetStringField(TEXT("sha256"), File.Hash);
        Obj->SetNumberField(TEXT("size"), File.Size);
        Objects.Add(MakeShared<FJsonValueObject>(Obj));
    }
    Json->SetArrayField(TEXT("files"), Objects);
    FString Text;
    FJsonSerializer::Serialize(Json, TJsonWriterFactory<>::Create(&Text));
    const FString Temp = Path + TEXT(".tmp");
    return FFileHelper::SaveStringToFile(Text, *Temp) && IFileManager::Get().Move(*Path, *Temp, true);
}

bool UCourseDownloads::Promote(const FString& Id) const
{
    const FString Folder = Root / Id;
    if (IFileManager::Get().Move(*(Folder / InstalledReceipt), *(Folder / PendingReceipt), true))
        return true;
    UE_LOG(LogCourseDownloads, Warning, TEXT("Could not record %s's new version as installed; the next start tries again."), *Id);
    return false;
}

void UCourseDownloads::Reject(const FCoursePack& Pack, bool bDeleteFiles)
{
    auto& Files = IFileManager::Get();
    const FString Folder = Root / Pack.Id;
    Files.Delete(*(Folder / PendingReceipt), false, true, true);
    if (bDeleteFiles)
        Files.DeleteDirectory(*Directory(Pack), false, true);
    Rejected.Add(Pack.Id, Pack.Version);
    if (!FFileHelper::SaveStringToFile(Pack.Version, *(Folder / RejectedMarker)))
        UE_LOG(LogCourseDownloads, Warning, TEXT("Could not record that %s version %s did not open."), *Pack.Id, *Pack.Version);
}

UGolfCourseDefinition* UCourseDownloads::Open(const FCoursePack& Pack)
{
    if (!Mount(Pack))
        return nullptr;
    if (auto* Course = Cast<UGolfCourseDefinition>(FSoftObjectPath(Pack.Definition).TryLoad()))
        return Course;
    Unmount(Pack);
    return nullptr;
}

bool UCourseDownloads::Mount(const FCoursePack& Pack)
{
    if (!FCoreDelegates::MountPak.IsBound()) return false;
    const FString Path = Directory(Pack) / TEXT("Course.pak");
    if (!FCoreDelegates::MountPak.Execute(Path, 0)) return false;
    Mounted.Add(Pack.Id, Pack);
    const FString VirtualRoot = TEXT("/") + Pack.Id + TEXT("/");
    if (!FPackageName::MountPointExists(VirtualRoot))
        FPackageName::RegisterMountPoint(VirtualRoot, FPaths::ProjectPluginsDir() / Pack.Id / TEXT("Content/"));
    return true;
}

void UCourseDownloads::Unmount(const FCoursePack& Pack)
{
    const FString Path = Directory(Pack) / TEXT("Course.pak");
    if (!FCoreDelegates::OnUnmountPak.IsBound() || !FCoreDelegates::OnUnmountPak.Execute(Path))
        UE_LOG(LogCourseDownloads, Warning, TEXT("Could not unmount %s."), *Path);
    Mounted.Remove(Pack.Id);
}

void UCourseDownloads::Deinitialize()
{
    if (LibraryProgress.IsValid())
    {
        // The worker stops between files; the record on disk says how far it got, and the next start resumes.
        LibraryProgress->bStop = true;
        if (LibraryTask.IsValid()) LibraryTask.Wait();
        LibraryProgress.Reset();
        LibraryTask = TFuture<void>();
    }
    if (Request) { Request->OnProcessRequestComplete().Unbind(); Request->CancelRequest(); }
    Pending = {};
    Request.Reset();
    Storage.Close();
    Super::Deinitialize();
}

void UCourseDownloads::Finish(const FString& Message)
{
    Status = Message;
    Request.Reset();
    Pending = {};
    Changed.Broadcast();
}

void UCourseDownloads::Refresh()
{
    if (IsMovingLibrary())
    {
        bRefreshAfterLibraryWork = true;
        return;
    }
    if (Busy() || BaseUrl.IsEmpty()) return;
    if (!BaseUrl.StartsWith(TEXT("https://")) && !BaseUrl.StartsWith(TEXT("http://127.0.0.1:")))
    {
        Finish(TEXT("The course catalog needs an HTTPS address."));
        return;
    }
    Request = FHttpModule::Get().CreateRequest();
    Request->SetURL(BaseUrl + TEXT("/catalog.json"));
    Request->SetVerb(TEXT("GET"));
    Status = TEXT("Checking course downloads…");
    Request->OnProcessRequestComplete().BindWeakLambda(this, [this](FHttpRequestPtr, FHttpResponsePtr Response, bool Ok)
    {
        TSharedPtr<FJsonObject> Json;
        const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
        if (!Ok || !Response || Response->GetResponseCode() != 200 || !ReadJson(Response->GetContentAsString(), Json) ||
            !Json->TryGetArrayField(TEXT("courses"), Entries))
        {
            Finish(TEXT("Course catalog unavailable. Installed courses still play offline."));
            return;
        }
        Catalog.Reset();
        for (const auto& Value : *Entries)
        {
            const TSharedPtr<FJsonObject>* Obj;
            FCoursePack Pack;
            if (!Value->TryGetObject(Obj) || !ParsePack(*Obj, Pack) || !IsCompatible(Pack)) continue;
            if (FCoursePack* Existing = Catalog.FindByPredicate([&](const FCoursePack& Item) { return Item.Id == Pack.Id; }))
            {
                if (Prefer(Pack, *Existing)) *Existing = MoveTemp(Pack);
            }
            else
                Catalog.Add(MoveTemp(Pack));
        }
        FString Notice;
        for (const FCoursePack& Entry : Catalog)
            if (WasRejected(Entry))
                Notice = FString::Printf(TEXT("%s version %s could not be opened, so it was not installed. A fixed version will appear here."),
                    *Entry.Name, *Entry.Version);
        Finish(Notice);
    });
    if (!Request->ProcessRequest()) Finish(TEXT("Could not start the catalog request."));
}

FString UCourseDownloads::QueueDirectory(const FString& Parent)
{
    if (IsMovingLibrary()) return TEXT("Wait for the course library to finish moving.");
    return Pending.Id.IsEmpty() ? Storage.Queue(Parent) : TEXT("Wait for the course download to finish.");
}

FString UCourseDownloads::CancelDirectoryMove()
{
    if (IsMovingLibrary()) return TEXT("Wait for the course library to finish moving.");
    return Pending.Id.IsEmpty() ? Storage.Cancel() : TEXT("Wait for the course download to finish.");
}

void UCourseDownloads::Install(const FString& Id)
{
    if (Busy()) return;
    if (!Storage.Available())
    {
        Finish(Storage.Message.IsEmpty() ? FString(TEXT("Reconnect the course drive and restart the game.")) : Storage.Message);
        return;
    }
    if (Removed.Contains(Id))
    {
        UGolfCourseSubsystem* Courses = GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>();
        const FCoursePack& Active = Mounted.FindChecked(Id);
        UGolfCourseDefinition* Course = Cast<UGolfCourseDefinition>(FSoftObjectPath(Active.Definition).TryLoad());
        if (!Courses || !Course || !IFileManager::Get().Delete(*(Root / Id / TEXT("remove")), false))
        {
            Finish(TEXT("Could not reinstall the local course. Try again."));
            return;
        }
        const FCoursePack Pack = Removed.FindAndRemoveChecked(Id);
        Installed.Add(Id, Pack);
        Courses->AddCourse(*Course);
        Finish(FString::Printf(TEXT("%s reinstalled."), *Pack.Name));
        return;
    }
    const auto* Pack = Catalog.FindByPredicate([&](const auto& Item){ return Item.Id == Id; });
    if (!Pack || IsCurrent(*Pack) || WasRejected(*Pack)) return;
    if (IsBuiltIn(*Pack))
    {
        Finish(FString::Printf(TEXT("%s is already part of this build."), *Pack->Name));
        return;
    }
    Pending = *Pack;
    Staging = Root / Pending.Id / TEXT(".staging");
    IFileManager::Get().MakeDirectory(*Staging, true);
    FileIndex = 0;
    NextFile();
}

void UCourseDownloads::NextFile()
{
    const auto& File = Pending.Files[FileIndex];
    Status = FString::Printf(TEXT("Downloading %s · file %d of %d"), *Pending.Name, FileIndex + 1, Pending.Files.Num());
    const FString Path = Staging / File.Name;
    TSharedPtr<FArchive> Stream(IFileManager::Get().CreateFileWriter(*Path));
    Request = FHttpModule::Get().CreateRequest();
    if (!Stream || !Request->SetResponseBodyReceiveStream(Stream.ToSharedRef()))
    {
        Finish(TEXT("Could not open the course download folder."));
        return;
    }
    Request->SetVerb(TEXT("GET"));
    Request->SetURL(BaseUrl / Pending.Id / Pending.Version / Platform() / File.Name);
    Request->OnProcessRequestComplete().BindWeakLambda(this, [this, Stream, Path, File](FHttpRequestPtr, FHttpResponsePtr Response, bool Ok)
    {
        Stream->Close();
        if (!Ok || !Response || Response->GetResponseCode() != 200 || Stream->IsError() || IFileManager::Get().FileSize(*Path) != File.Size)
        {
            Finish(TEXT("Course download interrupted. Retry from Courses."));
            return;
        }
        TWeakObjectPtr<UCourseDownloads> Weak(this);
        Async(EAsyncExecution::ThreadPool, [Weak, Path, File]
        {
            const bool Verified = GameUpdate::Sha256OfFile(Path).Equals(File.Hash, ESearchCase::IgnoreCase);
            AsyncTask(ENamedThreads::GameThread, [Weak, Verified]
            {
                auto* Self = Weak.Get();
                if (!Self || Self->Pending.Id.IsEmpty()) return;
                if (!Verified) { Self->Finish(TEXT("Course checksum failed.")); return; }
                if (++Self->FileIndex < Self->Pending.Files.Num()) { Self->NextFile(); return; }
                Self->Commit();
            });
        });
    });
    if (!Request->ProcessRequest()) Finish(TEXT("Could not start the course download."));
}

void UCourseDownloads::Commit()
{
    auto& Files = IFileManager::Get();
    const FString Target = Directory(Pending);
    Files.MakeDirectory(*Target, true);
    for (const auto& File : Pending.Files)
    {
        if (!Files.Move(*(Target / File.Name), *(Staging / File.Name), true))
        {
            Finish(TEXT("Could not store the downloaded course.")); return;
        }
    }
    // installed.json keeps naming the version that last opened until this one opens too.
    if (!WriteReceipt(Root / Pending.Id / PendingReceipt, Pending))
    {
        Finish(TEXT("Could not save the installed course record.")); return;
    }
    const FCoursePack Pack = Pending;
    // The card stops offering this version; the next start opens it, or keeps the installed one if it does not open.
    // A course already mounted keeps playing its old files until the next start; a new one opens now.
    if (Mounted.Contains(Pack.Id))
    {
        Installed.Add(Pack.Id, Pack);
        Finish(FString::Printf(TEXT("%s updated. Restart the game to use the new version."), *Pack.Name));
        return;
    }
    UGolfCourseSubsystem* Courses = GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>();
    UGolfCourseDefinition* Course = Open(Pack);
    // Unpromoted, the receipt stays pending and the next start opens the pack again.
    if (!Course)
    {
        FCoursePack Previous;
        const bool bKeepFiles = ReadReceipt(Root / Pack.Id / InstalledReceipt, Pack.Id, Previous) &&
            Previous.Version == Pack.Version;
        Reject(Pack, !bKeepFiles);
        Finish(FString::Printf(TEXT("%s could not be opened."), *Pack.Name));
        return;
    }
    FCoursePack& LocalPack = Installed.Add(Pack.Id, Pack);
    StampLegacyReceipt(Root / Pack.Id / PendingReceipt, LocalPack);
    Incompatible.Remove(Pack.Id);
    if (Promote(Pack.Id))
        RemoveOtherVersions(Pack.Id, Pack.Version);
    if (!Courses)
    {
        Finish(FString::Printf(TEXT("%s installed. Restart the game to play it."), *Pack.Name));
        return;
    }
    Courses->AddCourse(*Course);
    Finish(FString::Printf(TEXT("%s installed."), *Pack.Name));
}

void UCourseDownloads::Uninstall(const FString& Id)
{
    if (Busy()) return;
    if (!Storage.Available())
    {
        Finish(Storage.Message.IsEmpty() ? FString(TEXT("Reconnect the course drive and restart the game.")) : Storage.Message);
        return;
    }
    if (const FCoursePack* Pack = Incompatible.Find(Id))
    {
        const FString Name = Pack->Name;
        if (!IFileManager::Get().DeleteDirectory(*(Root / Id), false, true))
        {
            Finish(TEXT("Could not remove the incompatible course. Try again."));
            return;
        }
        Incompatible.Remove(Id);
        Rejected.Remove(Id);
        Finish(FString::Printf(TEXT("%s uninstalled."), *Name));
        return;
    }
    if (!Installed.Contains(Id)) return;
    if (!FFileHelper::SaveStringToFile(TEXT("remove"), *(Root / Id / TEXT("remove"))))
    {
        Finish(TEXT("Could not queue course removal.")); return;
    }
    // A mounted pack's files stay open, so they are deleted at the next start; the course leaves the list now.
    const FCoursePack Pack = Installed.FindAndRemoveChecked(Id);
    Removed.Add(Id, Pack);
    if (UGolfCourseSubsystem* Courses = GetGameInstance()->GetSubsystem<UGolfCourseSubsystem>())
        Courses->RemoveCourse(FSoftObjectPath(Mounted.FindChecked(Id).Definition));
    Finish(FString::Printf(TEXT("%s removed. Its files are deleted when the game next starts."), *Pack.Name));
}
