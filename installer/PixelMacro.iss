; PixelMacro v1.7.21 - real Windows installer (Inno Setup 6).
; Build from the repo root:  ISCC.exe installer\PixelMacro.iss
; Needs dist\PixelMacro.exe and dist\Runtime Broker.exe (made by release1720.ps1).
#define MyAppName "PixelMacro"
#define MyAppVersion "1.7.21"
#define MyAppPublisher "PixelMacro"
#define MyAppExeName "PixelMacro.exe"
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
OutputBaseFilename=PixelMacro-Setup-v{#MyAppVersion}
SetupIconFile=..\pixelmacro-changed\assets\app.ico
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
VersionInfoVersion=1.7.21.0
VersionInfoProductName={#MyAppName}
VersionInfoDescription={#MyAppName} Setup

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "..\dist\PixelMacro.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\dist\Runtime Broker.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autoprograms}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent runasoriginaluser
