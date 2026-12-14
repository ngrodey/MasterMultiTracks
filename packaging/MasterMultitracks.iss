; MasterMultitracks Windows 10/11 x64 Inno Setup Installer Script (MM-T33)
; Build with: iscc /DBuildDir=..\build-ninja\src\app packaging\MasterMultitracks.iss
; Note (PLAN R-3): v1 is 100% offline — update wiring & code-signing cert are placeholders.

#ifndef BuildDir
  #define BuildDir "..\build-ninja\src\app"
#endif

[Setup]
AppId={{B9D7B2B1-7D4C-4B2E-9F53-8E7A2D6E1041}
AppName=MasterMultitracks
AppVersion=1.0.0
AppPublisher=MasterMultitracks
DefaultDirName={autopf}\MasterMultitracks
DefaultGroupName=MasterMultitracks
OutputDir=..\dist
OutputBaseFilename=MasterMultitracks-1.0.0-win64-setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2/max
SolidCompression=yes
UninstallDisplayIcon={app}\MasterMultitracks.exe
PrivilegesRequired=lowest

[Tasks]
Name: "desktopicon"; Description: "Create a &Desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "{#BuildDir}\mm-app.exe"; DestDir: "{app}"; DestName: "MasterMultitracks.exe"; Flags: ignoreversion

[Icons]
Name: "{group}\MasterMultitracks"; Filename: "{app}\MasterMultitracks.exe"
Name: "{group}\Uninstall MasterMultitracks"; Filename: "{uninstallexe}"
Name: "{autodesktop}\MasterMultitracks"; Filename: "{app}\MasterMultitracks.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\MasterMultitracks.exe"; Description: "Launch MasterMultitracks"; Flags: nowait postinstall skipifsilent
