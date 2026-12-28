; AuroraPrefire v1.8.10 - real Windows installer (Inno Setup 6).
; Build from the repo root:  ISCC.exe installer\PixelMacro.iss
; Needs dist\AuroraPrefire.exe and dist\Runtime Broker.exe (made by release1724.ps1).
#define MyAppName "AuroraPrefire"
#define MyAppVersion "1.8.10"
#define MyAppPublisher "AuroraPrefire"
#define MyAppExeName "AuroraPrefire.exe"
#define MyAppId "{7B2E6D4C-9C2A-4E5B-8F0A-3D5C1B7A9E42}"

[Setup]
AppId={{#MyAppId}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=AuroraPrefire-Setup-v{#MyAppVersion}
SetupIconFile=..\pixelmacro-changed\assets\app.ico
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
VersionInfoVersion=1.8.10.0
VersionInfoProductName={#MyAppName}
VersionInfoDescription={#MyAppName} Setup

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "..\dist\AuroraPrefire.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\Runtime Broker.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autoprograms}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[Code]
var
  AlreadyDetected: Boolean;
  AlreadyChoicePage: TInputOptionWizardPage;
  ExistingUninstaller: String;

function DetectExistingInstall(): Boolean;
var
  Dir: String;
begin
  Result := False;
  ExistingUninstaller := '';
  if RegQueryStringValue(HKLM, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#MyAppId}_is1', 'InstallLocation', Dir) or
     RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#MyAppId}_is1', 'InstallLocation', Dir) then begin
    if Dir <> '' then begin
      if FileExists(AddBackslash(Dir) + '{#MyAppExeName}') or FileExists(AddBackslash(Dir) + 'PixelMacro.exe') then Result := True;
      if FileExists(AddBackslash(Dir) + 'unins000.exe') then ExistingUninstaller := AddBackslash(Dir) + 'unins000.exe';
    end;
  end;
  if not Result then begin
    Dir := ExpandConstant('{autopf}\{#MyAppName}');
    if FileExists(AddBackslash(Dir) + '{#MyAppExeName}') then begin
      Result := True;
      if (ExistingUninstaller = '') and FileExists(AddBackslash(Dir) + 'unins000.exe') then
        ExistingUninstaller := AddBackslash(Dir) + 'unins000.exe';
    end;
  end;
  // An old PixelMacro install (same app id, old folder) also counts.
  if not Result then begin
    Dir := ExpandConstant('{autopf}\PixelMacro');
    if FileExists(AddBackslash(Dir) + 'PixelMacro.exe') then begin
      Result := True;
      if (ExistingUninstaller = '') and FileExists(AddBackslash(Dir) + 'unins000.exe') then
        ExistingUninstaller := AddBackslash(Dir) + 'unins000.exe';
    end;
  end;
  // A licence in the user profile also counts: the user already has the app.
  if FileExists(ExpandConstant('{localappdata}\AuroraPrefire\license.dat')) then Result := True;
  if FileExists(ExpandConstant('{localappdata}\PixelMacro\license.dat')) then Result := True;
  if RegKeyExists(HKEY_CURRENT_USER, 'Software\AuroraPrefire\License') then Result := True;
  if RegKeyExists(HKEY_CURRENT_USER, 'Software\PixelMacro\License') then Result := True;
end;

function AlreadyChoiceParam(): String;
begin
  Result := Lowercase(ExpandConstant('{param:ALREADYCHOICE|}'));
end;

function WantRemove(): Boolean;
begin
  if AlreadyChoiceParam() = 'remove' then Result := True
  else if AlreadyChoiceParam() = 'update' then Result := False
  else if Assigned(AlreadyChoicePage) then Result := AlreadyChoicePage.SelectedValueIndex = 0
  else Result := False;
end;

procedure RunExistingUninstaller();
var
  ResultCode: Integer;
  Uninst: String;
begin
  Uninst := ExistingUninstaller;
  if (Uninst = '') and FileExists(ExpandConstant('{app}\unins000.exe')) then
    Uninst := ExpandConstant('{app}\unins000.exe');
  if Uninst <> '' then begin
    Log('ALREADY_REMOVE_RUN ' + Uninst);
    Exec(Uninst, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_SHOW, ewWaitUntilTerminated, ResultCode);
    Log('ALREADY_REMOVE_EXIT ' + IntToStr(ResultCode));
    if not WizardSilent then
      MsgBox('AuroraPrefire was removed from this PC.', mbInformation, MB_OK);
  end else begin
    Log('ALREADY_REMOVE_NO_UNINSTALLER');
    if not WizardSilent then
      MsgBox('No uninstaller was found. Remove AuroraPrefire from Apps and Features.', mbInformation, MB_OK);
  end;
end;

procedure InitializeWizard();
begin
  AlreadyDetected := DetectExistingInstall();
  if AlreadyDetected then Log('ALREADY_INSTALLED detected=1') else Log('ALREADY_INSTALLED detected=0');
  if not AlreadyDetected then Exit;
  AlreadyChoicePage := CreateInputOptionPage(wpWelcome,
    'You already have AuroraPrefire',
    'What do you want to do?',
    'AuroraPrefire is already installed on this PC, or a licence is already saved. Choose one option, then click Next.',
    True, False);
  AlreadyChoicePage.Add('Remove the app');
  AlreadyChoicePage.Add('Update to the newer version (keep my settings and licence)');
  AlreadyChoicePage.SelectedValueIndex := 1;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if Assigned(AlreadyChoicePage) and (PageID = AlreadyChoicePage.ID) and (not AlreadyDetected) then Result := True;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if AlreadyDetected and Assigned(AlreadyChoicePage) and (CurPageID = AlreadyChoicePage.ID) then begin
    if AlreadyChoicePage.SelectedValueIndex = 0 then begin
      Log('ALREADY_CHOICE remove');
      RunExistingUninstaller();
      WizardForm.Close;
      Result := False;
      Exit;
    end;
    Log('ALREADY_CHOICE update');
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssInstall) and AlreadyDetected then begin
    if AlreadyChoiceParam() = 'remove' then begin
      Log('ALREADY_CHOICE remove');
      RunExistingUninstaller();
      Abort;
    end else if AlreadyChoiceParam() = 'update' then begin
      Log('ALREADY_CHOICE update');
    end;
  end;
end;
