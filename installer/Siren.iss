; Siren Windows installer (Inno Setup 6).
; Built by CI: iscc /DAppVersion=1.2.0 /DBuildDir=..\build installer\Siren.iss
; Installs the VST3 and CLAP plug-ins (Siren, and from 1.1.0 its companion Siren Link)
; to the standard shared folders (every DAW scans them) and, optionally, the standalone
; app with a Start menu shortcut.

#ifndef AppVersion
  #define AppVersion "1.2.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\build"
#endif
#define Artefacts BuildDir + "\Siren_artefacts\Release"
#define LinkArtefacts BuildDir + "\SirenLinkPlugin_artefacts\Release"

[Setup]
AppId={{C736271A-B2F7-42DB-9240-5123823A2CD1}
AppName=LowKei Siren
AppVersion={#AppVersion}
AppVerName=LowKei Siren {#AppVersion}
AppPublisher=LowKei Audio
DefaultDirName={autopf}\LowKei\Siren
DefaultGroupName=LowKei Siren
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=Output
OutputBaseFilename=Siren-{#AppVersion}-Windows-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=LowKei Siren {#AppVersion}

[Types]
Name: "full"; Description: "VST3 and CLAP plug-ins and standalone app"
Name: "plugins"; Description: "Plug-ins only"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 plug-ins: Siren and Siren Link (Serato Studio, FL Studio, Ableton Live, Cubase, Studio One)"; Types: full plugins custom
Name: "clap"; Description: "CLAP plug-ins: Siren and Siren Link (Bitwig Studio, Reaper, FL Studio)"; Types: full plugins custom
Name: "standalone"; Description: "Standalone app with the vocal and beat players (no DAW needed)"; Types: full

; Remove the README that earlier versions installed; the User Guide replaces it
[InstallDelete]
Type: files; Name: "{app}\README.pdf"
Type: files; Name: "{app}\README.txt"
Type: files; Name: "{group}\Siren README.lnk"

[Files]
Source: "{#Artefacts}\VST3\Siren.vst3\*"; DestDir: "{commoncf64}\VST3\Siren.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Artefacts}\CLAP\Siren.clap"; DestDir: "{commoncf64}\CLAP"; Components: clap; Flags: ignoreversion
; Siren Link (1.1.0): goes on the beat's track and carries the beat to Siren (no sidechain routing).
Source: "{#LinkArtefacts}\VST3\Siren Link.vst3\*"; DestDir: "{commoncf64}\VST3\Siren Link.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#LinkArtefacts}\CLAP\Siren Link.clap"; DestDir: "{commoncf64}\CLAP"; Components: clap; Flags: ignoreversion
Source: "{#Artefacts}\Standalone\Siren.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "..\docs\Siren_User_Guide.pdf"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\docs\Siren_User_Guide.txt"; DestDir: "{app}"; Flags: ignoreversion isreadme

[Icons]
Name: "{group}\Siren"; Filename: "{app}\Siren.exe"; Components: standalone
Name: "{group}\Siren User Guide"; Filename: "{app}\Siren_User_Guide.pdf"
Name: "{group}\Uninstall Siren"; Filename: "{uninstallexe}"
