; LotusKey Windows Installer Script (Inno Setup 6)
; Build from repository root:
;   iscc /DMyAppVersion=2.4.0 packaging\windows\LotusKey.iss

#ifndef MyAppVersion
  #define MyAppVersion "2.4.0"
#endif
#ifndef MyAppName
  #define MyAppName "Lotus Key"
#endif
#ifndef MyAppPublisher
  #define MyAppPublisher "Victor Pham"
#endif
#ifndef MyAppURL
  #define MyAppURL "https://github.com/victorpham1995/lotuskey"
#endif
#ifndef MyAppExeName
  #define MyAppExeName "LotusKey.exe"
#endif
#ifndef MyBuildDir64
  #define MyBuildDir64 "..\..\build-x64\Release"
#endif
#ifndef MyBuildDir32
  #define MyBuildDir32 "..\..\build-win32\Release"
#endif
#ifndef MyRepoRoot
  #define MyRepoRoot "..\.."
#endif
#ifndef MyOutputDir
  #define MyOutputDir "..\..\dist"
#endif

[Setup]
AppId={{B7E4E5A9-6C3D-4F18-9A4B-2E5A88D9C101}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
AllowNoIcons=yes
LicenseFile={#MyRepoRoot}\LICENSE
SetupIconFile={#MyRepoRoot}\platform\windows\resources\lotuskey.ico
OutputDir={#MyOutputDir}
OutputBaseFilename=LotusKey-{#MyAppVersion}-win64-setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.dll
RestartApplications=no
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "Launch LotusKey automatically when Windows starts (minimized)"; GroupDescription: "Additional options:"
Name: "registertsf"; Description: "Register Text Services Framework (TSF) COM bridge (64-bit & 32-bit)"; GroupDescription: "Additional options:"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#MyBuildDir64}\LotusKey.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyBuildDir64}\lotuskey_tsf64.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyBuildDir32}\lotuskey_tsf32.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyRepoRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "LotusKey"; ValueData: """{app}\{#MyAppExeName}"" --minimized"; Flags: uninsdeletevalue; Tasks: autostart

[InstallDelete]
Type: files; Name: "{app}\LotusKey.exe"
Type: files; Name: "{app}\lotuskey_tsf64.dll"
Type: files; Name: "{app}\lotuskey_tsf32.dll"

[Run]
Filename: "{sys}\regsvr32.exe"; Parameters: "/s ""{app}\lotuskey_tsf64.dll"""; Tasks: registertsf; Flags: runhidden waituntilterminated; StatusMsg: "Registering 64-bit TSF COM bridge..."
Filename: "{syswow64}\regsvr32.exe"; Parameters: "/s ""{app}\lotuskey_tsf32.dll"""; Check: IsWin64; Tasks: registertsf; Flags: runhidden waituntilterminated; StatusMsg: "Registering 32-bit TSF COM bridge..."
Filename: "{app}\{#MyAppExeName}"; Parameters: "--minimized"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/F /IM LotusKey.exe"; RunOnceId: "KillLotusKey"; Flags: runhidden waituntilterminated
Filename: "{sys}\regsvr32.exe"; Parameters: "/s /u ""{app}\lotuskey_tsf64.dll"""; RunOnceId: "UnregTsf64"; Flags: runhidden waituntilterminated
Filename: "{syswow64}\regsvr32.exe"; Parameters: "/s /u ""{app}\lotuskey_tsf32.dll"""; Check: IsWin64; RunOnceId: "UnregTsf32"; Flags: runhidden waituntilterminated

[Code]
const
  kLotusKeyMutexName = 'Local\LotusKey_SingleInstance_v1';

function StopRunningLotusKey(SilentMode: Boolean): Boolean;
var
  ResultCode: Integer;
begin
  Result := True;
  if CheckForMutexes(kLotusKeyMutexName) then
  begin
    if not SilentMode then
    begin
      if MsgBox('LotusKey is currently running and must be closed before continuing.' #13#10 +
                'Close LotusKey automatically and continue?',
                mbConfirmation, MB_YESNO) <> IDYES then
      begin
        Result := False;
        Exit;
      end;
    end;
    Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM LotusKey.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Sleep(400);
  end
  else
  begin
    // Ensure any lingering headless or tray process is terminated cleanly
    Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM LotusKey.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end;
end;

procedure UnregisterExistingTsf();
var
  ResultCode: Integer;
  Tsf64Path, Tsf32Path: String;
begin
  Tsf64Path := ExpandConstant('{app}\lotuskey_tsf64.dll');
  if FileExists(Tsf64Path) then
  begin
    Exec(ExpandConstant('{sys}\regsvr32.exe'), '/s /u "' + Tsf64Path + '"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end;

  if IsWin64 then
  begin
    Tsf32Path := ExpandConstant('{app}\lotuskey_tsf32.dll');
    if FileExists(Tsf32Path) then
    begin
      Exec(ExpandConstant('{syswow64}\regsvr32.exe'), '/s /u "' + Tsf32Path + '"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    end;
  end;
end;

function InitializeSetup(): Boolean;
begin
  Result := StopRunningLotusKey(WizardSilent);
end;

function InitializeUninstall(): Boolean;
begin
  Result := StopRunningLotusKey(UninstallSilent);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    UnregisterExistingTsf();
  end;
end;
