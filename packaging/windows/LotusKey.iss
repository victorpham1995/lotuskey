; LotusKey Windows Installer Script (Inno Setup 6)
; Build from repository root:
;   iscc /DMyAppVersion=2.5.0 packaging\windows\LotusKey.iss

#ifndef MyAppVersion
  #define MyAppVersion "2.5.0"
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
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
PrivilegesRequired=admin
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.dll
RestartApplications=no
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
#if FileExists(CompilerPath + "Languages\Vietnamese.isl")
Name: "vietnamese"; MessagesFile: "compiler:Languages\Vietnamese.isl"
#else
Name: "vietnamese"; MessagesFile: "compiler:Default.isl"
#endif

[CustomMessages]
english.AutostartTask=Launch Lotus Key automatically when Windows starts (minimized)
vietnamese.AutostartTask=Khởi động Lotus Key cùng Windows (thu nhỏ vào khay)
english.RegisterTsfTask=Register Text Services Framework (TSF) COM bridge (64-bit & 32-bit)
vietnamese.RegisterTsfTask=Đăng ký TSF COM Bridge (64-bit & 32-bit)
english.AdditionalOptions=Additional options:
vietnamese.AdditionalOptions=Tùy chọn thêm:
english.RegTsf64Msg=Registering 64-bit TSF COM bridge...
vietnamese.RegTsf64Msg=Đang đăng ký TSF COM Bridge 64-bit...
english.RegTsf32Msg=Registering 32-bit TSF COM bridge...
vietnamese.RegTsf32Msg=Đang đăng ký TSF COM Bridge 32-bit...
english.CloseRunningPrompt=Lotus Key is currently running and must be closed before continuing.%nClose Lotus Key and continue?
vietnamese.CloseRunningPrompt=Lotus Key đang chạy và cần đóng trước khi tiếp tục.%nĐóng Lotus Key rồi tiếp tục?

[Tasks]
Name: "autostart"; Description: "{cm:AutostartTask}"; GroupDescription: "{cm:AdditionalOptions}"
Name: "registertsf"; Description: "{cm:RegisterTsfTask}"; GroupDescription: "{cm:AdditionalOptions}"; Flags: unchecked
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#MyBuildDir64}\LotusKey.exe"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "{#MyBuildDir64}\lotuskey_tsf64.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete
Source: "{#MyBuildDir32}\lotuskey_tsf32.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace uninsrestartdelete skipifsourcedoesntexist
Source: "{#MyRepoRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "LotusKey"; ValueData: """{app}\{#MyAppExeName}"" --minimized"; Flags: uninsdeletevalue; Tasks: autostart
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "LotusKey"; Flags: deletevalue uninsdeletevalue; Tasks: not autostart
Root: HKLM; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "LotusKey"; Flags: deletevalue uninsdeletevalue

[Run]
Filename: "{sys}\regsvr32.exe"; Parameters: "/s ""{app}\lotuskey_tsf64.dll"""; Tasks: registertsf; Flags: runhidden waituntilterminated; StatusMsg: "{cm:RegTsf64Msg}"
Filename: "{syswow64}\regsvr32.exe"; Parameters: "/s ""{app}\lotuskey_tsf32.dll"""; Check: IsWin64 and FileExists(ExpandConstant('{app}\lotuskey_tsf32.dll')); Tasks: registertsf; Flags: runhidden waituntilterminated; StatusMsg: "{cm:RegTsf32Msg}"
Filename: "{app}\{#MyAppExeName}"; Parameters: "--minimized"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[UninstallRun]
Filename: "{sys}\schtasks.exe"; Parameters: "/Delete /TN ""LotusKey_Autostart"" /F"; RunOnceId: "DelLotusTask"; Flags: runhidden waituntilterminated
Filename: "{sys}\regsvr32.exe"; Parameters: "/s /u ""{app}\lotuskey_tsf64.dll"""; RunOnceId: "UnregTsf64"; Flags: runhidden waituntilterminated
Filename: "{syswow64}\regsvr32.exe"; Parameters: "/s /u ""{app}\lotuskey_tsf32.dll"""; Check: IsWin64 and FileExists(ExpandConstant('{app}\lotuskey_tsf32.dll')); RunOnceId: "UnregTsf32"; Flags: runhidden waituntilterminated

[Code]
const
  kLotusKeyMsgClass  = 'LotusKeyHiddenMsgWnd_v1';
  kWmClose           = $0010;
  kTsfClsidRegKey    = 'SOFTWARE\Classes\CLSID\{7A3E4C10-9F2B-4B8E-A1D5-6C8F42E90B11}\InprocServer32';

var
  PrevTsfWasRegistered: Boolean;

function PostMessageW(hWnd: HWND; Msg: UINT; wParam, lParam: LongInt): BOOL;
  external 'PostMessageW@user32.dll stdcall';

function IsTsfCurrentlyRegistered(): Boolean;
begin
  Result := RegKeyExists(HKEY_LOCAL_MACHINE, kTsfClsidRegKey);
end;

function StopRunningLotusKey(SilentMode: Boolean): Boolean;
var
  ResultCode: Integer;
  MsgWnd: HWND;
  Attempts: Integer;
  UserName: String;
begin
  Result := True;
  MsgWnd := FindWindowByClassName(kLotusKeyMsgClass);
  if MsgWnd <> 0 then
  begin
    if not SilentMode then
    begin
      if MsgBox(CustomMessage('CloseRunningPrompt'),
                mbConfirmation, MB_YESNO) <> IDYES then
      begin
        Result := False;
        Exit;
      end;
    end;
    PostMessageW(MsgWnd, kWmClose, 0, 0);
    Attempts := 0;
    while (FindWindowByClassName(kLotusKeyMsgClass) <> 0) and (Attempts < 20) do
    begin
      Sleep(150);
      Attempts := Attempts + 1;
    end;
    if FindWindowByClassName(kLotusKeyMsgClass) <> 0 then
    begin
      UserName := GetUserNameString;
      if UserName <> '' then
      begin
        Exec(ExpandConstant('{sys}\taskkill.exe'),
             '/F /IM LotusKey.exe /FI "USERNAME eq ' + UserName + '"',
             '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
        Sleep(250);
      end;
    end;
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

procedure RegisterUpgradedTsfIfNeeded();
var
  ResultCode: Integer;
  Tsf64Path, Tsf32Path: String;
begin
  if not PrevTsfWasRegistered or WizardIsTaskSelected('registertsf') then
    Exit;

  Tsf64Path := ExpandConstant('{app}\lotuskey_tsf64.dll');
  if FileExists(Tsf64Path) then
  begin
    Exec(ExpandConstant('{sys}\regsvr32.exe'), '/s "' + Tsf64Path + '"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end;

  if IsWin64 then
  begin
    Tsf32Path := ExpandConstant('{app}\lotuskey_tsf32.dll');
    if FileExists(Tsf32Path) then
    begin
      Exec(ExpandConstant('{syswow64}\regsvr32.exe'), '/s "' + Tsf32Path + '"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    end;
  end;
end;

function InitializeSetup(): Boolean;
begin
  PrevTsfWasRegistered := IsTsfCurrentlyRegistered();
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
    if not PrevTsfWasRegistered then
      PrevTsfWasRegistered := IsTsfCurrentlyRegistered();
    UnregisterExistingTsf();
  end
  else if CurStep = ssPostInstall then
  begin
    RegisterUpgradedTsfIfNeeded();
  end;
end;
