#ifndef AppVersion
  #define AppVersion "0.16.0"
#endif

[Setup]
AppId={{8D6D47A2-4C1B-4C7A-9B3E-2F1A9A7F1016}
AppName=TrackDrop
AppVersion={#AppVersion}
AppPublisher=TrackDrop
AppPublisherURL=https://github.com/gskumar-lab/track-drop
DefaultDirName={localappdata}\Programs\TrackDrop
DefaultGroupName=TrackDrop
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\
OutputBaseFilename=trackdrop-setup-x64
SetupIconFile=..\..\share\trackdrop.ico
UninstallDisplayIcon={app}\trackdrop.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\..\dist\trackdrop\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\TrackDrop"; Filename: "{app}\trackdrop.exe"
Name: "{group}\Uninstall TrackDrop"; Filename: "{uninstallexe}"
Name: "{autodesktop}\TrackDrop"; Filename: "{app}\trackdrop.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Classes\trackdrop"; ValueType: string; ValueName: ""; ValueData: "URL:TrackDrop Protocol"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\trackdrop"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""
Root: HKCU; Subkey: "Software\Classes\trackdrop\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\trackdrop.exe,0"
Root: HKCU; Subkey: "Software\Classes\trackdrop\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\trackdrop.exe"" ""%1"""

[Run]
Filename: "{app}\trackdrop.exe"; Description: "{cm:LaunchProgram,TrackDrop}"; Flags: nowait postinstall skipifsilent
