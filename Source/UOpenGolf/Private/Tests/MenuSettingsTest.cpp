// SPDX-License-Identifier: MIT
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "TestMaps.h"
#include "OpenGolfSettings.h"
#include "Play/OpenGolfHoleRound.h"
#include "OpenLaunchMonitorSubsystem.h"
#include "Editor.h"
#include "Tests/PermissionTestAccess.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "FileHelpers.h"
#include "Tests/AutomationEditorCommon.h"
#include "UOpenGolfGameMode.h"
#include "UOpenGolfPlayerController.h"
#include "OpenFairwayBall.h"
#include "InputCoreTypes.h"
#include "Misc/Paths.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Framework/Application/SlateApplication.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuPreferencesTest,"UOpenGolf.Menu.PreferenceValidation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMenuPreferencesTest::RunTest(const FString&)
{
    GolfSettings::FPreferences P;
    TestEqual(TEXT("Stimp preserves existing default"),P.Stimp,10);
    TestEqual(TEXT("Auto tee preserves existing default"),P.AutoTee,3);
    TestEqual(TEXT("Auto club is on by default"),P.AutoClub,1);
    TestEqual(TEXT("Gimmie is on at 3 ft by default"),P.GimmieFeet,3);
    P.AutoClub=5;P.Validate();TestEqual(TEXT("Auto club clamps"),P.AutoClub,1);
    P.AutoClub=-2;P.Validate();TestEqual(TEXT("Auto club clamps to off"),P.AutoClub,0);
    P.AutoClub=1;
    TestEqual(TEXT("Green distances start in putting units"),P.GreenUnits,0);
    P.GreenUnits=5;P.Validate();TestEqual(TEXT("Green distances clamp"),P.GreenUnits,1);
    P.GreenUnits=-2;P.Validate();TestEqual(TEXT("Green distances clamp to putting units"),P.GreenUnits,0);
    TestEqual(TEXT("Default diagnostic level"), P.DiagnosticLevel, 3);
    TestEqual(TEXT("Default recording detail"), P.RecordingDetail, 1);
    P.DiagnosticLevel = 99; P.RecordingDetail = -1; P.Validate();
    TestEqual(TEXT("Log level clamps"), P.DiagnosticLevel, 4);
    TestEqual(TEXT("Recording detail clamps"), P.RecordingDetail, 0);
    P.DiagnosticDirectory = FPaths::ProjectSavedDir() / TEXT("Automation/Logs");
    P.RecordingDirectory = FPaths::ProjectSavedDir() / TEXT("Automation/Recordings");
    P.Stimp=999;P.AutoTee=-7;P.GimmieFeet=11;P.HudPercent=0;P.SpeedUnits=9;P.Validate();
    TestEqual(TEXT("Stimp clamps"),P.Stimp,15);TestEqual(TEXT("Invalid tee time recovers"),P.AutoTee,3);
    TestEqual(TEXT("An unknown radius plays the default 3 ft"),P.GimmieFeet,3);TestEqual(TEXT("Invalid scale recovers"),P.HudPercent,100);
    P.AutoTee=0;P.Stimp=8;P.Validate();TestEqual(TEXT("Manual persists validation"),P.AutoTee,0);
    for(int32 Radius:{0,3,6}){P.GimmieFeet=Radius;P.Validate();TestEqual(TEXT("Approved radius"),P.GimmieFeet,Radius);}
    // The old 5, 8 and 10 ft choices became 6 ft when the radius was cut to 3 or 6 ft.
    for(int32 Radius:{5,8,10}){P.GimmieFeet=Radius;P.Validate();TestEqual(TEXT("An old radius becomes 6 ft"),P.GimmieFeet,6);}
    TestEqual(TEXT("Fairway speed starts at the standard 4.0 ft"),GolfSettings::FPreferences().FairwayStimpTenths,40);
    for(int32 Tenths:{25,30,35,40,45,50,55,60}){P.FairwayStimpTenths=Tenths;P.Validate();TestEqual(TEXT("Approved fairway speed"),P.FairwayStimpTenths,Tenths);}
    P.FairwayStimpTenths=74;P.Validate();TestEqual(TEXT("An unknown fairway speed plays the standard"),P.FairwayStimpTenths,40);
    TestEqual(TEXT("Fairway speed in feet"),GolfSettings::FairwayStimpFeet(P),4.0f);
    TestEqual(TEXT("Auto fast-forward starts at 4.5 s"),GolfSettings::FPreferences().AutoFastForwardTenths,45);
    for(int32 Tenths:{0,35,40,45,50,55,60,65}){P.AutoFastForwardTenths=Tenths;P.Validate();TestEqual(TEXT("Approved auto fast-forward delay"),P.AutoFastForwardTenths,Tenths);}
    for(int32 Tenths:{-5,10,30,37,70,999}){P.AutoFastForwardTenths=Tenths;P.Validate();TestEqual(TEXT("An unknown auto fast-forward delay plays 4.5 s"),P.AutoFastForwardTenths,45);}
    P.AutoFastForwardTenths=0;TestEqual(TEXT("Auto fast-forward off has no delay"),GolfSettings::AutoFastForwardSeconds(P),0.0);
    P.AutoFastForwardTenths=65;TestEqual(TEXT("Auto fast-forward delay in seconds"),GolfSettings::AutoFastForwardSeconds(P),6.5);
    TestEqual(TEXT("Square Home is the default provider"),P.Provider,0);
    TestEqual(TEXT("Default connector port"),P.OpenConnectPort,LaunchMonitorDefaultOpenConnectPort);
    P.Provider=7;P.OpenConnectPort=70000;P.OpenConnectLan=4;P.Validate();
    TestEqual(TEXT("Provider clamps"),P.Provider,1);TestEqual(TEXT("Invalid port recovers"),P.OpenConnectPort,LaunchMonitorDefaultOpenConnectPort);TestEqual(TEXT("LAN clamps"),P.OpenConnectLan,1);
    P.OpenConnectPort=5921;P.Validate();TestEqual(TEXT("Custom port kept"),P.OpenConnectPort,5921);
    TestTrue(TEXT("No avatar is picked by default"),P.AvatarId.IsEmpty()&&P.AvatarAccount.IsEmpty());
    P.AvatarId=TEXT("NotAnAvatar");P.AvatarAccount=TEXT("account-key");P.Validate();
    TestTrue(TEXT("An unknown avatar is cleared"),P.AvatarId.IsEmpty());
    P.AvatarId=TEXT("Birdie");P.Validate();TestEqual(TEXT("A catalogue avatar is kept"),P.AvatarId,FString(TEXT("Birdie")));
    TestEqual(TEXT("The avatar keeps the account it was picked for"),P.AvatarAccount,FString(TEXT("account-key")));
    auto* Monitor=NewObject<UOpenLaunchMonitorSubsystem>(NewObject<UGameInstance>());Monitor->SetSpinMode(ESquareSpinMode::Calculated);
    TestEqual(TEXT("Spin mode retained before connection"),Monitor->GetSpinMode(),ESquareSpinMode::Calculated);
    Monitor->SetSpinMode(ESquareSpinMode::Measured);TestEqual(TEXT("Measured selectable"),Monitor->GetSpinMode(),ESquareSpinMode::Measured);
    const FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Automation")/(FGuid::NewGuid().ToString()+TEXT(".ini")));
    P.CalculatedSpin=1;P.AutoTee=0;P.GimmieFeet=6;P.FairwayStimpTenths=55;P.AutoFastForwardTenths=50;TestTrue(TEXT("Write preferences"),P.WriteConfig(File));
    GConfig->UnloadFile(File);
    GolfSettings::FPreferences Loaded;Loaded.ReadConfig(File);
    TestTrue(TEXT("Preferences survive disk round trip"),P==Loaded);
    TestEqual(TEXT("The avatar survives the disk round trip"),Loaded.AvatarId,FString(TEXT("Birdie")));
    GConfig->UnloadFile(File);IFileManager::Get().Delete(*File);

    // Builds before the 3 ft default saved Off as their default Gimmie; such a file starts at 3 ft once.
    const auto ReadEarlierFile=[this,&File](int32 GimmieFeet)
    {
        TestTrue(TEXT("Write an earlier preferences file"),FFileHelper::SaveStringToFile(
            FString::Printf(TEXT("[UOpenGolf.Preferences.v1]\nStimp=12\nGimmieFeet=%d\n"),GimmieFeet),*File));
        GolfSettings::FPreferences Earlier;Earlier.ReadConfig(File);
        GConfig->UnloadFile(File);IFileManager::Get().Delete(*File);
        return Earlier;
    };
    const GolfSettings::FPreferences EarlierOff=ReadEarlierFile(0);
    TestEqual(TEXT("An earlier saved Off starts at 3 ft"),EarlierOff.GimmieFeet,3);
    TestEqual(TEXT("The earlier file's other choices are kept"),EarlierOff.Stimp,12);
    TestEqual(TEXT("An earlier 6 ft choice is kept"),ReadEarlierFile(6).GimmieFeet,6);
    GolfSettings::FPreferences ChosenOff;ChosenOff.GimmieFeet=0;
    TestTrue(TEXT("Write a Gimmie turned off"),ChosenOff.WriteConfig(File));
    GConfig->UnloadFile(File);
    GolfSettings::FPreferences ReloadedOff;ReloadedOff.ReadConfig(File);
    TestEqual(TEXT("Off chosen now stays off"),ReloadedOff.GimmieFeet,0);
    GConfig->UnloadFile(File);IFileManager::Get().Delete(*File);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuGimmieTest,"UOpenGolf.Menu.GimmieScoring",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMenuGimmieTest::RunTest(const FString&)
{
    for(float Radius:{3.f,6.f})
    {
        FOpenGolfHoleRound Round;Round.Start(4);Round.RecordStroke(false,false);
        TestFalse(TEXT("Outside radius"),Round.TryConcede(Radius*.3048f+.001f,Radius,true));
        TestFalse(TEXT("Off green"),Round.TryConcede(.1f,Radius,false));
        TestTrue(TEXT("Inclusive boundary"),Round.TryConcede(Radius*.3048f,Radius,true));
        TestEqual(TEXT("Shot plus conceded putt"),Round.Strokes,2);TestEqual(TEXT("One putt"),Round.Putts,1);
        TestTrue(TEXT("Separate conceded state"),Round.bConceded);
        TestFalse(TEXT("Duplicate cannot score"),Round.TryConcede(.1f,Radius,true));TestEqual(TEXT("Still two strokes"),Round.Strokes,2);
    }
    FOpenGolfHoleRound R;R.Start(4);TestFalse(TEXT("Off"),R.TryConcede(.1f,0,true));
    R.bPractice=true;TestFalse(TEXT("Practice cannot concede"),R.TryConcede(.1f,10,true));
    R.Start(4);R.RecordStroke(true,true);TestFalse(TEXT("Physical hole-out no extra stroke"),R.TryConcede(0,10,true));TestEqual(TEXT("Physical putt stays one"),R.Strokes,1);
    return true;
}
class FCheckMenuIsolation : public IAutomationLatentCommand
{
public:
    explicit FCheckMenuIsolation(FAutomationTestBase* T):Test(T){}
    bool Update() override
    {
        if(GetCurrentRunTime()>60){Test->AddError(TEXT("Menu input isolation timed out"));return true;}
        UWorld* W=GEditor->PlayWorld;auto* M=W&&W->HasBegunPlay()?W->GetAuthGameMode<AUOpenGolfGameMode>():nullptr;
        auto* P=W?Cast<AUOpenGolfPlayerController>(W->GetFirstPlayerController()):nullptr;
        if(!M||!M->GetBall()||!P)return false;
        auto* Monitor=W->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>();
        if(Stage==0)
        {
            Before=M->GetBall()->GetShotNumber();P->OpenMainMenu();Test->TestTrue(TEXT("Menu opens"),P->IsMainMenuOpen());
            Test->TestFalse(TEXT("Aim blocked"),P->SetAimYaw(15));Test->TestFalse(TEXT("Forwarded gameplay key blocked"),P->ForwardUIKey(EKeys::H,true));
            Monitor->InjectReplayShotAt(0);Test->TestEqual(TEXT("Incoming shot rejected"),M->GetBall()->GetShotNumber(),Before);
            P->SetMainMenuOpen(false);Stage=1;return false;
        }
        Test->TestEqual(TEXT("Rejected shot not queued on resume"),M->GetBall()->GetShotNumber(),Before);
        FOpenGolfPermissionTestAccess::Set(W);
        Monitor->InjectReplayShotAt(0);Test->TestTrue(TEXT("Shots work after resume"),M->GetBall()->GetShotNumber()>Before);
        return true;
    }
private: FAutomationTestBase* Test;int32 Stage=0,Before=0;
};
class FCheckReturnToMainMenu : public IAutomationLatentCommand
{
public:
    explicit FCheckReturnToMainMenu(FAutomationTestBase* T):Test(T){}
    bool Update() override
    {
        if(GetCurrentRunTime()>90){Test->AddError(TEXT("Return to main menu timed out"));return true;}
        UWorld* W=GEditor->PlayWorld;auto* M=W&&W->HasBegunPlay()?W->GetAuthGameMode<AUOpenGolfGameMode>():nullptr;
        auto* P=W?Cast<AUOpenGolfPlayerController>(W->GetFirstPlayerController()):nullptr;
        if(!M||!M->GetBall()||!P)return false;
        auto* Monitor=W->GetGameInstance()->GetSubsystem<UOpenLaunchMonitorSubsystem>();
        if(Stage==0)
        {
            // Enter Training through the menu's own Escape handling, then pause.
            P->OpenMainMenu();Test->TestFalse(TEXT("Main menu before Training"),P->IsPauseMenu());
            FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Escape,FModifierKeysState(),0,false,0,0));
            Test->TestFalse(TEXT("Escape enters Training"),P->IsMainMenuOpen());
            P->OpenMainMenu();Test->TestTrue(TEXT("Escape in Training opens the pause menu"),P->IsPauseMenu());
            OldController=P;OldMonitor=Monitor;
            P->ReturnToMainMenu();Stage=1;return false;
        }
        if(P==OldController.Get())return false;
        Test->TestTrue(TEXT("Main menu open after returning"),P->IsMainMenuOpen());
        Test->TestFalse(TEXT("It is the main menu, not the pause menu"),P->IsPauseMenu());
        Test->TestTrue(TEXT("The launch monitor subsystem survives"),Monitor==OldMonitor.Get());
        return true;
    }
private: FAutomationTestBase* Test;int32 Stage=0;TWeakObjectPtr<AUOpenGolfPlayerController> OldController;TWeakObjectPtr<UOpenLaunchMonitorSubsystem> OldMonitor;
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuReturnTest,"UOpenGolf.Menu.ReturnToMainMenu",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMenuReturnTest::RunTest(const FString&)
{
    if(!FEditorFileUtils::LoadMap(TestMaps::Range,false,true))return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckReturnToMainMenu>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMenuIsolationTest,"UOpenGolf.Menu.InputIsolation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMenuIsolationTest::RunTest(const FString&)
{
    if(!FEditorFileUtils::LoadMap(TestMaps::Range,false,true))return false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckMenuIsolation>(this));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());return true;
}
#endif
