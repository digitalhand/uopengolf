// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Async/Future.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "OnlineTransport.h"
#include "TokenStore.h"
#include "OpenGolfOnlineSubsystem.generated.h"

class FOpenGolfBrowserLogin;
class IHttpRequest;
class UTexture2D;
struct FOpenGolfCredentialWork;
class FOpenGolfOnlineSessionTest;
class FOpenGolfOnlinePictureTest;
class FOpenGolfPanelHeadingTest;

enum class EOpenGolfAccountState : uint8
{
    Restoring, SignedOut, SigningIn, LoadingProfile, Ready, Reconnecting, SigningOut
};

/**
 * One club's averages over its shot history (the newest 200 shots of the last 90 days). Each value is unset when no
 * shot measured it. Total is carry plus signed roll.
 */
struct FOpenGolfClubShotAverages
{
    TOptional<double> BallSpeedMph, TotalYd;
    /** The club's shot count in the club averages when these were loaded; a different count reloads them. */
    int64 Shots = -1;
};

/** A golfer who took a round's seat by scanning the QR code with their own account. */
struct FOpenGolfSeatPlayer
{
    /** Their profile id, so the same account cannot take two seats. */
    FString Id;
    /** The display name saved on their player profile. */
    FString Name;
    /** Their sign-in's https picture; empty when it has none or names another kind of address. */
    FString PictureUrl;
};

UCLASS()
class OPENGOLFONLINE_API UOpenGolfOnlineSubsystem : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
#if WITH_DEV_AUTOMATION_TESTS
    using FTestSender = TFunction<OpenGolfOnline::FCancelHandle(const FString&, const FString&, const FString&, const FString&, OpenGolfOnline::FHttpCallback)>;
    void AdvanceForTests() { Tick(0); }
    void SetupForTests(const OpenGolfOnline::FConfig& TestConfig, FTestSender Sender, const FString& LocalRoot);
    /** Receives each account-picture download in place of HTTP. SetupForTests installs one that never replies. */
    using FTestPictureFetcher = TFunction<void(const FString& Url, TFunction<void(int32 Status, TArray<uint8> Body)> Reply)>;
    void SetPictureFetcherForTests(FTestPictureFetcher Fetcher) { TestPictureFetcher = MoveTemp(Fetcher); }
#endif
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    FSimpleMulticastDelegate OnAccountStateChanged, OnProfileChanged, OnHistoryChanged, OnStatusChanged;
    EOpenGolfAccountState GetAccountState() const;
    uint64 GetHistoryRevision() const { return HistoryRevision; }
    FSimpleMulticastDelegate OnBeforeReadProfile;
    FSimpleMulticastDelegate OnAccountChanged;
    /**
     * Keeps a QR sign-in code ready while it is called at least every QrLeaseSeconds, as a widget showing the code
     * does each tick: requests a code, polls for approval and replaces a code that expired or was declined. When the
     * calls stop, so does the polling; a code that is still valid is reused when they resume.
     */
    void KeepQrSignInReady();
    /** A guest joins for this game session. ExpectedId lets an existing guest sign in again on the same seat. */
    void BeginSeatJoin(TFunction<void(const FOpenGolfSeatPlayer&)> Joined, const FString& ExpectedId = {});
    const FString& GetSeatJoinError() const { return SeatJoinError; }
    TArray<FOpenGolfSeatPlayer> GetSeatPlayers() const;
    void RemoveSeatPlayer(const FString& Id);
    bool SeatNeedsSignIn(const FString& Id) const;
    void UpdateSeatDisplayName(const FString& Id, const FString& Name, TFunction<void(bool)> Completion);
    FSimpleMulticastDelegate OnSeatPlayersChanged;
    /** Stops a seat join; an approval that arrives later is ignored. */
    void EndSeatJoin();
    bool IsJoiningSeat() const { return bool(SeatJoined); }
    /**
     * Starts downloading a joined golfer's picture (FOpenGolfSeatPlayer::PictureUrl) once per address, with the account
     * picture's limits. An address that is not https is ignored.
     */
    void RequestSeatPicture(const FString& Url);
    /** A joined golfer's picture as a small UI texture: null until it downloads, and when it was refused. */
    UTexture2D* FindSeatPicture(const FString& Url) const;
    /** Joined golfers' pictures kept at once; asking for one more forgets the others. */
    static constexpr int32 MaxSeatPictures = 16;
    static constexpr double QrLeaseSeconds = 2.0;
    /** Opens the login page in the system browser. It always asks for credentials, so a different account can sign in. */
    void SignInWithBrowser(bool bCreateAccount = false);
    /** Cancels a browser sign-in. A QR code that is ready stays ready. */
    void CancelSignIn();
    void SignOut();
    void Retry();
    void LoadCarry();
    void LoadHistory(const FString& Club);
    /** Completion reports server acceptance; failed saves leave the current profile unchanged. */
    void UpdateDisplayName(const FString& Name, TFunction<void(bool)> Completion = {});
    void DeleteShot(const FString& Id);
    void ClearClubHistory(const FString& Club);
    void ClearAllHistory();
    FString ExportHistory();
    bool QueueShot(const TSharedPtr<FJsonObject>& Shot, const FString& Owner);
    void Flush();
    bool HasPermission(const FString& Permission) const;
    FSimpleMulticastDelegate OnPermissionsChanged;
    bool HasSession() const { return !RefreshToken.IsEmpty(); }
    /** A browser sign-in is open, or an approved sign-in (browser or QR) is being completed. */
    bool IsSigningIn() const { return bSigningIn; }
    /** The last request for a QR code failed, such as while offline; it is retried. */
    bool IsQrSignInFailing() const { return bQrFailed; }
    bool IsBusy() const { return bRefreshing || bLoading || bUploading || bDeleting; }
    bool IsConfigured() const { return Config.IsValid(); }
    const FString& GetAccountKey() const { return AccountKey; }
    const FString& GetStatus() const { return Status; }
    const FString& GetStorageWarning() const { return StorageWarning; }
    /** The short code the login page shows for the player to compare; empty without a QR code. */
    const FString& GetUserCode() const { return UserCode; }
    /** The address the QR code encodes; empty until KeepQrSignInReady has a code. */
    const FString& GetQrUrl() const { return QrUrl; }
    const FString& GetHistoryClub() const { return HistoryClub; }
    const FString& GetApplicationName() const { return Config.ApplicationName; }
    TSharedPtr<FJsonObject> GetProfile() const { return Profile; }
    /** The profile's display name, else the login service's name for the account; empty while signed out. */
    FString GetDisplayName() const;
    /**
     * The account picture the login service names, as a small UI texture. Null while signed out, when the account has
     * none, until it downloads, and when the download fails; it is fetched again at the next token refresh.
     */
    UTexture2D* GetPicture() const { return Picture; }
    FSimpleMulticastDelegate OnPictureChanged;
    const TArray<TSharedPtr<FJsonValue>>& GetCarry() const { return Carry; }
    const TArray<TSharedPtr<FJsonValue>>& GetHistory() const { return History; }
    /**
     * A club's ball-speed and total averages, or null until they are loaded. LoadCarry loads them one club at a time
     * after the club averages arrive, only for clubs whose shot count changed; this is not part of IsBusy.
     */
    const FOpenGolfClubShotAverages* FindClubAverages(const FString& Club) const { return ClubAverages.Find(Club); }
    bool IsLoadingClubAverages() const { return bLoadingAverages || !AveragesQueue.IsEmpty(); }
    /** Changes whenever any club's ball-speed and total averages are stored or forgotten. */
    uint64 GetAveragesRevision() const { return AveragesRevision; }
    int32 GetPendingCount() const { return Outbox.Num(); }
    uint64 GetRevision() const { return Revision; }

private:
    friend class FOpenGolfOnlineSessionTest;
    friend class FOpenGolfHostRestoreTest;
    friend class FOpenGolfOnlinePictureTest;
    friend class FOpenGolfLocalWritesTest;
#if WITH_DEV_AUTOMATION_TESTS
    friend struct FOpenGolfPermissionTestAccess;
    friend class FOpenGolfPlayerSettingsTest;
    friend class FOpenGolfPlayerBadgeTest;
    friend class FRoundSetupMenuTest;
#endif
    friend class FOpenGolfPanelHeadingTest;
#if WITH_DEV_AUTOMATION_TESTS
    FTestSender TestSender;
    TFunction<void(TFunction<void()>)> TestCredentialDispatch;
    TFunction<OpenGolfOnline::EStoreResult(const FString&, FString&)> TestCredentialReader;
    TFunction<OpenGolfOnline::EStoreResult(const FString&,const FString&)> TestCredentialWriter;
    FString TestLocalRoot;
    FTestPictureFetcher TestPictureFetcher;
    /** Runs on the worker before each background write of the local file; a test holds the write with it. */
    TFunction<void()> TestBeforeLocalWrite;
#endif
    using FReply = OpenGolfOnline::FHttpResult;
    using FCompletion = OpenGolfOnline::FHttpCallback;
    bool Tick(float Delta);
    void Touch();
    void Send(const FString& Url, const FString& Verb, const FString& Body, const FString& Token,
        FCompletion Completion, bool bForm = false, bool bAuth = false);
    /** Receives the golfer while a seat join is open; see BeginSeatJoin. */
    TFunction<void(const FOpenGolfSeatPlayer&)> SeatJoined;
    struct FSeatSession
    {
        FOpenGolfSeatPlayer Player;
        FString Access, Refresh;
        double ExpiresAt = 0;
        bool bSavingName = false;
    };
    TArray<TSharedPtr<FSeatSession>> SeatSessions;
    FString ExpectedSeatId, SeatJoinError;
    int32 SeatIndex(const FString& Id) const;
    void CompleteSeatJoin(const TSharedPtr<FJsonObject>& Tokens, uint64 Attempt);
    void SyncSeat(const TSharedRef<FSeatSession>& Session, uint64 Attempt);
    void RetrySeatJoin(const FString& Message);
    bool ReadSeatTokens(FSeatSession& Session, const TSharedPtr<FJsonObject>& Tokens) const;
    void SaveSeatName(const TWeakPtr<FSeatSession>& Seat, const FString& Name, TFunction<void(bool)> Done, bool bMayRefresh);
    void RefreshSeatForName(const TWeakPtr<FSeatSession>& Seat, const FString& Name, TFunction<void(bool)> Done);
    /** Requests, polls or renews the QR code while KeepQrSignInReady's lease lasts. */
    void MaintainQr();
    void RequestQr();
    void PollDevice();
    /** Forgets the QR code; replies to its requests are then ignored. */
    void DropQr();
    void AcceptTokens(const FReply& Reply, uint64 Attempt, bool bRefresh);
    void RestoreCredentials();
    void OnCredentialWrite(bool bSaved, bool bHasToken);
    void SaveCredentials(const FString& Token, TFunction<void(bool)> Done);
    void Refresh(TFunction<void(bool)> Done);
    void Api(const FString& Relative, const FString& Verb, const FString& Body, FCompletion Done, bool bRetried = false);
    void SyncProfile();
    void UploadBatch(int32 Count);
    void InvalidateSession(bool bDiscardShots = false);
    bool BlockSessionRestore();
    bool IsSessionRestoreBlocked() const;
    void LoadLocal();
    bool SaveLocal();
    /** Waits for the local file's background writes, the last one included; true when the file is current. */
    bool FinishLocalWrites();
    /**
     * Writes the local file on a worker, for saves the game makes often (each shot queued or uploaded). The contents
     * are taken now; while a write runs, the newest contents wait for it and older ones are dropped. SaveLocal is for a
     * save that must be on disk before the game goes on.
     */
    void SaveLocalSoon();
    /** The local file's contents: the account, the pending shots and the cached profile. */
    FString LocalContents() const;
    /** Records a write of the local file: a failure warns and is retried by Tick. Returns Ok. */
    bool NoteLocalWrite(bool Ok);
    void StartLocalWrite(FString Contents);
    /** Takes a finished background write's result and starts the write that waited for it. */
    void PollLocalWrite();
    void CloseBrowser();
    void ProcessPlayerRequests();
    /** Queues the clubs in Carry whose averages are missing or were loaded at another shot count; forgets unlisted clubs. */
    void QueueClubAverages();
    /** Stores Club's averages from its shot rows, at the shot count Carry lists for it. */
    void StoreClubAverages(const FString& Club, const TArray<TSharedPtr<FJsonValue>>& Rows);
    /** Forgets every club's averages and ignores replies still in flight. */
    void ClearClubAverages();
    void FinishSignInFailure(const FString& Message);
    /** Shows the picture at Url: an empty Url clears it; the same Url is fetched again only when it is not shown or on its way. */
    void UpdatePicture(const FString& Url);
    void FetchPicture();
    /**
     * Downloads the picture at Url without credentials, within OpenGolfOnline::Picture's limits, and hands Done the UI
     * texture, or null when it fails (logged with What). Done is not called once this subsystem has stopped. Returns
     * the request, or null when a test fetcher stands in for HTTP.
     */
    TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> DownloadPicture(const FString& Url, const TCHAR* What, TFunction<void(UTexture2D*)> Done);
    /** Forgets the picture and ignores a download still on its way. */
    void ClearPicture();
    FString LocalPath() const;
    OpenGolfOnline::FConfig Config;
    FTSTicker::FDelegateHandle TickHandle;
    TArray<TSharedPtr<OpenGolfOnline::FRequestCancellation, ESPMode::ThreadSafe>> Requests, AuthRequests;
    TSharedPtr<FOpenGolfCredentialWork, ESPMode::ThreadSafe> CredentialWork;
    TFunction<OpenGolfOnline::EStoreResult()> FinishCredentialWrite;
    double CredentialReadRetryAt = 0, CredentialWriteRetryAt = 0;
    bool bWritingToken = false;
    TSharedPtr<FOpenGolfBrowserLogin> Browser;
    TArray<FString> Permissions;
    bool bLastAdminPermission = false;
    FString AccessToken, RefreshToken, AccountKey, Status, StorageWarning, DisplayNameHint;
    /** The address of the picture shown or on its way; see UpdatePicture. */
    FString PictureUrl;
    UPROPERTY(Transient)
    TObjectPtr<UTexture2D> Picture;
    TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> PictureRequest;
    /** Bumped for each download and by ClearPicture, so a reply for an earlier address or account is ignored. */
    uint64 PictureAttempt = 0;
    bool bPictureLoading = false;
    /** Joined golfers' pictures by address; see RequestSeatPicture. */
    UPROPERTY(Transient)
    TMap<FString, TObjectPtr<UTexture2D>> SeatPictures;
    /** Seat picture addresses asked for: downloading, kept or refused. */
    TSet<FString> SeatPicturesAsked;
    FString DeviceCode, UserCode, QrUrl, HistoryClub;
    void CollectHistoryIds(const FString& Club);
    void CollectClubHistoryIds(TArray<FString> Clubs, TSet<FString> Ids);
    void DeleteHistoryIds(TSet<FString> Ids);
    void FailHistoryRead();
    /** QR sign-in: the lease's end, the code's expiry and the earliest time for another request after a failure. */
    double QrWantedUntil = 0, QrExpiresAt = 0, QrRetryAt = 0;
    /** Bumped by DropQr, so replies for an earlier code are ignored. */
    uint64 QrAttempt = 0;
    bool bQrRequesting = false, bQrFailed = false;
    FString OutboxOwner;
    TSharedPtr<FJsonObject> Profile;
    TArray<TSharedPtr<FJsonValue>> Carry, History, Outbox;
    TMap<FString, FOpenGolfClubShotAverages> ClubAverages;
    /** Clubs whose averages are still to be requested, sent one at a time. */
    TArray<FString> AveragesQueue;
    /** Bumped by ClearClubAverages, so replies for an earlier account are ignored. */
    uint64 AveragesRequest = 0;
    /** Bumped when ClubAverages changes; see GetAveragesRevision. */
    uint64 AveragesRevision = 0;
    bool bLoadingAverages = false;
    TArray<TFunction<void(bool)>> RefreshWaiters;
    double TokenExpiresAt = 0, PollAt = 0, AuthDeadline = 0, UploadAt = 0, RetryAt = 0, NextLocalRetry = 0;
    int32 PollInterval = 5, RetryStep = 0, UploadLimit = 100;
    bool bRestoring = false, bSigningOut = false;
    EOpenGolfAccountState LastAccountState = EOpenGolfAccountState::SignedOut;
    TSharedPtr<FJsonObject> LastProfile;
    FString LastStatus, LastStorageWarning;
    uint64 HistoryRevision = 0;
    uint64 Epoch = 0, AuthAttempt = 0, Revision = 0, HistoryRequest = 0;
    bool bSigningIn = false, bRefreshing = false, bLoading = false, bUploading = false, bDeleting = false;
    bool bCarryRequested = false, bHistoryRequested = false;
    bool bLocalWriteFailed = false, bStopped = false;
    /** The background write of the local file, and the newest contents waiting for it; see SaveLocalSoon. */
    TFuture<bool> LocalWrite;
    TOptional<FString> PendingLocalWrite;
};
