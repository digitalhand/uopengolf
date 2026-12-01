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
    /** A longer access token is refused, as at sign-in. */
    constexpr int32 MaxTokenLength = 32768;
    /** After a failed profile read the QR code is replaced this many seconds later. */
    constexpr double RetrySeconds = 5.0;
    /** A seat whose golfer has no name from their sign-in or profile. */
    const TCHAR* const UnnamedGolfer = TEXT("Guest");
} // namespace OnlineSeatJoinDetail

void UOpenGolfOnlineSubsystem::BeginSeatJoin(TFunction<void(const FOpenGolfSeatPlayer&)> Joined)
{
    EndSeatJoin();
    SeatJoined = MoveTemp(Joined);
    KeepQrSignInReady();
}

void UOpenGolfOnlineSubsystem::EndSeatJoin()
{
    SeatJoined = {};
    QrWantedUntil = 0;
    QrRetryAt = 0;
    DropQr();
}

void UOpenGolfOnlineSubsystem::CompleteSeatJoin(const FString& Token, uint64 Attempt)
{
    using namespace OnlineSeatJoinDetail;
    if (Token.IsEmpty() || Token.Len() > MaxTokenLength)
    {
        DropQr();
        return;
    }
    // As at sign-in, the login service names the golfer. Without that name the join still completes, with the profile's.
    Send(Config.Authority + TEXT("userinfo"), TEXT("GET"), {}, Token, [this, Token, Attempt](FReply Identity)
    {
        if (Attempt != QrAttempt || !SeatJoined)
            return;
        const TSharedPtr<FJsonObject> User = Object(Identity.Body);
        const bool bIdentified = SuccessReply(Identity) && !Text(User, TEXT("sub")).IsEmpty();
        const FString PictureClaim = bIdentified ? Text(User, TEXT("picture")) : FString();
        SyncSeat(Token, Attempt, bIdentified ? IdentityName(User) : FString(),
            OpenGolfOnline::Picture::IsAllowedUrl(PictureClaim) ? PictureClaim : FString());
    });
}

void UOpenGolfOnlineSubsystem::SyncSeat(const FString& Token, uint64 Attempt, const FString& SignInName, const FString& SeatPictureUrl)
{
    using namespace OnlineSeatJoinDetail;
    // The name seeds a new profile's display name, as the host's does; the profile gives the seat a stable id.
    Send(Config.ApiOrigin + Config.MePath + TEXT("/sync"), TEXT("POST"), SyncBody(SignInName), Token,
        [this, Attempt, SignInName, SeatPictureUrl](FReply ProfileReply)
        {
            if (Attempt != QrAttempt || !SeatJoined)
                return;
            const TSharedPtr<FJsonObject> Player = Object(ProfileReply.Body);
            FOpenGolfSeatPlayer Joined{Text(Player, TEXT("id")), SignInName, SeatPictureUrl};
            if (!SuccessReply(ProfileReply) || Joined.Id.IsEmpty())
            {
                // A new code follows shortly; the golfer scans again.
                DropQr();
                bQrFailed = true;
                QrRetryAt = FPlatformTime::Seconds() + RetrySeconds;
                Touch();
                return;
            }
            if (Joined.Name.IsEmpty())
                Joined.Name = Text(Player, TEXT("display_name")).Left(MaxIdentityNameLength);
            if (Joined.Name.IsEmpty())
                Joined.Name = UnnamedGolfer;
            RequestSeatPicture(Joined.PictureUrl);
            const TFunction<void(const FOpenGolfSeatPlayer&)> Receiver = MoveTemp(SeatJoined);
            EndSeatJoin();
            Receiver(Joined);
        });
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
