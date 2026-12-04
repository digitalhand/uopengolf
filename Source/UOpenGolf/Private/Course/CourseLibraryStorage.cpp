// SPDX-License-Identifier: MIT
#include "Course/CourseLibraryStorage.h"
#include "Dom/JsonObject.h"
#include "GameUpdateHash.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <filesystem>

namespace
{
    namespace fs = std::filesystem;
    const FString Marker = TEXT(".uopengolf-library");
    auto& Files() { return IFileManager::Get(); }
    FString Full(const FString& Path)
    {
        FString Result = FPaths::ConvertRelativePathToFull(Path);
        FPaths::NormalizeDirectoryName(Result);
        FPaths::CollapseRelativeDirectories(Result);
        return Result;
    }
    bool Linked(const FString& Path)
    {
        FString Part = Path;
        while (!Part.IsEmpty())
        {
            if (Files().IsSymlink(*Part)) return true;
            const FString Next = FPaths::GetPath(Part);
            if (Next == Part) break;
            Part = Next;
        }
        return false;
    }
    bool Matches(const FString& Path, const FString& Key)
    {
        if (Key.IsEmpty()) return true;
        FString Value;
        return !Linked(Path / Marker) && FFileHelper::LoadFileToString(Value, *(Path / Marker)) && Value == Key;
    }
    bool SameFile(const FString& A, const FString& B)
    {
        if (Files().FileSize(*A) < 0 || Files().FileSize(*A) != Files().FileSize(*B)) return false;
        const FString Hash = GameUpdate::Sha256OfFile(A);
        return !Hash.IsEmpty() && Hash == GameUpdate::Sha256OfFile(B);
    }
    // Visit disk entries directly so packed game assets cannot appear in a library move.
    bool List(const FString& Root, TArray<FString>& Paths, TArray<FString>& Folders)
    {
        std::error_code Error;
        const auto Base = fs::u8path(TCHAR_TO_UTF8(*Root));
        fs::recursive_directory_iterator It(Base, Error), End;
        while (!Error && It != End)
        {
            auto Name = It->path().lexically_relative(Base).generic_u8string();
            const FString Relative(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Name.c_str())));
            if (Linked(Root / Relative)) return false;
            if (It->is_directory(Error)) Folders.Add(Relative);
            else if (It->is_regular_file(Error)) Paths.Add(Relative);
            else return false;
            It.increment(Error);
        }
        return !Error;
    }
    bool Empty(const FString& Path)
    {
        if (Files().FileExists(*Path) || Linked(Path)) return false;
        if (!Files().DirectoryExists(*Path)) return true;
        TArray<FString> Entries, Folders;
        return List(Path, Entries, Folders) && Entries.IsEmpty() && Folders.IsEmpty();
    }
    bool Related(const FString& A, const FString& B)
    {
        return FPaths::IsSamePath(A, B) || FPaths::IsUnderDirectory(A, B) || FPaths::IsUnderDirectory(B, A);
    }
    FString PartName(const FString& Key) { return TEXT(".uopengolf-copy-") + Key; }
}

bool FCourseLibraryStorage::Save() const
{
    const auto Data = MakeShared<FJsonObject>();
    Data->SetStringField(TEXT("active"), Active);
    Data->SetStringField(TEXT("active_key"), ActiveKey);
    Data->SetStringField(TEXT("pending"), Pending);
    Data->SetStringField(TEXT("move_key"), MoveKey);
    Data->SetStringField(TEXT("previous"), Previous);
    Data->SetStringField(TEXT("previous_key"), PreviousKey);
    FString Json;
    FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Json));
    const FString Temp = Record + TEXT(".tmp");
    if (!FFileHelper::SaveStringToFile(Json, *Temp)) return false;
    std::error_code Error;
    fs::rename(fs::u8path(TCHAR_TO_UTF8(*Temp)), fs::u8path(TCHAR_TO_UTF8(*Record)), Error);
    return !Error;
}

bool FCourseLibraryStorage::Available() const
{
    return bReadable && Matches(Active, ActiveKey);
}

void FCourseLibraryStorage::Start(const FString& SavedDirectory)
{
    Default = Full(SavedDirectory / TEXT("InstalledCourses"));
    Active = Default;
    Record = Full(SavedDirectory / TEXT("CourseLibrary.json"));
    ProfileLock = MakeUnique<FSystemWideCriticalSection>(TEXT("UOpenGolfCourses-") + FMD5::HashAnsiString(*Record.ToLower()));
    if (!ProfileLock->IsValid())
    {
        bReadable = false;
        Message = TEXT("Could not lock the course library. Close other copies of the game and restart.");
        return;
    }
    if (!Files().FileExists(*Record)) return;
    FString Json;
    TSharedPtr<FJsonObject> Data;
    bReadable = FFileHelper::LoadFileToString(Json, *Record) &&
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Data) && Data.IsValid() &&
        Data->TryGetStringField(TEXT("active"), Active) && Data->TryGetStringField(TEXT("active_key"), ActiveKey) &&
        Data->TryGetStringField(TEXT("pending"), Pending) && Data->TryGetStringField(TEXT("move_key"), MoveKey) &&
        Data->TryGetStringField(TEXT("previous"), Previous) && Data->TryGetStringField(TEXT("previous_key"), PreviousKey);
    auto Valid = [](const FString& Path){return !FPaths::IsRelative(Path) && FPaths::GetCleanFilename(Path) == TEXT("InstalledCourses");};
    bReadable = bReadable && Valid(Active) && (!ActiveKey.IsEmpty() || Active == Default) &&
        (Pending.IsEmpty() || (Valid(Pending) && !Related(Active, Pending) && !MoveKey.IsEmpty())) &&
        (Previous.IsEmpty() || (Valid(Previous) && !Related(Active, Previous)));
    if (!bReadable) { Message = TEXT("Could not read the saved course library location."); return; }
    if (!Available()) { Message = TEXT("Reconnect the course drive and restart the game: ") + Active; return; }
    if (!Previous.IsEmpty()) Message = FinishCleanup();
    else if (!Pending.IsEmpty()) Message = MoveOnStartup();
}

FString FCourseLibraryStorage::Queue(const FString& Parent)
{
    if (!Available()) return Message.IsEmpty() ? TEXT("The course drive is unavailable.") : Message;
    if (!Previous.IsEmpty()) return TEXT("Restart to finish clearing the previous library.");
    const FString Next = Parent.IsEmpty() ? Default : Full(Parent / TEXT("InstalledCourses"));
    if (FPaths::IsSamePath(Active, Next)) return Cancel();
    if (!Pending.IsEmpty() && FPaths::IsSamePath(Pending, Next)) return {};
    if (!Pending.IsEmpty()) return TEXT("Cancel the pending move before choosing another directory.");
    if (Related(Active, Next) || Linked(Active) || Linked(Next)) return TEXT("Choose a separate course directory without linked folders.");
    if (!Empty(Next)) return TEXT("The destination InstalledCourses directory must be empty.");
    if (!Files().DirectoryExists(*FPaths::GetPath(Next))) return TEXT("The selected drive is unavailable.");
    Pending = Next;
    MoveKey = FGuid::NewGuid().ToString();
    if (!Save()) { Pending.Empty(); MoveKey.Empty(); return TEXT("Could not save the course directory change."); }
    Message.Empty();
    return {};
}

FString FCourseLibraryStorage::Cancel()
{
    if (!bReadable) return Message;
    if (Pending.IsEmpty()) return {};
    // Only discard the copy made for this request. Preserve any files the player added.
    if (Matches(Pending, MoveKey))
    {
        TArray<FString> Paths, Folders;
        if (!List(Pending, Paths, Folders)) return TEXT("Could not inspect the partial course copy.");
        for (const FString& Path : Paths)
            if (Path != Marker && Path != PartName(MoveKey) && !SameFile(Active / Path, Pending / Path))
                return TEXT("The destination contains changed files. Move those files out before cancelling.");
        for (const FString& Path : Paths)
            if (Path != Marker && !Files().Delete(*(Pending / Path), false)) return TEXT("Could not clear the partial course copy.");
        for (int32 I = Folders.Num()-1; I >= 0; --I) Files().DeleteDirectory(*(Pending / Folders[I]), false, false);
        if (!Files().Delete(*(Pending / Marker), false)) return TEXT("Could not remove the partial library marker.");
        Files().DeleteDirectory(*Pending, false, false);
    }
    const FString Old = Pending, Key = MoveKey;
    Pending.Empty(); MoveKey.Empty();
    if (!Save()) { Pending = Old; MoveKey = Key; return TEXT("Could not cancel the course move."); }
    Message.Empty();
    return {};
}

FString FCourseLibraryStorage::MoveOnStartup()
{
    const FString Failed = TEXT("Could not move the course library. Check free space and permissions at ") + Pending;
    if (!Files().DirectoryExists(*FPaths::GetPath(Pending)) || Linked(Active) || Linked(Pending)) return Failed;
    if (!Matches(Pending, MoveKey))
    {
        if (!Empty(Pending) || !Files().MakeDirectory(*Pending, true) ||
            !FFileHelper::SaveStringToFile(MoveKey, *(Pending / Marker), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
                &Files(), FILEWRITE_NoReplaceExisting)) return Failed;
    }
    TArray<FString> Paths, Folders, Copied, Created;
    if ((Files().DirectoryExists(*Active) && !List(Active, Paths, Folders)) || !List(Pending, Copied, Created)) return Failed;
    const FString Part = PartName(MoveKey);
    if (Paths.Contains(Part) || (Paths.Contains(Marker) && ActiveKey.IsEmpty())) return Failed;
    for (const FString& Path : Copied)
        if (Path != Marker && Path != Part && !Paths.Contains(Path)) return Failed;
    for (const FString& Path : Created)
        if (!Folders.Contains(Path)) return Failed;
    for (const FString& Path : Folders)
        if (!Files().MakeDirectory(*(Pending / Path), true)) return Failed;
    for (const FString& Path : Paths)
    {
        if (Path == Marker) continue;
        const FString Source = Active / Path, Dest = Pending / Path, Temp = Pending / Part;
        if (SameFile(Source, Dest)) continue;
        if (Files().FileExists(*Dest)) return TEXT("A file at the destination conflicts with the course library: ") + Dest;
        if (Files().Copy(*Temp, *Source) != COPY_OK || !SameFile(Source, Temp) ||
            !Files().Move(*Dest, *Temp, true)) return Failed;
    }
    Files().Delete(*(Pending / Part), false);
    Previous = Active; PreviousKey = ActiveKey;
    Active = Pending; ActiveKey = MoveKey;
    Pending.Empty(); MoveKey.Empty();
    if (!Save())
    {
        Pending = Active; MoveKey = ActiveKey; Active = Previous; ActiveKey = PreviousKey;
        Previous.Empty(); PreviousKey.Empty();
        return TEXT("Could not record the verified course move.");
    }
    return FinishCleanup();
}

FString FCourseLibraryStorage::FinishCleanup()
{
    const FString Failed = TEXT("The new library is active. Could not clear the previous directory: ") + Previous;
    if (Files().DirectoryExists(*Previous))
    {
        if (Linked(Previous) || (!Matches(Previous, PreviousKey) && !Empty(Previous))) return Failed;
        TArray<FString> Paths, Folders;
        if (!List(Previous, Paths, Folders)) return Failed;
        for (const FString& Path : Paths)
        {
            if (Path == Marker) continue;
            if (!SameFile(Previous / Path, Active / Path) || !Files().Delete(*(Previous / Path), true)) return Failed;
        }
        for (int32 I = Folders.Num()-1; I >= 0; --I)
            if (!Files().DeleteDirectory(*(Previous / Folders[I]), false, false)) return Failed;
        if (!PreviousKey.IsEmpty() && !Files().Delete(*(Previous / Marker), false)) return Failed;
        if (!Files().DeleteDirectory(*Previous, false, false)) return Failed;
    }
    const FString Old = Previous, Key = PreviousKey;
    Previous.Empty(); PreviousKey.Empty();
    if (!Save()) { Previous = Old; PreviousKey = Key; return Failed; }
    return {};
}
