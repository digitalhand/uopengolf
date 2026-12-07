// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"

namespace FileCommit
{
    using FLinkFunction = int (*)(const char*, const char*);
    bool FinalizeWithoutReplacing(const FString& Temp, const FString& Path, FLinkFunction Link = nullptr);
}
