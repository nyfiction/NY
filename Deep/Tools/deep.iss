; Deep's Windows installer, built by Tools/make_windows_installer.sh on GitHub's Windows machines with Inno Setup
; (modelled on Ox's). It installs Deep into the standard VST3 folder (C:\Program Files\Common Files\VST3), where every
; VST3 host looks. The bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): a host loads the one that
; matches it, so one installer covers Intel / AMD and Arm PCs.
; Defines passed in: Version, DeepDir (the merged bundle), LicenceFile, OutDir.

[Setup]
AppId={{BF833C6E-C2E5-4C94-B92D-82A0DA8E6222}
AppName=Deep
AppVersion={#Version}
AppVerName=Deep {#Version}
AppPublisher=NY
AppPublisherURL=https://github.com/nyfiction/deep-releases
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir={#OutDir}
OutputBaseFilename=Deep {#Version} Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
MinVersion=10.0
PrivilegesRequired=admin
LicenseFile={#LicenceFile}
UninstallDisplayName=Deep (VST3 plug-in)

[Files]
Source: "{#DeepDir}\*"; DestDir: "{app}\Deep.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\Deep - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Flags: ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Deep.vst3"

[Messages]
FinishedLabel=Setup has installed [name] as a VST3 effect plug-in in C:\Program Files\Common Files\VST3, where music apps look for it (the "NY Plug-ins" folder holds only the guide). Close your music app and open it again; Deep is listed under NY. If it is not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
