; Ox and OxLite's Windows installer (0.11.0), built by Tools/make_windows_installer.sh on GitHub's Windows machines with
; Inno Setup. ONE installer for both plug-ins (as the Mac's, the owner's rule): both are ticked; the Select Components
; page lets the user untick one. Each goes into the standard VST3 folder (C:\Program Files\Common Files\VST3), where
; every VST3 host looks. Each bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): a host loads the
; one that matches it, so one installer covers Intel / AMD and Arm PCs.
; Defines passed in: Version, OxDir, OxLiteDir (the merged bundles), LicenceFile, OutDir.

[Setup]
AppId={{7A2A655C-D466-4A58-85EE-3A96936231DE}
AppName=Ox and OxLite
AppVersion={#Version}
AppVerName=Ox and OxLite {#Version}
AppPublisher=NY
AppPublisherURL=https://github.com/nyfiction/ox-releases
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir={#OutDir}
OutputBaseFilename=Ox and OxLite {#Version} Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
MinVersion=10.0
PrivilegesRequired=admin
LicenseFile={#LicenceFile}
UninstallDisplayName=Ox and OxLite (VST3 plug-ins)

[Types]
Name: "both"; Description: "Ox and OxLite"
Name: "custom"; Description: "Choose"; Flags: iscustom

[Components]
Name: "ox"; Description: "Ox: the full channel strip"; Types: both custom
Name: "oxlite"; Description: "OxLite: Ox's sound behind three faders"; Types: both custom

[Files]
Source: "{#OxDir}\*"; DestDir: "{app}\Ox.vst3"; Components: ox; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#OxLiteDir}\*"; DestDir: "{app}\OxLite.vst3"; Components: oxlite; Flags: ignoreversion recursesubdirs createallsubdirs
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\Ox - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Components: ox; Flags: ignoreversion
Source: "{#GuideDir}\OxLite - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Components: oxlite; Flags: ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Ox.vst3"
Type: filesandordirs; Name: "{app}\OxLite.vst3"

[Messages]
FinishedLabel=Setup has installed [name] as VST3 effect plug-ins in C:\Program Files\Common Files\VST3, where music apps look for them (the "NY Plug-ins" folder holds only the guides). Close your music app and open it again; Ox and OxLite are listed under NY. If they are not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan".
