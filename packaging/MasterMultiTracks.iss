; MasterMultiTracks Windows 10/11 x64 Inno Setup Installer Script (MM-T33)
; Build with: iscc /DBuildDir=..\build-ninja\src\app packaging\MasterMultiTracks.iss
; Note (PLAN R-3): v1 is 100% offline — update wiring & code-signing cert are placeholders.

#ifndef BuildDir
  #define BuildDir "..\build-ninja\src\app"
#endif

[Setup]
AppId={{B9D7B2B1-7D4C-4B2E-9F53-8E7A2D6E1041}
AppName=MasterMultiTracks
AppVersion=1.2.2
AppPublisher=FreqThings
DefaultDirName={autopf}\MasterMultiTracks
DefaultGroupName=MasterMultiTracks
OutputDir=..\dist
OutputBaseFilename=MasterMultiTracks-1.2.2-win64-setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2/max
SolidCompression=yes
UninstallDisplayIcon={app}\MasterMultiTracks.exe
PrivilegesRequired=lowest

[Tasks]
Name: "desktopicon"; Description: "Create a &Desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "{#BuildDir}\mm-app.exe"; DestDir: "{app}"; DestName: "MasterMultiTracks.exe"; Flags: ignoreversion

[Icons]
Name: "{group}\MasterMultiTracks"; Filename: "{app}\MasterMultiTracks.exe"
Name: "{group}\Uninstall MasterMultiTracks"; Filename: "{uninstallexe}"
Name: "{autodesktop}\MasterMultiTracks"; Filename: "{app}\MasterMultiTracks.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\MasterMultiTracks.exe"; Description: "Launch MasterMultiTracks"; Flags: nowait postinstall skipifsilent
