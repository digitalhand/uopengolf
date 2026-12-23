// SPDX-License-Identifier: MIT
#include "ShotRecordingComponent.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Online/CloudShotRecorder.h"
#include "OpenGolfOnlineSubsystem.h"
#include "OpenGolfSettings.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "ShotRecording.h"

namespace ShotRecordingComponentDetail
{
    UOpenGolfOnlineSubsystem* Online(const UActorComponent& Component)
    {
        const UWorld* World = Component.GetWorld();
        const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
        return Instance ? Instance->GetSubsystem<UOpenGolfOnlineSubsystem>() : nullptr;
    }
}

UShotRecordingComponent::UShotRecordingComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    Recorder = MakeShared<ShotRecording::FShotRecorder>();
}

void UShotRecordingComponent::StartSession()
{
    UOpenGolfOnlineSubsystem* Online = ShotRecordingComponentDetail::Online(*this);
    if (!Online)
        return;
    TWeakObjectPtr<UOpenGolfOnlineSubsystem> WeakOnline(Online);
    CloudRecorder = MakeShared<OpenGolfOnline::FCloudShotRecorder>([WeakOnline](const auto& Shot, const FString& Owner)
        { return WeakOnline.IsValid() && WeakOnline->QueueShot(Shot, Owner); });
    CloudReadHandle = Online->OnBeforeReadProfile.AddWeakLambda(this, [this] { if (CloudRecorder) CloudRecorder->Release(); });
    CloudAccountHandle = Online->OnAccountChanged.AddWeakLambda(this, [this] { if (CloudRecorder) CloudRecorder->Clear(); });
}

void UShotRecordingComponent::StopSession()
{
    if (Recorder)
        Recorder->Shutdown();
    if (UOpenGolfOnlineSubsystem* Online = ShotRecordingComponentDetail::Online(*this))
    {
        if (CloudRecorder)
            CloudRecorder->Release();
        Online->OnBeforeReadProfile.Remove(CloudReadHandle);
        Online->OnAccountChanged.Remove(CloudAccountHandle);
        Online->Flush();
    }
    CloudRecorder.Reset();
}

void UShotRecordingComponent::Poll()
{
    if (Recorder)
        Recorder->Tick();
    if (CloudRecorder)
        CloudRecorder->Retry();
}

void UShotRecordingComponent::SetRecording(bool bRecord)
{
    if (Recorder)
        Recorder->SetEnabled(bRecord);
}

bool UShotRecordingComponent::IsRecording() const
{
    return Recorder && Recorder->IsEnabled();
}

int32 UShotRecordingComponent::GetSavedShotCount() const
{
    return Recorder ? Recorder->GetShotCount() : 0;
}

int32 UShotRecordingComponent::GetFailedSaveCount() const
{
    return Recorder ? Recorder->GetFailedSaveCount() : 0;
}

FString UShotRecordingComponent::GetLastError() const
{
    return Recorder ? Recorder->GetLastError() : FString();
}

FString UShotRecordingComponent::GetSessionFolder() const
{
    return Recorder ? Recorder->GetSessionDir() : FString();
}

void UShotRecordingComponent::OnShot(const FLaunchMonitorShot& Shot, const UOpenLaunchMonitorSubsystem& LaunchMonitor, bool bSaveToFile, bool bRangeShot)
{
    if (Recorder && bSaveToFile)
    {
        // The club selected now is the club this shot was hit with.
        Recorder->Configure(GolfSettings::RecordingPath(GolfSettings::Get()), GolfSettings::Get().RecordingDetail != 0);
        Recorder->OnShot(Shot, LaunchMonitor.GetConnectionState(), LaunchMonitor.GetClub(), LaunchMonitor.IsLeftHanded(), LaunchMonitor.GetFirmware());
    }
    if (CloudRecorder)
    {
        OpenGolfOnline::FShotOwner ShotOwner;
        // Recording (F9) saves shots; while signed in they go to the online profile as well as to local files.
        if (const UOpenGolfOnlineSubsystem* Online = ShotRecordingComponentDetail::Online(*this))
        {
            ShotOwner.Key = Online->GetAccountKey();
            ShotOwner.bSave = Online->HasSession() && IsRecording();
        }
        CloudRecorder->Begin(Shot, LaunchMonitor.GetClub(), ShotOwner, bRangeShot,
            ShotRecording::IsRecordable(Shot, LaunchMonitor.GetConnectionState()));
    }
}

void UShotRecordingComponent::BindSimulation(int32 DeviceShot, int32 SimulationShot)
{
    if (CloudRecorder)
        CloudRecorder->BindSimulation(DeviceShot, SimulationShot);
    if (Recorder)
        Recorder->BindSimulation(DeviceShot, SimulationShot);
}

void UShotRecordingComponent::CancelShot()
{
    if (CloudRecorder)
        CloudRecorder->Cancel();
    if (Recorder)
        Recorder->CancelSimulation();
}

void UShotRecordingComponent::OnClubData(const FLaunchMonitorClubData& ClubData)
{
    if (CloudRecorder)
        CloudRecorder->OnClubData(ClubData);
    if (Recorder)
        Recorder->OnClubData(ClubData);
}

void UShotRecordingComponent::OnBallAtRest(const FOpenFairwayShotResult& Result)
{
    if (CloudRecorder)
        CloudRecorder->OnRest(Result);
    if (Recorder)
        Recorder->OnBallAtRest(Result);
}
