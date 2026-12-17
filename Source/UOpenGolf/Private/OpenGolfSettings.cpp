// SPDX-License-Identifier: MIT
#include "OpenGolfSettings.h"
#include "UOpenGolfGameMode.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "DataDiagnostics.h"
#include "ShotRecording.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Profile/AvatarCatalog.h"
#include "EngineUtils.h"
#include "OpenFairwayBall.h"
#include "Play/OpenGolfFastForward.h"

namespace GolfSettings
{
    namespace
    {
        FPreferences Current;
        const TCHAR* Section = TEXT("UOpenGolf.Preferences.v1");
        /** Each preferences file records the revision of the game's defaults it was written with. */
        const TCHAR* RevisionKey = TEXT("PreferencesRevision");
        /** Files from before this revision saved Off as their default Gimmie (GimmieFeet=0). */
        constexpr int32 GimmieOnRevision = 1;
        constexpr int32 CurrentPreferencesRevision = GimmieOnRevision;
        struct FField { const TCHAR* Name; int32 FPreferences::*Member; };
        const FField Fields[] = {
#define FIELD(Name) {TEXT(#Name), &FPreferences::Name}
            FIELD(MotionBlur), FIELD(DepthOfField), FIELD(LeftHanded), FIELD(DistanceUnits), FIELD(PuttingUnits), FIELD(SpeedUnits), FIELD(AutoTee),
            FIELD(FixedCamera), FIELD(CupZoom), FIELD(Tracer), FIELD(ShotData), FIELD(HudPercent), FIELD(TextPercent),
            FIELD(HighContrast), FIELD(ReducedMotion), FIELD(CalculatedSpin), FIELD(Reconnect), FIELD(Stimp), FIELD(GimmieFeet), FIELD(WindMph),
            FIELD(DiagnosticLevel), FIELD(RecordingDetail), FIELD(Provider), FIELD(OpenConnectPort), FIELD(OpenConnectLan), FIELD(AutoClub),
            FIELD(FairwayStimpTenths), FIELD(AutoFastForwardTenths), FIELD(GreenUnits)
#undef FIELD
        };
    }

    float FairwayStimpFeet(const FPreferences& P) { return P.FairwayStimpTenths / 10.0f; }
    double AutoFastForwardSeconds(const FPreferences& P) { return P.AutoFastForwardTenths / 10.0; }
    namespace
    {
        constexpr int32 SecondsToTenths(double Seconds) { return int32(Seconds * 10.0 + 0.5); }
        /** Off, or a delay the Settings page offers: OpenGolfPlay's bounds in its steps. */
        bool IsAutoFastForwardChoice(int32 Value)
        {
            using namespace OpenGolfPlay;
            return Value == 0 || (Value >= SecondsToTenths(AutoSkipMinSeconds) && Value <= SecondsToTenths(AutoSkipMaxSeconds) &&
                (Value - SecondsToTenths(AutoSkipMinSeconds)) % SecondsToTenths(AutoSkipStepSeconds) == 0);
        }
    }
    FString DiagnosticPath(const FPreferences& P) { return FPaths::ConvertRelativePathToFull(P.DiagnosticDirectory.IsEmpty() ? FPaths::ProjectLogDir() : P.DiagnosticDirectory); }
    FString RecordingPath(const FPreferences& P) { return FPaths::ConvertRelativePathToFull(P.RecordingDirectory.IsEmpty() ? ShotRecording::DefaultRootDir() : P.RecordingDirectory); }
    FString ValidateDataDirectories(const FPreferences& P)
    {
        for (const FString& Directory : {DiagnosticPath(P), RecordingPath(P)})
        {
            FText Reason;
            if (!FPaths::ValidatePath(Directory, &Reason) || !IFileManager::Get().MakeDirectory(*Directory, true))
                return TEXT("Cannot use directory: ") + Directory;
            const FString Probe = Directory / (TEXT(".uopengolf-write-") + FGuid::NewGuid().ToString());
            if (!FFileHelper::SaveStringToFile(TEXT(""), *Probe)) return TEXT("Directory is not writable: ") + Directory;
            IFileManager::Get().Delete(*Probe);
        }
        return {};
    }
    bool BypassStartupMenu() { return FParse::Param(FCommandLine::Get(), TEXT("NoMainMenu")); }
    void FPreferences::Validate()
    {
        for (int32* Value : {&MotionBlur, &DepthOfField, &LeftHanded, &DistanceUnits, &PuttingUnits, &FixedCamera, &CupZoom, &HighContrast, &ReducedMotion, &CalculatedSpin, &Reconnect, &Provider, &OpenConnectLan, &AutoClub, &GreenUnits})
            *Value = FMath::Clamp(*Value, 0, 1);
        DiagnosticLevel = FMath::Clamp(DiagnosticLevel, 0, 4);
        RecordingDetail = FMath::Clamp(RecordingDetail, 0, 1);
        SpeedUnits = FMath::Clamp(SpeedUnits, 0, 2);
        Tracer = FMath::Clamp(Tracer, 0, 2); ShotData = FMath::Clamp(ShotData, 0, 2);
        if (AutoTee != 0 && AutoTee != 3 && AutoTee != 5 && AutoTee != 8) AutoTee = 3;
        if (HudPercent != 100 && HudPercent != 125 && HudPercent != 150) HudPercent = 100;
        if (TextPercent != 100 && TextPercent != 125 && TextPercent != 150) TextPercent = 100;
        Stimp = FMath::Clamp(Stimp, 8, 15);
        // The radius is 3 or 6 ft; the earlier 5, 8 and 10 ft choices became 6 ft.
        if (GimmieFeet == 5 || GimmieFeet == 8 || GimmieFeet == 10) GimmieFeet = 6;
        if (GimmieFeet != 0 && GimmieFeet != 3 && GimmieFeet != 6) GimmieFeet = FPreferences().GimmieFeet;
        if (FairwayStimpTenths < 25 || FairwayStimpTenths > 60 || FairwayStimpTenths % 5 != 0)
            FairwayStimpTenths = 40;
        if (WindMph != -1 && WindMph != 0 && WindMph != 5 && WindMph != 10 && WindMph != 20) WindMph = -1;
        if (!IsAutoFastForwardChoice(AutoFastForwardTenths)) AutoFastForwardTenths = FPreferences().AutoFastForwardTenths;
        if (OpenConnectPort < 1 || OpenConnectPort > 65535) OpenConnectPort = LaunchMonitorDefaultOpenConnectPort;
        // An avatar removed from the catalogue falls back to the account picture.
        if (!AvatarCatalog::Find(AvatarId)) AvatarId.Empty();
        AvatarAccount.TrimStartAndEndInline();
    }
    bool FPreferences::operator==(const FPreferences& Other) const
    {
        for (const FField& Field : Fields) if (this->*Field.Member != Other.*Field.Member) return false;
        return DiagnosticDirectory == Other.DiagnosticDirectory && RecordingDirectory == Other.RecordingDirectory && AvatarId == Other.AvatarId &&
            AvatarAccount == Other.AvatarAccount;
    }
    void FPreferences::ReadConfig(const FString& Filename)
    {
        FConfigFile Config; Config.Read(Filename);
        for (const FField& Field : Fields) Config.GetInt(Section, Field.Name, this->*Field.Member);
        Config.GetString(Section, TEXT("DiagnosticDirectory"), DiagnosticDirectory);
        Config.GetString(Section, TEXT("RecordingDirectory"), RecordingDirectory);
        Config.GetString(Section, TEXT("AvatarId"), AvatarId);
        Config.GetString(Section, TEXT("AvatarAccount"), AvatarAccount);
        // Earlier builds wrote their Off default with every other setting, so that Off starts at 3 ft once; an Off
        // saved from now on carries the current revision and is kept.
        int32 Revision = 0;
        Config.GetInt(Section, RevisionKey, Revision);
        if (Revision < GimmieOnRevision && GimmieFeet == 0)
            GimmieFeet = FPreferences().GimmieFeet;
        Validate();
    }
    bool FPreferences::WriteConfig(const FString& Filename) const
    {
        FConfigFile Config; Config.Read(Filename); Config.bCanSaveAllSections = true;
        for (const FField& Field : Fields) Config.SetInt64(Section, Field.Name, this->*Field.Member);
        Config.SetInt64(Section, RevisionKey, CurrentPreferencesRevision);
        Config.SetString(Section, TEXT("DiagnosticDirectory"), *DiagnosticDirectory);
        Config.SetString(Section, TEXT("RecordingDirectory"), *RecordingDirectory);
        Config.SetString(Section, TEXT("AvatarId"), *AvatarId);
        Config.SetString(Section, TEXT("AvatarAccount"), *AvatarAccount);
        return Config.Write(Filename);
    }
    namespace
    {
        IConsoleVariable* FindCVar(const TCHAR* Name) { return IConsoleManager::Get().FindConsoleVariable(Name); }
        int32 CVarInt(const TCHAR* Name, int32 Fallback) { IConsoleVariable* Var = FindCVar(Name); return Var ? Var->GetInt() : Fallback; }
        void SetCVar(const TCHAR* Name, int32 Value) { if (IConsoleVariable* Var = FindCVar(Name)) Var->Set(Value, ECVF_SetByGameSetting); }
    }
    const FPreferences& Get() { return Current; }
    void Load()
    {
        Current = {};
        Current.MotionBlur = CVarInt(TEXT("r.MotionBlurQuality"), 0) > 0;
        Current.DepthOfField = CVarInt(TEXT("r.DepthOfFieldQuality"), 0) > 0;
        // Automation uses deterministic defaults and never reads personal preferences.
        if (!BypassStartupMenu())
            Current.ReadConfig(FPaths::GeneratedConfigDir() / TEXT("UOpenGolfPreferences.ini"));
        Current.Validate();
    }
    void ApplyRuntime(UWorld* World)
    {
        ConfigureDiagnostics(Current);
        SetCVar(TEXT("r.MotionBlurQuality"), Current.MotionBlur ? 4 : 0);
        SetCVar(TEXT("r.DepthOfFieldQuality"), Current.DepthOfField ? 2 : 0);
        const auto* Mode = World ? World->GetAuthGameMode<AUOpenGolfGameMode>() : nullptr;
        if (World && !(Mode && Mode->GetCourse()))
            for (TActorIterator<AOpenFairwayBall> Ball(World); Ball; ++Ball)
                Ball->FairwayStimpFeet = FairwayStimpFeet(Current);
        if (World && World->GetGameInstance())
            if (auto* Monitor = World->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>())
            {
                Monitor->SetLeftHanded(Current.LeftHanded != 0);
                Monitor->SetSpinMode(Current.CalculatedSpin ? ESquareSpinMode::Calculated : ESquareSpinMode::Measured);
                Monitor->SetAutoReconnect(Current.Reconnect != 0);
                Monitor->SetOpenConnectEndpoint(Current.OpenConnectPort, Current.OpenConnectLan != 0);
                // Choosing Open Connect starts listening, so a connector can attach without another step.
                const ELaunchMonitorProvider Provider = Current.Provider ? ELaunchMonitorProvider::OpenConnect : ELaunchMonitorProvider::SquareHome;
                if (Monitor->GetProvider() != Provider)
                {
                    Monitor->SetProvider(Provider);
                    if (Provider == ELaunchMonitorProvider::OpenConnect)
                        Monitor->Connect();
                }
            }
    }
    bool Commit(FPreferences Preferences, UWorld* World)
    {
        Preferences.Validate();
        if (!ValidateDataDirectories(Preferences).IsEmpty()) return false;
        // Automation runs on defaults and must never overwrite the player's own preferences file.
        if (!BypassStartupMenu() && !Preferences.WriteConfig(FPaths::GeneratedConfigDir() / TEXT("UOpenGolfPreferences.ini"))) return false;
        Current = Preferences;
        ApplyRuntime(World);
        return true;
    }
    float DistanceFactor(bool bShort) { return (bShort ? Current.PuttingUnits : Current.DistanceUnits) ? 1.f : (bShort ? 3.28084f : 1.0936133f); }
    FString DistanceUnit(bool bShort) { return (bShort ? Current.PuttingUnits : Current.DistanceUnits) ? TEXT("m") : (bShort ? TEXT("ft") : TEXT("yd")); }
    bool ShortOnGreen(bool bOnGreen) { return bOnGreen && Current.GreenUnits == 0; }
    float SpeedFactor() { return Current.SpeedUnits == 0 ? 2.2369363f : Current.SpeedUnits == 1 ? 3.6f : 1.f; }
    FString SpeedUnit() { return Current.SpeedUnits == 0 ? TEXT("mph") : Current.SpeedUnits == 1 ? TEXT("km/h") : TEXT("m/s"); }
    FString Distance(float Meters, bool bShort) { return FString::Printf(TEXT("%.1f %s"), Meters * DistanceFactor(bShort), *DistanceUnit(bShort)); }
    FString RoundDistance(float Meters, bool bShort) { return FString::Printf(TEXT("%d %s"), FMath::RoundToInt(Meters * DistanceFactor(bShort)), *DistanceUnit(bShort)); }
    FString Speed(float Mps) { return FString::Printf(TEXT("%.1f %s"), Mps * SpeedFactor(), *SpeedUnit()); }
}
