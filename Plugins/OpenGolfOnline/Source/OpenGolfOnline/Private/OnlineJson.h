// SPDX-License-Identifier: MIT
#pragma once
#include "Dom/JsonObject.h"
#include "OnlineTransport.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "GenericPlatform/GenericPlatformHttp.h"

namespace OpenGolfOnline
{
    inline bool SuccessReply(const FHttpResult& R) { return R.bConnected && R.Status >= 200 && R.Status < 300; }
    inline FString Json(const TSharedRef<FJsonObject>& Object)
    {
        FString Text;
        FJsonSerializer::Serialize(Object, TJsonWriterFactory<>::Create(&Text));
        return Text;
    }
    inline TSharedPtr<FJsonObject> Object(const FString& Text)
    {
        TSharedPtr<FJsonObject> Result;
        FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Result, FJsonSerializer::EFlags::StoreNumbersAsStrings);
        return Result;
    }
    inline FString Text(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
    {
        FString Value;
        if (Object) Object->TryGetStringField(Key, Value);
        return Value;
    }
    inline double Number(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, double Default = 0)
    {
        double Value;
        return Object && Object->TryGetNumberField(Key, Value) && FMath::IsFinite(Value) ? Value : Default;
    }
    /** Display names are at most this long, as the login service's name is shortened for one. */
    inline constexpr int32 MaxIdentityNameLength = 40;
    inline bool ValidDisplayName(const FString& Name)
    {
        if (Name.Len() > MaxIdentityNameLength || Name.TrimStartAndEnd().IsEmpty())
            return false;
        for (TCHAR C : Name)
            if (C < 32 || C == 127) return false;
        return true;
    }
    /** The login service's name for an account (its userinfo "name"), shortened to a display name. */
    inline FString IdentityName(const TSharedPtr<FJsonObject>& User) { return Text(User, TEXT("name")).Left(MaxIdentityNameLength); }
    /** The profile /sync body: the login service's name seeds a new profile's display name; an existing one is kept. */
    inline FString SyncBody(const FString& DisplayNameHint)
    {
        const TSharedRef<FJsonObject> Body = MakeShared<FJsonObject>();
        if (DisplayNameHint.IsEmpty()) Body->SetField(TEXT("display_name_hint"), MakeShared<FJsonValueNull>());
        else Body->SetStringField(TEXT("display_name_hint"), DisplayNameHint);
        return Json(Body);
    }
    inline FString Form(const TArray<TPair<FString, FString>>& Values)
    {
        FString Result;
        for (const auto& Value : Values)
        {
            if (!Result.IsEmpty()) Result += TEXT("&");
            Result += FGenericPlatformHttp::UrlEncode(Value.Key) + TEXT("=") + FGenericPlatformHttp::UrlEncode(Value.Value);
        }
        return Result;
    }
}
