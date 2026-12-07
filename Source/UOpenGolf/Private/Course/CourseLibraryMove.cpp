// SPDX-License-Identifier: MIT
#include "Course/CourseLibraryMove.h"
#include "FileCommit.h"
#include "GameUpdateHash.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace CourseLibraryMoveDetail
{
    using namespace CourseLibrary;
    auto& Files() { return IFileManager::Get(); }
    FString Hash(const FString& Path) { return GameUpdate::Sha256OfFile(Path); }

    bool Has(const TArray<FString>& Paths, const FString& Path)
    {
        return Paths.ContainsByPredicate([&Path](const FString& Item) { return Item.Equals(Path, ESearchCase::CaseSensitive); });
    }
    /** The file at Path is the one the manifest recorded under Relative: same size and SHA-256. */
    bool IsRecorded(const FManifest& Manifest, const FString& Relative, const FString& Path)
    {
        const FManifestEntry* Entry = Manifest.Find(Relative);
        return Entry && Files().FileSize(*Path) == Entry->Size && Hash(Path) == Entry->Sha256;
    }
    /** Deletes folders from the deepest up. A folder that still holds something stays. */
    void DeleteEmptyFolders(const FString& Root, const TArray<FString>& Folders)
    {
        for (int32 Index = Folders.Num() - 1; Index >= 0; --Index)
            Files().DeleteDirectory(*(Root / Folders[Index]), false, false);
    }
    FString Foreign(const FString& Path)
    {
        return TEXT("A file at the destination is not part of the course library: ") + Path +
            TEXT(". Move it out, or cancel the move or choose another folder.");
    }
    FString LeftBehind(const FString& Folder)
    {
        return TEXT("Files that are not part of the course library were left in ") + Folder + TEXT(".");
    }
    FCourseLibraryResult Keep(const FCourseLibraryState& State, const FString& Message) { return {State, Message}; }
}

FCourseLibraryResult CourseLibrary::RunStartupWork(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State,
    FCourseLibraryProgress& Progress, const TFunction<void(const FString&)>& BeforeCommit)
{
    using namespace CourseLibraryMoveDetail;
    FCourseLibraryResult Cleared{State, {}};
    if (!State.Previous.IsEmpty())
    {
        // A move the player asked for since takes priority over a folder that keeps refusing to clear.
        Cleared = FinishCleanup(Places, State, !State.Pending.IsEmpty());
        if (!Cleared.State.Previous.IsEmpty()) return Cleared;
    }
    if (Cleared.State.Pending.IsEmpty() || Progress.bStop) return Cleared;
    FCourseLibraryResult Moved = Move(Places, Cleared.State, Progress, BeforeCommit);
    if (Moved.Message.IsEmpty()) Moved.Message = Cleared.Message;
    return Moved;
}

FCourseLibraryResult CourseLibrary::Move(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State,
    FCourseLibraryProgress& Progress, const TFunction<void(const FString&)>& BeforeCommit)
{
    using namespace CourseLibraryMoveDetail;
    const FString& From = State.Active;
    const FString& To = State.Pending;
    const FString Failed = TEXT("Could not move the course library to ") + To + TEXT(". The next start tries again.");
    if (!Files().DirectoryExists(*FPaths::GetPath(To)))
        return Keep(State, TEXT("The course folder's drive is unavailable: ") + To + TEXT(". Reconnect it and restart, or cancel the move."));
    if (IsLink(From) || IsLink(To) || Related(From, To))
        return Keep(State, TEXT("Choose a folder outside the current course library, without linked folders."));
    TArray<FString> Sources, Folders;
    if (Files().DirectoryExists(*From) && !List(From, Sources, Folders))
        return Keep(State, TEXT("The course library contains a linked or unreadable item, so it was not moved."));
    Sources.RemoveAll([](const FString& Path) { return IsBookkeeping(Path); });
    if (!Matches(To, State.MoveKey))
    {
        if (!Empty(To)) return Keep(State, TEXT("The destination is not empty: ") + To + TEXT(". Empty it or choose another folder."));
        if (!Files().MakeDirectory(*To, true) ||
            !FFileHelper::SaveStringToFile(State.MoveKey, *(To / MarkerName), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
                &Files(), FILEWRITE_NoReplaceExisting))
            return Keep(State, Failed);
    }
    TArray<FString> Existing, Made;
    if (!List(To, Existing, Made)) return Keep(State, Failed);
    Existing.RemoveAll([](const FString& Path) { return IsBookkeeping(Path); });
    FManifest Manifest = LoadManifest(To, State.MoveKey);
    // An earlier attempt's files are ours only when the manifest recorded them; anything else is the player's.
    int64 Needed = 0;
    for (const FString& Path : Sources) Needed += FMath::Max<int64>(Files().FileSize(*(From / Path)), 0);
    for (const FString& Path : Existing)
    {
        const FManifestEntry* Entry = Manifest.Find(Path);
        if (!Entry || Files().FileSize(*(To / Path)) != Entry->Size) return Keep(State, Foreign(To / Path));
        if (Has(Sources, Path)) Needed -= Entry->Size;
    }
    const FString Space = SpaceProblem(To, Needed);
    if (!Space.IsEmpty()) return Keep(State, Space);
    for (const FString& Path : Folders)
        if (!Files().MakeDirectory(*(To / Path), true)) return Keep(State, Failed);
    Progress.Total = Sources.Num();
    Progress.Done = 0;
    const FString Temp = To / PartName(State.MoveKey);
    for (const FString& Path : Sources)
    {
        if (Progress.bStop) return Keep(State, {});
        const FString Source = From / Path, Destination = To / Path;
        const FString SourceHash = Hash(Source);
        if (SourceHash.IsEmpty()) return Keep(State, Failed);
        if (Files().FileExists(*Destination))
        {
            const FManifestEntry* Entry = Manifest.Find(Path);
            const FString Copied = Hash(Destination);
            if (!Entry || Copied != Entry->Sha256) return Keep(State, Foreign(Destination));
            if (Copied == SourceHash)
            {
                ++Progress.Done;
                continue;
            }
            // The library changed since an earlier attempt copied this file.
            Manifest.Remove(Path);
            if (!Files().Delete(*Destination, false, true) || !SaveManifest(To, State.MoveKey, Manifest)) return Keep(State, Failed);
        }
        if (!Files().Delete(*Temp, false, true) || Files().Copy(*Temp, *Source) != COPY_OK || Hash(Temp) != SourceHash)
            return Keep(State, Failed);
        if (BeforeCommit) BeforeCommit(Destination);
        if (!FileCommit::FinalizeWithoutReplacing(Temp, Destination))
        {
            if (Files().FileExists(*Destination))
                return Keep(State, TEXT("A file appeared at the destination during the move: ") + Destination + TEXT(". Move it out, or cancel the move."));
            return Keep(State, Failed);
        }
        Manifest.Add(Path, {Files().FileSize(*Destination), SourceHash});
        if (!SaveManifest(To, State.MoveKey, Manifest)) return Keep(State, Failed);
        ++Progress.Done;
    }
    // Files an earlier attempt copied that the library no longer has.
    for (const FString& Path : Existing)
    {
        if (Has(Sources, Path)) continue;
        if (!IsRecorded(Manifest, Path, To / Path)) return Keep(State, Foreign(To / Path));
        Manifest.Remove(Path);
        if (!Files().Delete(*(To / Path), false, true) || !SaveManifest(To, State.MoveKey, Manifest)) return Keep(State, Failed);
    }
    for (int32 Index = Made.Num() - 1; Index >= 0; --Index)
        if (!Has(Folders, Made[Index])) Files().DeleteDirectory(*(To / Made[Index]), false, false);
    Files().Delete(*Temp, false, true, true);
    FCourseLibraryState Moved = State;
    Moved.Previous = State.Active;
    Moved.PreviousKey = State.ActiveKey;
    Moved.Active = State.Pending;
    Moved.ActiveKey = State.MoveKey;
    Moved.Pending.Empty();
    Moved.MoveKey.Empty();
    if (!SaveRecord(Places, Moved)) return Keep(State, TEXT("Could not record the verified course move. The next start tries again."));
    return FinishCleanup(Places, Moved, false);
}

FCourseLibraryResult CourseLibrary::FinishCleanup(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State,
    bool bAbandonOnFailure)
{
    using namespace CourseLibraryMoveDetail;
    const FString& Old = State.Previous;
    const FManifest Manifest = LoadManifest(State.Active, State.ActiveKey);
    bool bFailed = false, bLeft = false;
    TArray<FString> Paths, Folders;
    if (Files().DirectoryExists(*Old))
    {
        // A folder that is not provably the old library is left alone.
        if (IsLink(Old) || !Matches(Old, State.PreviousKey) || !List(Old, Paths, Folders))
            bLeft = true;
        else
        {
            for (const FString& Path : Paths)
            {
                if (IsBookkeeping(Path)) continue;
                if (!IsRecorded(Manifest, Path, Old / Path)) bLeft = true;
                else if (!Files().Delete(*(Old / Path), false, true)) bFailed = true;
            }
            if (!bFailed)
            {
                for (const FString& Path : Paths)
                    if (IsBookkeeping(Path)) Files().Delete(*(Old / Path), false, true, true);
                DeleteEmptyFolders(Old, Folders);
                Files().DeleteDirectory(*Old, false, false);
            }
        }
    }
    if (bFailed && !bAbandonOnFailure)
        return Keep(State, TEXT("The new course library is active. Could not clear the previous folder ") + Old +
            TEXT("; the next start tries again."));
    FCourseLibraryState Cleared = State;
    Cleared.Previous.Empty();
    Cleared.PreviousKey.Empty();
    if (!SaveRecord(Places, Cleared))
        return Keep(State, TEXT("The new course library is active. Could not record that ") + Old + TEXT(" was cleared."));
    Files().Delete(*(State.Active / ManifestName(State.ActiveKey)), false, true, true);
    if (bFailed)
        return Keep(Cleared, TEXT("The new course library is active. Some files in ") + Old + TEXT(" could not be deleted; delete that folder yourself."));
    return Keep(Cleared, bLeft ? LeftBehind(Old) : FString());
}

bool CourseLibrary::ClearPartialCopy(const FCourseLibraryState& State, FString& OutMessage)
{
    using namespace CourseLibraryMoveDetail;
    OutMessage.Empty();
    const FString& Copy = State.Pending;
    if (Copy.IsEmpty() || State.MoveKey.IsEmpty() || !Files().DirectoryExists(*Copy) || !Matches(Copy, State.MoveKey))
        return true;
    TArray<FString> Paths, Folders;
    if (!List(Copy, Paths, Folders))
    {
        OutMessage = TEXT("Could not inspect the partial course copy in ") + Copy + TEXT(".");
        return false;
    }
    // Sizes are enough here: the manifest only names files this move wrote into a folder it created.
    const FManifest Manifest = LoadManifest(Copy, State.MoveKey);
    bool bLeft = false;
    for (const FString& Path : Paths)
    {
        if (IsBookkeeping(Path)) continue;
        const FManifestEntry* Entry = Manifest.Find(Path);
        if (!Entry || Files().FileSize(*(Copy / Path)) != Entry->Size)
        {
            bLeft = true;
            continue;
        }
        if (!Files().Delete(*(Copy / Path), false, true))
        {
            OutMessage = TEXT("Could not clear the partial course copy in ") + Copy + TEXT(".");
            return false;
        }
    }
    for (const FString& Path : Paths)
    {
        if (IsBookkeeping(Path) && !Files().Delete(*(Copy / Path), false, true))
        {
            OutMessage = TEXT("Could not clear the partial course copy in ") + Copy + TEXT(".");
            return false;
        }
    }
    DeleteEmptyFolders(Copy, Folders);
    Files().DeleteDirectory(*Copy, false, false);
    if (bLeft) OutMessage = LeftBehind(Copy);
    return true;
}
