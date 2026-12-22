; Wuv's Windows installer (1.0.28), built by Tools/make_windows_installer.sh on GitHub's Windows machines with Inno Setup.
; One installer for both kinds of PC: it installs the Arm64 build on an Arm PC and the x64 build elsewhere.
; Defines passed in: Version, X64Dir, Arm64Dir, OutDir.
#define AppName "Wuv"

[Setup]
AppId={{6F1C2B9E-7A43-4C2D-9E57-1B8A3D0C5F21}
AppName={#AppName}
AppVersion={#Version}
AppVerName={#AppName} {#Version}
AppPublisher=NY
AppPublisherURL=https://github.com/nyfiction/wuv-releases
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\Wuv.exe
OutputDir={#OutDir}
OutputBaseFilename=Wuv {#Version} Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
MinVersion=10.0
PrivilegesRequired=admin
SetupIconFile=..\Resources\AppIcon.ico
LicenseFile=..\Resources\Licences.txt

[Files]
Source: "{#Arm64Dir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs; Check: IsArm64
Source: "{#X64Dir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs; Check: not IsArm64
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\Wuv - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\Wuv.exe"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\Wuv.exe"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Registry]
; "Open with" Wuv for audio files (Wuv isn't made the default: the user picks it)
Root: HKA; Subkey: "Software\Classes\Applications\Wuv.exe\shell\open\command"; ValueType: string; ValueData: """{app}\Wuv.exe"" ""%1"""; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\Wuv.exe\SupportedTypes"; ValueType: string; ValueName: ".wav"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\Wuv.exe\SupportedTypes"; ValueType: string; ValueName: ".aif"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\Wuv.exe\SupportedTypes"; ValueType: string; ValueName: ".aiff"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\Wuv.exe\SupportedTypes"; ValueType: string; ValueName: ".flac"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\Wuv.exe\SupportedTypes"; ValueType: string; ValueName: ".mp3"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\Wuv.exe\SupportedTypes"; ValueType: string; ValueName: ".m4a"; ValueData: ""

[Run]
Filename: "{app}\Wuv.exe"; Description: "Open Wuv"; Flags: nowait postinstall skipifsilent
