// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

/** Where the course library is, where it is moving, and the old copy a finished move still has to clear. */
struct FCourseLibraryState
{
    FString Active, ActiveKey, Pending, MoveKey, Previous, PreviousKey;
};

/** The game's own places: the standard library folder, and the record that says where the library is. */
struct FCourseLibraryPlaces
{
    FString Default, Record;
};

/** Disk helpers for the course library: paths compared as they resolve, links refused, and the copy manifest. */
namespace CourseLibrary
{
    /** At a library's top level: the marker that holds the library's key. */
    extern const TCHAR* const MarkerName;
    /** At a destination's top level: the file being copied, and the record of the files already copied. */
    FString PartName(const FString& Key);
    FString ManifestName(const FString& Key);
    /** A top-level file the game keeps for itself. It is never copied or counted as course data. */
    bool IsBookkeeping(const FString& RelativePath);

    FString Full(const FString& Path);
    /** Whether the path itself is a symbolic link or, on Windows, a junction. Ancestor folders are not checked. */
    bool IsLink(const FString& Path);
    /** Whether A and B are the same folder once links are resolved. */
    bool SamePlace(const FString& A, const FString& B);
    /** Whether A and B are the same folder, or one is inside the other, once links are resolved. */
    bool Related(const FString& A, const FString& B);
    /** Every file and folder under Root, relative to it. False on any link, special file or read error. */
    bool List(const FString& Root, TArray<FString>& Files, TArray<FString>& Folders);
    /** Missing, or an existing folder with nothing in it. */
    bool Empty(const FString& Path);
    /** The folder's marker holds Key. Any folder matches an empty Key. */
    bool Matches(const FString& Path, const FString& Key);
    /** Bytes in the library's course files, or -1 when it cannot be listed. */
    int64 CourseBytes(const FString& Root);
    /** Free bytes on the drive that holds Folder, an existing folder; -1 when unknown. */
    int64 FreeBytes(const FString& Folder);
    /** "The course library needs N MB free there; it has M MB.", or empty when Bytes fit in Folder's drive. */
    FString SpaceProblem(const FString& Folder, int64 Bytes);
    /** Writes Text as UTF-8 through a temporary file, so a reader sees either the old text or the new. */
    bool WriteAtomically(const FString& Path, const FString& Text);

    /** Writes State to the record. The standard folder is saved as a token, so the game's own folder can move. */
    bool SaveRecord(const FCourseLibraryPlaces& Places, const FCourseLibraryState& State);
    /** Reads the record. False when it cannot be read or names folders that overlap. */
    bool LoadRecord(const FCourseLibraryPlaces& Places, FCourseLibraryState& Out);

    struct FManifestEntry
    {
        int64 Size = 0;
        FString Sha256;
    };
    /** The files a move copied into a library, by path relative to it. */
    using FManifest = TMap<FString, FManifestEntry>;
    FManifest LoadManifest(const FString& Library, const FString& Key);
    bool SaveManifest(const FString& Library, const FString& Key, const FManifest& Manifest);
}
