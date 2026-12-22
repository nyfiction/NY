; Mug Synth's Windows installer (1.4.8), built by Tools/make_windows_installer.sh on GitHub's Windows machines with
; Inno Setup. It installs the VST3 plug-in bundle into the standard VST3 folder (C:\Program Files\Common Files\VST3),
; where every VST3 host looks. The bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): each host
; loads the one that matches it, so one installer covers Intel / AMD and Arm PCs.
; Defines passed in: Version, BundleDir (the merged "Mug Synth.vst3" folder), LicenceFile, OutDir.
#define AppName "Mug Synth"

[Setup]
AppId={{3C7E5A1D-92B4-4F6E-8D13-6A0B2E9C47F5}
AppName={#AppName}
AppVersion={#Version}
AppVerName={#AppName} {#Version}
AppPublisher=NY
AppPublisherURL=https://github.com/nyfiction/mugsynth-releases
DefaultDirName={commoncf64}\VST3\{#AppName}.vst3
DisableDirPage=yes
DisableProgramGroupPage=yes
CreateAppDir=yes
OutputDir={#OutDir}
OutputBaseFilename=Mug Synth {#Version} Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
MinVersion=10.0
PrivilegesRequired=admin
LicenseFile={#LicenceFile}
UninstallDisplayName={#AppName} (VST3 plug-in)

[Files]
Source: "{#BundleDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\Mug Synth - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Flags: ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{app}"

[Messages]
FinishedLabel=Setup has installed [name] as a VST3 instrument plug-in in C:\Program Files\Common Files\VST3, where music apps look for it (the "NY Plug-ins" folder holds only the guide). Close your music app and open it again; Mug Synth is listed under NY: load it on an instrument (MIDI) track. If it is not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
