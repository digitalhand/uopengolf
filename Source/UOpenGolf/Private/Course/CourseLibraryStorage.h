// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
#include "HAL/CriticalSection.h"

class FCourseLibraryStorage
{
public:
    void Start(const FString& SavedDirectory);
    void Close() { ProfileLock.Reset(); }
    FString Queue(const FString& Parent);
    FString Cancel();
    bool Available() const;
    bool IsDefault() const { return Active == Default; }
    FString Active, Pending, Message;

private:
    bool Save() const;
    FString MoveOnStartup();
    FString FinishCleanup();
    FString Default, Record, ActiveKey, MoveKey, Previous, PreviousKey;
    TUniquePtr<FSystemWideCriticalSection> ProfileLock;
    bool bReadable = true;
};
