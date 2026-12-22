; Jung's Windows installer (1.3.0), built by Tools/make_windows_installer.sh on GitHub's Windows machines with Inno
; Setup. It installs the VST3 plug-in bundle into the standard VST3 folder (C:\Program Files\Common Files\VST3), where
; every VST3 host looks, and the factory sample library into C:\ProgramData\NY\Jung\Samples (for all users: where Jung
; looks for it on Windows). The bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): each host loads
; the one that matches it, so one installer covers Intel / AMD and Arm PCs.
; Defines passed in: Version, BundleDir (the merged "Jung.vst3" folder), SamplesDir (the factory library),
; LicenceFile, OutDir.
#define AppName "Jung"

[Setup]
AppId={{BC3ABD58-6950-46AC-8732-CBED03DE74EC}
AppName={#AppName}
AppVersion={#Version}
AppVerName={#AppName} {#Version}
AppPublisher=NY
AppPublisherURL=https://github.com/nyfiction/jung-releases
DefaultDirName={commoncf64}\VST3\{#AppName}.vst3
DisableDirPage=yes
DisableProgramGroupPage=yes
CreateAppDir=yes
OutputDir={#OutDir}
OutputBaseFilename=Jung {#Version} Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
MinVersion=10.0
PrivilegesRequired=admin
LicenseFile={#LicenceFile}
UninstallDisplayName={#AppName} (VST3 plug-in)

[InstallDelete]
; a new version's library replaces the old one whole (samples renamed or removed don't linger)
Type: filesandordirs; Name: "{commonappdata}\NY\Jung\Samples"

[Files]
Source: "{#BundleDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SamplesDir}\*"; DestDir: "{commonappdata}\NY\Jung\Samples"; Flags: ignoreversion recursesubdirs createallsubdirs
; 1.7.1: the guide, where the window's "?" looks for it (Libs/GuideButton)
Source: "{#GuideFile}"; DestDir: "{commonpf64}\NY Plug-ins"; DestName: "Jung - Getting Started.pdf"; Flags: ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
Type: filesandordirs; Name: "{commonappdata}\NY\Jung\Samples"

[Messages]
FinishedLabel=Setup has installed [name] as a VST3 instrument plug-in in C:\Program Files\Common Files\VST3, where music apps look for it, with its factory sounds (the "NY Plug-ins" folder holds only the guide). Close your music app and open it again; Jung is listed with the instruments, under NY. If it is not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
