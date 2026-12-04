; SPDX-License-Identifier: MIT
; Windows installer for a packaged UOpenGolf build. The same Setup installs, upgrades in place and, run by the game
; with /SILENT, applies an in-game update. Build it with Assets/Installer/build_installer.ps1, which passes:
;   AppVersion        release version, such as 0.0.8 or 0.0.8-rc.1
;   AppNumericVersion the same as four numbers, such as 0.0.8.0
;   SourceDir         the packaged game folder (UOpenGolf.exe, UOpenGolf\, Engine\)
;   OutputDir, OutputBaseFilename
;   VCRedistX64Major, VCRedistX64Minor, VCRedistArm64Major, VCRedistArm64Minor
;                     version of the Microsoft Visual C++ Runtime installers in SourceDir\Engine\Extras\Redist\en-us

#ifndef AppVersion
  #error Build with build_installer.ps1, which passes AppVersion and the other defines.
#endif
#ifndef VCRedistX64Major
  #error Build with build_installer.ps1, which passes the bundled Visual C++ Runtime version.
#endif

#define AppName "UOpenGolf"
#define AppExe "UOpenGolf.exe"
#define GameExe "UOpenGolf\Binaries\Win64\UOpenGolf.exe"

[Setup]
; Never change AppId: it is how a newer Setup finds and upgrades an existing install.
AppId={{61A65027-869B-4F6E-B129-6BB1DE2BFB3E}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=uopengolf contributors
AppPublisherURL=https://github.com/digitalhand/uopengolf
AppSupportURL=https://github.com/digitalhand/uopengolf/issues
AppUpdatesURL=https://github.com/digitalhand/uopengolf/releases
VersionInfoVersion={#AppNumericVersion}
; Per-user install: no administrator prompt, and the game can always update its own folder.
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\{#AppName}
DisableProgramGroupPage=yes
; The folder is asked for on the first install only; upgrades reuse it.
DisableDirPage=auto
UsePreviousAppDir=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}
; The game's .pak files are already compressed, so a slower setting saves little.
Compression=lzma2/fast
SolidCompression=no
WizardStyle=modern
; The same icon UnrealBuildTool embeds in the game executable.
SetupIconFile={#SourcePath}..\..\Build\Windows\Application.ico
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\{#AppExe}
SetupLogging=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[InstallDelete]
; Content is replaced as a whole, so a file dropped from a newer build can't be loaded from an older one.
Type: filesandordirs; Name: "{app}\UOpenGolf\Content\Paks"

[Files]
; Saved\ (settings, sign-in, logs) is never in a package, and Setup never removes files it didn't install, so it is kept.
; Debug symbols ship separately, as in the zip.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "\UOpenGolf\Saved,\Engine\Saved,*.pdb"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
; Offered as "Launch" after a normal install; always run after a silent in-game update, which restarts the game.
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall

[Code]
function IsLocked(const Path: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if not FileExists(Path) then Exit;
  try
    Stream := TFileStream.Create(Path, fmOpenReadWrite or fmShareExclusive);
    Stream.Free;
  except
    Result := True;
  end;
end;

{ An in-game update starts Setup and then quits; wait for the game to finish closing before files are replaced. }
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Waited: Integer;
begin
  Result := '';
  Waited := 0;
  while (IsLocked(ExpandConstant('{app}\{#AppExe}')) or IsLocked(ExpandConstant('{app}\{#GameExe}'))) and (Waited < 60000) do
  begin
    Sleep(500);
    Waited := Waited + 500;
  end;
  if Waited >= 60000 then
    Result := '{#AppName} is still running. Close it, then run this installer again.';
end;

{ The game's launcher stub (the top-level {#AppExe}) refuses to start without the Microsoft Visual C++ Runtime its engine
  bundles. It checks the device's own architecture (arm64 on ARM devices), so this does too. }
const
  VCRuntimesKey = 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\';

function RuntimeArch: String;
begin
  if IsArm64 then
    Result := 'arm64'
  else
    Result := 'x64';
end;

function RuntimeCurrent(const RootKey: Integer; const MinMajor, MinMinor: Cardinal): Boolean;
var
  Key: String;
  Installed, Major, Minor: Cardinal;
begin
  Result := False;
  Key := VCRuntimesKey + RuntimeArch;
  if not RegQueryDWordValue(RootKey, Key, 'Installed', Installed) then Exit;
  if not RegQueryDWordValue(RootKey, Key, 'Major', Major) then Exit;
  if not RegQueryDWordValue(RootKey, Key, 'Minor', Minor) then Exit;
  Result := (Installed = 1) and ((Major > MinMajor) or ((Major = MinMajor) and (Minor >= MinMinor)));
end;

{ True when the runtime is missing or older than the one in this package. }
function VCRuntimeNeeded: Boolean;
var
  MinMajor, MinMinor: Cardinal;
begin
  if IsArm64 then
  begin
    MinMajor := {#VCRedistArm64Major};
    MinMinor := {#VCRedistArm64Minor};
  end
  else
  begin
    MinMajor := {#VCRedistX64Major};
    MinMinor := {#VCRedistX64Minor};
  end;
  { The stub also loads these two DLLs; a registry entry left behind by a broken uninstall doesn't count. }
  Result := not (RuntimeCurrent(HKLM64, MinMajor, MinMinor) or RuntimeCurrent(HKLM32, MinMajor, MinMinor))
    or not FileExists(ExpandConstant('{sys}\msvcp140_2.dll'))
    or not FileExists(ExpandConstant('{sys}\vcruntime140_1.dll'));
end;

procedure AddMemoPart(var Memo: String; const Part, NewLine: String);
begin
  if Part <> '' then
    Memo := Memo + Part + NewLine + NewLine;
end;

{ The standard summary, plus the runtime when Setup will install it, so the administrator prompt isn't a surprise. }
function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo,
  MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := '';
  AddMemoPart(Result, MemoUserInfoInfo, NewLine);
  AddMemoPart(Result, MemoDirInfo, NewLine);
  AddMemoPart(Result, MemoTypeInfo, NewLine);
  AddMemoPart(Result, MemoComponentsInfo, NewLine);
  AddMemoPart(Result, MemoGroupInfo, NewLine);
  AddMemoPart(Result, MemoTasksInfo, NewLine);
  if VCRuntimeNeeded then
    Result := Result + 'Microsoft Visual C++ Runtime (' + RuntimeArch + '):' + NewLine + Space +
      'Will be installed or updated. {#AppName} needs it to start; Windows asks for administrator approval for this step.';
end;

procedure InstallVCRuntime;
var
  Installer: String;
  Code: Integer;
begin
  Installer := ExpandConstant('{app}\Engine\Extras\Redist\en-us\vc_redist.' + RuntimeArch + '.exe');
  WizardForm.StatusLabel.Caption := 'Installing Microsoft Visual C++ Runtime...';
  WizardForm.FilenameLabel.Caption := '';
  Log('Microsoft Visual C++ Runtime is missing or out of date; running ' + Installer);
  { ShellExec, not Exec: it shows the administrator prompt the runtime installer needs, while Setup stays per-user.
    1638: a newer version is already installed. 3010: installed, takes full effect after a restart. }
  if ShellExec('', Installer, '/install /passive /norestart', '', SW_SHOW, ewWaitUntilTerminated, Code) and
    ((Code = 0) or (Code = 1638) or (Code = 3010)) then
    Log(Format('Microsoft Visual C++ Runtime installer finished (exit %d).', [Code]))
  else
  begin
    Log(Format('Microsoft Visual C++ Runtime was not installed (code %d).', [Code]));
    SuppressibleMsgBox('{#AppName} needs the Microsoft Visual C++ Runtime (' + RuntimeArch + '), which was not ' +
      'installed (code ' + IntToStr(Code) + ').' + #13#10#13#10 +
      '{#AppName} offers to install it again when it starts. You can also install the latest ' + RuntimeArch +
      ' version from Microsoft:' + #13#10 + 'https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist',
      mbError, MB_OK, IDOK);
  end;
end;

{ After the files are in place, so the runtime installer is the copy just installed, and before the game is launched
  by the Run section. }
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and VCRuntimeNeeded then
    InstallVCRuntime;
end;
