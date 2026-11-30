// SPDX-License-Identifier: MIT
#include "UI/Common/FolderPicker.h"
#include "Async/Async.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <shobjidl.h>
#include "Windows/HideWindowsPlatformTypes.h"
#elif PLATFORM_LINUX
#include "SDL3/SDL_dialog.h"
#include "SDL3/SDL_error.h"
#endif

namespace FolderPicker
{
    namespace
    {
#if WITH_DEV_AUTOMATION_TESTS
        TFunction<TOptional<FString>()> TestChooser;
#endif

        /** The game window's native handle, for the chooser to sit over; null without Slate. */
        void* ParentWindow()
        {
            return FSlateApplication::IsInitialized()
                ? const_cast<void*>(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr))
                : nullptr;
        }

#if PLATFORM_WINDOWS
        /** The shell's IFileOpenDialog, as the editor's DesktopPlatform uses, without that developer-only module. */
        bool PickWindows(const FString& Title, const FString& Start, FString& OutFolder)
        {
            const bool bComStarted = FWindowsPlatformMisc::CoInitialize();
            bool bPicked = false;
            IFileOpenDialog* Dialog = nullptr;
            if (SUCCEEDED(CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Dialog))))
            {
                DWORD Options = 0;
                Dialog->GetOptions(&Options);
                Dialog->SetOptions(Options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
                Dialog->SetTitle(*Title);
                FString StartFolder = FPaths::ConvertRelativePathToFull(Start);
                FPaths::MakePlatformFilename(StartFolder);
                IShellItem* StartItem = nullptr;
                if (!StartFolder.IsEmpty() && SUCCEEDED(SHCreateItemFromParsingName(*StartFolder, nullptr, IID_PPV_ARGS(&StartItem))))
                {
                    Dialog->SetFolder(StartItem);
                    StartItem->Release();
                }
                IShellItem* Result = nullptr;
                if (SUCCEEDED(Dialog->Show(static_cast<HWND>(ParentWindow()))) && SUCCEEDED(Dialog->GetResult(&Result)))
                {
                    PWSTR Path = nullptr;
                    if (SUCCEEDED(Result->GetDisplayName(SIGDN_FILESYSPATH, &Path)))
                    {
                        OutFolder = Path;
                        CoTaskMemFree(Path);
                        bPicked = true;
                    }
                    Result->Release();
                }
                Dialog->Release();
            }
            if (bComStarted)
                FWindowsPlatformMisc::CoUninitialize();
            return bPicked;
        }
#elif PLATFORM_LINUX
        /** What SDL's callback needs to answer on the game thread; freed by the callback. */
        struct FLinuxRequest
        {
            TFunction<void(const FString&)> OnPicked, OnError;
            /** The start folder as UTF-8, kept for as long as the chooser may read it. */
            TArray<ANSICHAR> StartUtf8;
        };

        /** SDL calls this once, possibly on another thread: a null list is an error, an empty one a cancel. */
        void SDLCALL OnLinuxChoice(void* UserData, const char* const* FileList, int)
        {
            TUniquePtr<FLinuxRequest> Request(static_cast<FLinuxRequest*>(UserData));
            const bool bError = FileList == nullptr;
            const bool bPicked = !bError && FileList[0] != nullptr;
            const FString Answer = bError ? FString(UTF8_TO_TCHAR(SDL_GetError())) : bPicked ? FString(UTF8_TO_TCHAR(FileList[0])) : FString();
            AsyncTask(ENamedThreads::GameThread, [Request = MoveTemp(Request), bError, bPicked, Answer]
            {
                if (bError)
                    Request->OnError(Answer.IsEmpty() ? FString(TEXT("No folder chooser is available on this desktop.")) : FString::Printf(TEXT("No folder chooser is available on this desktop (%s)."), *Answer));
                else if (bPicked)
                    Request->OnPicked(Answer);
            });
        }
#endif
    }

    bool Supported() { return PLATFORM_WINDOWS || PLATFORM_LINUX; }

    void Pick(const FString& Title, const FString& Start, TFunction<void(const FString&)> OnPicked, TFunction<void(const FString&)> OnError)
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (TestChooser)
        {
            if (const TOptional<FString> Chosen = TestChooser())
                OnPicked(*Chosen);
            return;
        }
#endif
#if PLATFORM_WINDOWS
        FString Folder;
        if (PickWindows(Title, Start, Folder))
            OnPicked(Folder);
#elif PLATFORM_LINUX
        // SDL owns the chooser until it answers; the request travels with it and comes back to the game thread.
        auto* Request = new FLinuxRequest{MoveTemp(OnPicked), MoveTemp(OnError), {}};
        const FString StartFolder = Start.IsEmpty() ? FString() : FPaths::ConvertRelativePathToFull(Start);
        if (!StartFolder.IsEmpty())
        {
            const FTCHARToUTF8 Utf8(*StartFolder);
            Request->StartUtf8.Append(Utf8.Get(), Utf8.Length());
            Request->StartUtf8.Add('\0');
        }
        SDL_ShowOpenFolderDialog(&OnLinuxChoice, Request, static_cast<SDL_Window*>(ParentWindow()),
            Request->StartUtf8.IsEmpty() ? nullptr : Request->StartUtf8.GetData(), false);
#else
        OnError(TEXT("This system has no folder chooser."));
#endif
    }

#if WITH_DEV_AUTOMATION_TESTS
    void SetForTests(TFunction<TOptional<FString>()> Chooser)
    {
        TestChooser = MoveTemp(Chooser);
    }
#endif
}
