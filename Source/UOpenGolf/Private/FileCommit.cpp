// SPDX-License-Identifier: MIT
#include "FileCommit.h"
#include "HAL/FileManager.h"

#if PLATFORM_LINUX
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace FileCommit
{
    bool FinalizeWithoutReplacing(const FString& Temp, const FString& Path, [[maybe_unused]] FLinkFunction Link)
    {
#if PLATFORM_LINUX
        // POSIX rename() silently replaces the target, so link (which fails on an existing path) and then unlink.
        const int Result = (Link ? Link : &link)(TCHAR_TO_UTF8(*Temp), TCHAR_TO_UTF8(*Path));
        const int LinkError = errno;
        if (Result == 0)
        {
            // The destination is already committed even if the temporary name survives.
            unlink(TCHAR_TO_UTF8(*Temp));
            return true;
        }
        // Any other failure, an existing record (EEXIST) above all, must not fall through to a move.
        if (LinkError != EPERM && LinkError != ENOTSUP && LinkError != ENOSYS)
        {
            return false;
        }
        // IFileManager::Move cannot refuse an existing target on Linux (it renames), so ask the kernel.
        return renameat2(AT_FDCWD, TCHAR_TO_UTF8(*Temp), AT_FDCWD, TCHAR_TO_UTF8(*Path), RENAME_NOREPLACE) == 0;
#else
        return IFileManager::Get().Move(*Path, *Temp, false, false, false, true);
#endif
    }
}
