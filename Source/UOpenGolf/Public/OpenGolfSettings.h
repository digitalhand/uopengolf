// SPDX-License-Identifier: MIT
#pragma once
#include "CoreMinimal.h"
#include "LaunchMonitorTypes.h"
class UWorld;

namespace GolfSettings
{
    /**
     * Everything Settings saves, one field per row, grouped by the Settings page that shows it. Choices are stored as
     * the whole numbers Validate accepts. The Game settings are copied into a session, never read mid-shot.
     */
    struct UOPENGOLF_API FPreferences
    {
        // Settings › Player.
        /** The built-in avatar picked (an AvatarCatalog id); empty: the account picture, else the default avatar. */
        FString AvatarId;
        /** The account key AvatarId was picked for; another account signed in on this computer ignores the pick. */
        FString AvatarAccount;
        /** Which hand the player swings with: 0 right, 1 left. Measured launch directions stay unchanged. */
        int32 LeftHanded = 0;
        /** Carry, total and long distances: 0 yards, 1 metres. */
        int32 DistanceUnits = 0;
        /** Short distances and heights: 0 feet, 1 metres. */
        int32 PuttingUnits = 0;
        /** Ball speed and wind: 0 mph, 1 km/h, 2 m/s. */
        int32 SpeedUnits = 0;

        // Settings › Launch Monitor.
        /** Launch-monitor provider (ELaunchMonitorProvider): 0 Square Home, 1 Open Connect. */
        int32 Provider = 0;
        /** The TCP port Open Connect listens on. */
        int32 OpenConnectPort = LaunchMonitorDefaultOpenConnectPort;
        /** Open Connect accepts connectors from the local network (1) or this PC only (0). */
        int32 OpenConnectLan = 0;
        /** Reconnect when an established connection drops: 0 off, 1 on. */
        int32 Reconnect = 1;
        /** Square spin: 0 measured, 1 calculated by the device. */
        int32 CalculatedSpin = 0;

        // Settings › Video.
        /** Blur during camera movement: 0 off, 1 on. */
        int32 MotionBlur = 0;
        /** Cinematic focus where the camera supports it: 0 off, 1 on. */
        int32 DepthOfField = 0;

        // Settings › Camera.
        /** Shot camera: 0 follows the ball, 1 stays at the address position. */
        int32 FixedCamera = 0;
        /** Close in when the ball approaches the cup: 0 off, 1 on. */
        int32 CupZoom = 1;
        /** Ball tracer: 0 off, 1 subtle, 2 full. */
        int32 Tracer = 1;
        /** Shot feedback: 0 minimal, 1 essential, 2 detailed. */
        int32 ShotData = 2;

        // Settings › Accessibility.
        /** Text size in percent: 100, 125 or 150. */
        int32 TextPercent = 100;
        /** HUD scale in percent: 100, 125 or 150. */
        int32 HudPercent = 100;
        /** Opaque panel backgrounds: 0 off, 1 on. */
        int32 HighContrast = 0;
        /** A fixed shot camera and instant return to address: 0 off, 1 on. */
        int32 ReducedMotion = 0;

        // Settings › Game: the round's starting choices, the course conditions and the play assists.
        /** Green speed in stimp feet, 8 to 15: Training's, and the starting choice for new rounds. */
        int32 Stimp = 10;
        /** Training and new-round fairway speed in tenths of a foot, 25 to 60 in steps of 5. */
        int32 FairwayStimpTenths = 40;
        /** Training's Gimmie radius and new rounds' starting choice: 3 (the default) or 6 ft, or 0 for off. */
        int32 GimmieFeet = 3;
        /** Training's starting wind in mph: 0, 5, 10 or 20, or -1 for the range's own (course default). */
        int32 WindMph = -1;
        /** Course rounds pick the club for each shot from its lie and distance: 0 off, 1 on. */
        int32 AutoClub = 1;
        /** Seconds after a shot stops before the ball is teed up again (3, 5 or 8), or 0 for manual (R). */
        int32 AutoTee = 3;
        /**
         * Tenths of a second a ball rolls off the green before it skips to rest on its own, every mode: 35 to 65 in
         * steps of 5 (45, 4.5 s, by default), or 0 for off.
         */
        int32 AutoFastForwardTenths = 45;
        /** Distances while the ball is on the green: 0 putting units (feet), 1 distance units (yards). */
        int32 GreenUnits = 0;

        // Settings › Data & system.
        /** Folder for diagnostic logs; empty for the default (DiagnosticPath). */
        FString DiagnosticDirectory;
        /** Diagnostic detail: 0 off, 1 errors, 2 warnings, 3 info, 4 debug. */
        int32 DiagnosticLevel = 3;
        /** Folder for shot recordings; empty for the default (RecordingPath). */
        FString RecordingDirectory;
        /** Shot recording detail: 0 basic (ball data and metadata), 1 full (also club data and simulation results). */
        int32 RecordingDetail = 1;

        void Validate();
        void ReadConfig(const FString& Filename);
        bool WriteConfig(const FString& Filename) const;
        bool operator==(const FPreferences& Other) const;
        bool operator!=(const FPreferences& Other) const { return !(*this == Other); }
    };
    /** The preferences' fairway speed as a stimp reading in feet (AOpenFairwayBall::FairwayStimpFeet). */
    UOPENGOLF_API float FairwayStimpFeet(const FPreferences& P);
    /** The auto fast-forward delay in seconds (OpenGolfPlay::FOpenGolfFastForward::WatchRoll); 0 when off. */
    UOPENGOLF_API double AutoFastForwardSeconds(const FPreferences& P);
    UOPENGOLF_API FString DiagnosticPath(const FPreferences& P);
    UOPENGOLF_API FString RecordingPath(const FPreferences& P);
    UOPENGOLF_API FString ValidateDataDirectories(const FPreferences& P);
    void ShutdownDiagnostics();
    UOPENGOLF_API const FPreferences& Get();
    UOPENGOLF_API void Load();
    UOPENGOLF_API void ApplyRuntime(UWorld* World);
    UOPENGOLF_API bool Commit(FPreferences Preferences, UWorld* World);
    UOPENGOLF_API FString Distance(float Meters, bool bShort = false);
    /** Whole units ("152 yd", "18 ft"), for compact labels such as distance to the pin. */
    UOPENGOLF_API FString RoundDistance(float Meters, bool bShort = false);
    UOPENGOLF_API FString Speed(float Mps);
    UOPENGOLF_API float DistanceFactor(bool bShort = false);
    UOPENGOLF_API FString DistanceUnit(bool bShort = false);
    /** The bShort argument for a distance shown on the green: putting units unless Settings › Game › Green distances says yards. */
    UOPENGOLF_API bool ShortOnGreen(bool bOnGreen);
    UOPENGOLF_API float SpeedFactor();
    UOPENGOLF_API FString SpeedUnit();
    UOPENGOLF_API bool BypassStartupMenu();
}
