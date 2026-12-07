// SPDX-License-Identifier: MIT
#include "Course/CourseLibraryFiles.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <filesystem>
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#else
#include <sys/stat.h>
#endif

namespace CourseLibraryFilesDetail
{
    namespace fs = std::filesystem;
    /** The record's name for the standard folder, which moves with the game's own folder. */
    const TCHAR* const DefaultToken = TEXT("<default>");
    const TCHAR* const BookkeepingPrefix = TEXT(".uopengolf-");
    constexpr int64 Megabyte = 1024 * 1024;

    auto& Files() { return IFileManager::Get(); }
    fs::path Native(const FString& Path)
    {
        const FTCHARToUTF8 Utf8(*Path);
        return fs::path(std::u8string(reinterpret_cast<const char8_t*>(Utf8.Get()), Utf8.Length()));
    }
    FString FromNative(const fs::path& Path)
    {
        const auto Text = Path.generic_u8string();
        return UTF8_TO_TCHAR(reinterpret_cast<const char*>(Text.c_str()));
    }
    /** The path with every link that exists resolved. */
    FString Resolved(const FString& Path)
    {
        std::error_code Error;
        const fs::path Result = fs::weakly_canonical(Native(CourseLibrary::Full(Path)), Error);
        if (Error) return CourseLibrary::Full(Path);
        FString Text = FromNative(Result);
        FPaths::NormalizeDirectoryName(Text);
        return Text;
    }
    /** An absolute path that ends in InstalledCourses: the only shape a library folder takes. */
    bool IsLibraryPath(const FString& Path)
    {
        return !FPaths::IsRelative(Path) && FPaths::GetCleanFilename(Path) == TEXT("InstalledCourses");
    }
}

const TCHAR* const CourseLibrary::MarkerName = TEXT(".uopengolf-library");

FString CourseLibrary::PartName(const FString& Key)
{
    return CourseLibraryFilesDetail::BookkeepingPrefix + FString(TEXT("part-")) + Key;
}

FString CourseLibrary::ManifestName(const FString& Key)
{
    return CourseLibraryFilesDetail::BookkeepingPrefix + FString(TEXT("manifest-")) + Key + TEXT(".json");
}

bool CourseLibrary::IsBookkeeping(const FString& RelativePath)
{
    using namespace CourseLibraryFilesDetail;
    return !RelativePath.Contains(TEXT("/")) && RelativePath.StartsWith(BookkeepingPrefix, ESearchCase::CaseSensitive);
}

FString CourseLibrary::Full(const FString& Path)
{
    FString Result = FPaths::ConvertRelativePathToFull(Path);
    FPaths::NormalizeDirectoryName(Result);
    FPaths::CollapseRelativeDirectories(Result);
    return Result;
}

bool CourseLibrary::IsLink(const FString& Path)
{
#if PLATFORM_WINDOWS
    // Only symbolic links and junctions redirect a path; other reparse points, such as OneDrive files, do not.
    FString Windows = Full(Path);
    Windows.ReplaceInline(TEXT("/"), TEXT("\\"));
    WIN32_FIND_DATAW Data;
    const HANDLE Find = FindFirstFileW(*Windows, &Data);
    if (Find == INVALID_HANDLE_VALUE) return false;
    FindClose(Find);
    return (Data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
        (Data.dwReserved0 == IO_REPARSE_TAG_SYMLINK || Data.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT);
#else
    // lstat, not stat: the engine's IsSymlink follows the link and so never reports one.
    struct stat Info;
    return lstat(TCHAR_TO_UTF8(*Full(Path)), &Info) == 0 && S_ISLNK(Info.st_mode);
#endif
}

bool CourseLibrary::SamePlace(const FString& A, const FString& B)
{
    using namespace CourseLibraryFilesDetail;
    return FPaths::IsSamePath(Resolved(A), Resolved(B));
}

bool CourseLibrary::Related(const FString& A, const FString& B)
{
    using namespace CourseLibraryFilesDetail;
    const FString First = Resolved(A), Second = Resolved(B);
    return FPaths::IsSamePath(First, Second) || FPaths::IsUnderDirectory(First, Second) || FPaths::IsUnderDirectory(Second, First);
}

bool CourseLibrary::List(const FString& Root, TArray<FString>& OutFiles, TArray<FString>& OutFolders)
{
    using namespace CourseLibraryFilesDetail;
    if (IsLink(Root)) return false;
    // Visit disk entries directly so packed game assets cannot appear in a library.
    std::error_code Error;
    const fs::path Base = Native(Root);
    fs::recursive_directory_iterator It(Base, Error), End;
    while (!Error && It != End)
    {
        const FString Relative = FromNative(It->path().lexically_relative(Base));
        if (IsLink(Root / Relative)) return false;
        if (It->is_directory(Error)) OutFolders.Add(Relative);
        else if (It->is_regular_file(Error)) OutFiles.Add(Relative);
        else return false;
        It.increment(Error);
    }
    return !Error;
}

bool CourseLibrary::Empty(const FString& Path)
{
    using namespace CourseLibraryFilesDetail;
    if (Files().FileExists(*Path) || IsLink(Path)) return false;
    if (!Files().DirectoryExists(*Path)) return true;
    TArray<FString> Entries, Folders;
    return List(Path, Entries, Folders) && Entries.IsEmpty() && Folders.IsEmpty();
}

bool CourseLibrary::Matches(const FString& Path, const FString& Key)
{
    if (Key.IsEmpty()) return true;
    FString Value;
    const FString Marker = Path / MarkerName;
    return !IsLink(Path) && !IsLink(Marker) && FFileHelper::LoadFileToString(Value, *Marker) && Value == Key;
}

int64 CourseLibrary::CourseBytes(const FString& Root)
{
    using namespace CourseLibraryFilesDetail;
    if (!Files().DirectoryExists(*Root)) return 0;
    TArray<FString> Paths, Folders;
    if (!List(Root, Paths, Folders)) return -1;
    int64 Total = 0;
    for (const FString& Path : Paths)
        if (!IsBookkeeping(Path)) Total += FMath::Max<int64>(Files().FileSize(*(Root / Path)), 0);
    return Total;
}

int64 CourseLibrary::FreeBytes(const FString& Folder)
{
    uint64 Total = 0, Free = 0;
    if (!FPlatformMisc::GetDiskTotalAndFreeSpace(Folder, Total, Free)) return -1;
    return static_cast<int64>(FMath::Min<uint64>(Free, static_cast<uint64>(MAX_int64)));
}

FString CourseLibrary::SpaceProblem(const FString& Folder, int64 Bytes)
{
    using namespace CourseLibraryFilesDetail;
    const int64 Free = FreeBytes(Folder);
    if (Bytes <= 0 || Free < 0 || Free >= Bytes) return {};
    return FString::Printf(TEXT("The course library needs %lld MB free there; it has %lld MB."),
        (Bytes + Megabyte - 1) / Megabyte, Free / Megabyte);
}

bool CourseLibrary::WriteAtomically(const FString& Path, const FString& Text)
{
    using namespace CourseLibraryFilesDetail;
    const FString Temp = Path + TEXT(".tmp");
    if (!FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
    std::error_code Error;
    fs::rename(Native(Temp), Native(Path), Error);
    return !Error;
}

bool CourseLibrary::SaveRecord(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State)
{
    using namespace CourseLibraryFilesDetail;
    auto Token = [&Places](const FString& Path)
    {
        return !Path.IsEmpty() && FPaths::IsSamePath(Path, Places.Default) ? FString(DefaultToken) : Path;
    };
    const auto Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("active"), Token(State.Active));
    Data->SetStringField(TEXT("active_key"), State.ActiveKey);
    Data->SetStringField(TEXT("pending"), Token(State.Pending));
    Data->SetStringField(TEXT("move_key"), State.MoveKey);
    Data->SetStringField(TEXT("previous"), Token(State.Previous));
    Data->SetStringField(TEXT("previous_key"), State.PreviousKey);
    FString Json;
    FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Json));
    return WriteAtomically(Places.Record, Json);
}

bool CourseLibrary::LoadRecord(const FCourseLibraryPlaces& Places, FCourseLibraryState& Out)
{
    using namespace CourseLibraryFilesDetail;
    FString Json;
    TSharedPtr<FJsonObject> Data;
    FCourseLibraryState State;
    if (!FFileHelper::LoadFileToString(Json, *Places.Record) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Data) || !Data.IsValid() ||
        !Data->TryGetStringField(TEXT("active"), State.Active) || !Data->TryGetStringField(TEXT("active_key"), State.ActiveKey) ||
        !Data->TryGetStringField(TEXT("pending"), State.Pending) || !Data->TryGetStringField(TEXT("move_key"), State.MoveKey) ||
        !Data->TryGetStringField(TEXT("previous"), State.Previous) || !Data->TryGetStringField(TEXT("previous_key"), State.PreviousKey))
        return false;
    for (FString* Path : {&State.Active, &State.Pending, &State.Previous})
        if (*Path == DefaultToken) *Path = Places.Default;
    const bool bValid = IsLibraryPath(State.Active) && (!State.ActiveKey.IsEmpty() || FPaths::IsSamePath(State.Active, Places.Default)) &&
        (State.Pending.IsEmpty() || (IsLibraryPath(State.Pending) && !State.MoveKey.IsEmpty() && !Related(State.Active, State.Pending))) &&
        (State.Previous.IsEmpty() || (IsLibraryPath(State.Previous) && !Related(State.Active, State.Previous)));
    if (!bValid) return false;
    Out = MoveTemp(State);
    return true;
}

CourseLibrary::FManifest CourseLibrary::LoadManifest(const FString& Library, const FString& Key)
{
    FManifest Manifest;
    FString Json;
    TSharedPtr<FJsonObject> Data;
    const FString Path = Library / ManifestName(Key);
    if (Key.IsEmpty() || IsLink(Path) || !FFileHelper::LoadFileToString(Json, *Path) ||
        !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Data) || !Data.IsValid())
        return Manifest;
    for (const auto& Pair : Data->Values)
    {
        const TSharedPtr<FJsonObject>* Entry = nullptr;
        FManifestEntry Value;
        if (Pair.Value->TryGetObject(Entry) && (*Entry)->TryGetNumberField(TEXT("size"), Value.Size) &&
            (*Entry)->TryGetStringField(TEXT("sha256"), Value.Sha256) && Value.Sha256.Len() == 64)
            Manifest.Add(FString(Pair.Key.ToView()), MoveTemp(Value));
    }
    return Manifest;
}

bool CourseLibrary::SaveManifest(const FString& Library, const FString& Key, const FManifest& Manifest)
{
    const auto Data = MakeShared<FJsonObject>();
    for (const auto& Pair : Manifest)
    {
        const auto Entry = MakeShared<FJsonObject>();
        Entry->SetNumberField(TEXT("size"), static_cast<double>(Pair.Value.Size));
        Entry->SetStringField(TEXT("sha256"), Pair.Value.Sha256);
        Data->SetObjectField(Pair.Key, Entry);
    }
    FString Json;
    FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Json));
    return WriteAtomically(Library / ManifestName(Key), Json);
}
