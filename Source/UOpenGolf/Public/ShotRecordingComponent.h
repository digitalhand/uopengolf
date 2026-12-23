// SPDX-License-Identifier: MIT
#pragma once

#include "Components/ActorComponent.h"
#include "ShotRecordingComponent.generated.h"

class UOpenLaunchMonitorSubsystem;
struct FLaunchMonitorClubData;
struct FLaunchMonitorShot;
struct FOpenFairwayShotResult;

namespace OpenGolfOnline { class FCloudShotRecorder; }
namespace ShotRecording { class FShotRecorder; }

/**
 * The game mode's shot recorders. While recording is on (F9), Training's real launch-monitor shots are saved to files,
 * and while signed in to the online profile too. Each shot is followed from the swing to where it stops, with its club
 * data; a shot that never flies is dropped.
 */
UCLASS(ClassGroup = UOpenGolf)
class UOPENGOLF_API UShotRecordingComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UShotRecordingComponent();

    /** Starts sending shots to the online profile of the game instance's player; nothing outside a game world. */
    void StartSession();
    /** Finishes the files of the session and sends what is still queued for the online profile. */
    void StopSession();
    /** Writes what is due and retries shots the online profile has not yet taken; the game mode calls it ten times a second. */
    void Poll();

    /** Saving of real launch-monitor shots, off at the start of play. */
    void SetRecording(bool bRecord);
    bool IsRecording() const;
    /** Shots saved since recording was last switched on. */
    int32 GetSavedShotCount() const;
    int32 GetFailedSaveCount() const;
    FString GetLastError() const;
    /** Folder of the current recording session; empty until its first shot is saved. */
    FString GetSessionFolder() const;

    /**
     * A launch-monitor shot about to be played, with the club now in hand. bSaveToFile: a Training shot (a course round
     * never saves to files); bRangeShot: hit from the range's tee, not a practice lie.
     */
    void OnShot(const FLaunchMonitorShot& Shot, const UOpenLaunchMonitorSubsystem& LaunchMonitor, bool bSaveToFile, bool bRangeShot);
    /** The shot was launched as the ball's shot SimulationShot. */
    void BindSimulation(int32 DeviceShot, int32 SimulationShot);
    /** The shot being followed will not finish: the ball was teed up, placed or never launched. */
    void CancelShot();
    void OnClubData(const FLaunchMonitorClubData& ClubData);
    void OnBallAtRest(const FOpenFairwayShotResult& Result);

private:
    // Shared, not unique: generated code destroys the component where the recorder types are incomplete.
    TSharedPtr<ShotRecording::FShotRecorder> Recorder;
    TSharedPtr<OpenGolfOnline::FCloudShotRecorder> CloudRecorder;
    FDelegateHandle CloudReadHandle, CloudAccountHandle;
};
