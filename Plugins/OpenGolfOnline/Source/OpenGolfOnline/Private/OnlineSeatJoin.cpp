// SPDX-License-Identifier: MIT
// UOpenGolfOnlineSubsystem's seat join: another golfer takes a round's seat by scanning the QR code with their own
// account, and the pictures of golfers who joined that way.
#include "OpenGolfOnlineSubsystem.h"
#include "OnlineJson.h"
#include "OnlinePicture.h"
#include "Engine/Texture2D.h"
#include "HAL/PlatformTime.h"

using namespace OpenGolfOnline;

namespace OnlineSeatJoinDetail
{
    constexpr int32 MaxGuestSeats = 4;
    constexpr double RetrySeconds = 5.0;
}

void UOpenGolfOnlineSubsystem::BeginSeatJoin(TFunction<void(const FOpenGolfSeatPlayer&)> Joined, const FString& ExpectedId)
{
    EndSeatJoin();
    SeatJoined = MoveTemp(Joined);
    ExpectedSeatId = ExpectedId;
    KeepQrSignInReady();
}

void UOpenGolfOnlineSubsystem::EndSeatJoin()
{
    SeatJoined = {};
    ExpectedSeatId.Empty();
    SeatJoinError.Empty();
    QrWantedUntil = 0;
    QrRetryAt = 0;
    DropQr();
}

void UOpenGolfOnlineSubsystem::RetrySeatJoin(const FString& Message)
{
    DropQr();
    SeatJoinError = Message;
    bQrFailed = true;
    QrRetryAt = FPlatformTime::Seconds() + OnlineSeatJoinDetail::RetrySeconds;
    Touch();
}

bool UOpenGolfOnlineSubsystem::ReadSeatTokens(FSeatSession& Session, const TSharedPtr<FJsonObject>& Tokens) const
{
    const FString Access = Text(Tokens, TEXT("access_token"));
    const FString Refresh = Text(Tokens, TEXT("refresh_token"));
    const double Life = Number(Tokens, TEXT("expires_in"));
    if (Access.IsEmpty() || Access.Len() > 32768 || Refresh.Len() > 8192 || Life <= 0 || Life > 86400 ||
        !Text(Tokens, TEXT("token_type")).Equals(TEXT("Bearer"), ESearchCase::IgnoreCase))
        return false;

    Session.Access = Access;
    if (!Refresh.IsEmpty())
        Session.Refresh = Refresh;
    Session.ExpiresAt = FPlatformTime::Seconds() + Life;
    return true;
}

void UOpenGolfOnlineSubsystem::CompleteSeatJoin(const TSharedPtr<FJsonObject>& Tokens, uint64 Attempt)
{
    const TSharedRef<FSeatSession> Session = MakeShared<FSeatSession>();
    if (!ReadSeatTokens(*Session, Tokens))
    {
        RetrySeatJoin(TEXT("Could not sign in. Scan the next code to try again."));
        return;
    }

    bQrRequesting = true;
    Send(Config.Authority + TEXT("userinfo"), TEXT("GET"), {}, Session->Access, [this, Session, Attempt](FReply Identity)
    {
        if (Attempt != QrAttempt || !SeatJoined)
            return;
        const TSharedPtr<FJsonObject> User = Object(Identity.Body);
        if (SuccessReply(Identity) && !Text(User, TEXT("sub")).IsEmpty())
        {
            Session->Player.Name = IdentityName(User);
            const FString SeatPicture = Text(User, TEXT("picture"));
            if (OpenGolfOnline::Picture::IsAllowedUrl(SeatPicture))
                Session->Player.PictureUrl = SeatPicture;
        }
        SyncSeat(Session, Attempt);
    });
}

int32 UOpenGolfOnlineSubsystem::SeatIndex(const FString& Id) const
{
    return SeatSessions.IndexOfByPredicate([&Id](const auto& Session) { return Session->Player.Id == Id; });
}

void UOpenGolfOnlineSubsystem::SyncSeat(const TSharedRef<FSeatSession>& Session, uint64 Attempt)
{
    Send(Config.ApiOrigin + Config.MePath + TEXT("/sync"), TEXT("POST"), SyncBody(Session->Player.Name), Session->Access,
        [this, Attempt, Session](FReply Reply)
        {
            if (Attempt != QrAttempt || !SeatJoined)
                return;
            const TSharedPtr<FJsonObject> ProfileData = Object(Reply.Body);
            FOpenGolfSeatPlayer& Player = Session->Player;
            Player.Id = Text(ProfileData, TEXT("id"));
            if (!SuccessReply(Reply) || Player.Id.IsEmpty())
            {
                RetrySeatJoin(TEXT("Could not load the player profile. Scan the next code to try again."));
                return;
            }
            if (!ExpectedSeatId.IsEmpty() && ExpectedSeatId != Player.Id)
            {
                RetrySeatJoin(TEXT("Scan with the account that joined this seat."));
                return;
            }
            if (HasSession() && Text(Profile, TEXT("id")) == Player.Id)
            {
                RetrySeatJoin(TEXT("The main player is already signed in. Scan with the guest’s account."));
                return;
            }
            const int32 Index = SeatIndex(Player.Id);
            if (Index != INDEX_NONE && SeatSessions[Index]->bSavingName)
            {
                RetrySeatJoin(TEXT("This player’s name is being saved. Try again after it finishes."));
                return;
            }
            if (Index == INDEX_NONE && SeatSessions.Num() >= OnlineSeatJoinDetail::MaxGuestSeats)
            {
                RetrySeatJoin(TEXT("All seats are taken. Remove a player to add a guest."));
                return;
            }
            const FString SavedName = Text(ProfileData, TEXT("display_name")).Left(MaxIdentityNameLength);
            if (!SavedName.IsEmpty())
                Player.Name = SavedName;
            if (Player.Name.IsEmpty())
                Player.Name = TEXT("Guest");
            if (Index == INDEX_NONE)
                SeatSessions.Add(Session);
            else
                SeatSessions[Index] = Session;
            RequestSeatPicture(Player.PictureUrl);
            const TFunction<void(const FOpenGolfSeatPlayer&)> Receiver = MoveTemp(SeatJoined);
            EndSeatJoin();
            Receiver(Player);
            OnSeatPlayersChanged.Broadcast();
        });
}

TArray<FOpenGolfSeatPlayer> UOpenGolfOnlineSubsystem::GetSeatPlayers() const
{
    TArray<FOpenGolfSeatPlayer> Players;
    for (const auto& Session : SeatSessions)
        Players.Add(Session->Player);
    return Players;
}

void UOpenGolfOnlineSubsystem::RemoveSeatPlayer(const FString& Id)
{
    const int32 Index = SeatIndex(Id);
    if (Index == INDEX_NONE)
        return;
    if (ExpectedSeatId == Id)
        EndSeatJoin();
    SeatSessions.RemoveAt(Index);
    OnSeatPlayersChanged.Broadcast();
}

bool UOpenGolfOnlineSubsystem::SeatNeedsSignIn(const FString& Id) const
{
    const int32 Index = SeatIndex(Id);
    return Index == INDEX_NONE || (SeatSessions[Index]->Refresh.IsEmpty() &&
        SeatSessions[Index]->ExpiresAt <= FPlatformTime::Seconds());
}

void UOpenGolfOnlineSubsystem::UpdateSeatDisplayName(const FString& Id, const FString& Name, TFunction<void(bool)> Completion)
{
    const int32 Index = SeatIndex(Id);
    if (Index == INDEX_NONE || SeatSessions[Index]->bSavingName || SeatNeedsSignIn(Id) || !ValidDisplayName(Name))
    {
        if (Completion) Completion(false);
        return;
    }
    SeatSessions[Index]->bSavingName = true;
    const TWeakPtr<FSeatSession> Seat = SeatSessions[Index];
    SaveSeatName(Seat, Name.TrimStartAndEnd(), [Seat, Completion = MoveTemp(Completion)](bool bSaved)
    {
        if (const auto Session = Seat.Pin())
            Session->bSavingName = false;
        if (Completion) Completion(bSaved);
    }, true);
}

void UOpenGolfOnlineSubsystem::SaveSeatName(const TWeakPtr<FSeatSession>& Seat, const FString& Name,
    TFunction<void(bool)> Done, bool bMayRefresh)
{
    const auto Session = Seat.Pin();
    if (!Session)
    {
        Done(false);
        return;
    }
    if (bMayRefresh && !Session->Refresh.IsEmpty() && Session->ExpiresAt <= FPlatformTime::Seconds() + 30)
    {
        RefreshSeatForName(Seat, Name, MoveTemp(Done));
        return;
    }
    const auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("display_name"), Name);
    Send(Config.ApiOrigin + Config.MePath, TEXT("PATCH"), Json(Body), Session->Access,
        [this, Seat, Name, bMayRefresh, Done = MoveTemp(Done)](FReply Reply) mutable
        {
            const auto Current = Seat.Pin();
            if (!Current)
            {
                Done(false);
                return;
            }
            if (Reply.Status == 401)
            {
                Current->ExpiresAt = 0;
                if (bMayRefresh && !Current->Refresh.IsEmpty())
                {
                    RefreshSeatForName(Seat, Name, MoveTemp(Done));
                    return;
                }
                Current->Access.Empty();
                Current->Refresh.Empty();
            }
            const auto Updated = Object(Reply.Body);
            const FString SavedName = Text(Updated, TEXT("display_name"));
            const bool bSaved = SuccessReply(Reply) && Text(Updated, TEXT("id")) == Current->Player.Id && ValidDisplayName(SavedName);
            if (bSaved)
            {
                Current->Player.Name = SavedName;
                OnSeatPlayersChanged.Broadcast();
            }
            Done(bSaved);
        });
}

void UOpenGolfOnlineSubsystem::RefreshSeatForName(const TWeakPtr<FSeatSession>& Seat, const FString& Name, TFunction<void(bool)> Done)
{
    const auto Session = Seat.Pin();
    if (!Session)
    {
        Done(false);
        return;
    }
    const FString Payload = Form({{TEXT("grant_type"), TEXT("refresh_token")}, {TEXT("client_id"), Config.ClientId},
        {TEXT("refresh_token"), Session->Refresh}});
    Send(Config.Authority + TEXT("oauth/token"), TEXT("POST"), Payload, {},
        [this, Seat, Name, Done = MoveTemp(Done)](FReply Reply) mutable
        {
            const auto Current = Seat.Pin();
            const auto Tokens = Object(Reply.Body);
            if (!Current || !SuccessReply(Reply) || !ReadSeatTokens(*Current, Tokens))
            {
                if (Current && Reply.bConnected && Text(Tokens, TEXT("error")) == TEXT("invalid_grant"))
                {
                    Current->Refresh.Empty();
                    Current->Access.Empty();
                    Current->ExpiresAt = 0;
                }
                Done(false);
                return;
            }
            SaveSeatName(Seat, Name, MoveTemp(Done), false);
        }, true);
}

void UOpenGolfOnlineSubsystem::RequestSeatPicture(const FString& Url)
{
    if (!OpenGolfOnline::Picture::IsAllowedUrl(Url) || SeatPicturesAsked.Contains(Url))
        return;
    if (SeatPicturesAsked.Num() >= MaxSeatPictures)
    {
        SeatPicturesAsked.Reset();
        SeatPictures.Reset();
    }
    SeatPicturesAsked.Add(Url);
    // DownloadPicture calls back only while this subsystem lives. A reply for an address forgotten since is dropped.
    DownloadPicture(Url, TEXT("Joined golfer's picture"), [this, Url](UTexture2D* Texture)
    {
        if (Texture && SeatPicturesAsked.Contains(Url))
            SeatPictures.Add(Url, Texture);
    });
}

UTexture2D* UOpenGolfOnlineSubsystem::FindSeatPicture(const FString& Url) const
{
    const TObjectPtr<UTexture2D>* Found = Url.IsEmpty() ? nullptr : SeatPictures.Find(Url);
    return Found ? Found->Get() : nullptr;
}
