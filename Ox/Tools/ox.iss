; Ox and OxLite's Windows installer (0.11.0), built by Tools/make_windows_installer.sh on GitHub's Windows machines with
; Inno Setup. ONE installer for both plug-ins (as the Mac's, the owner's rule): both are ticked; the Select Components
; page lets the user untick one. Each goes into the standard VST3 folder (C:\Program Files\Common Files\VST3), where
; every VST3 host looks. Each bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): a host loads the
; one that matches it, so one installer covers Intel / AMD and Arm PCs.
; It also carries Microsoft's own Visual C++ runtime installer (vc_redist.x64.exe, signed by Microsoft, unchanged; the x64 package
; holds the Arm64 files too) and runs it, quietly, when the PC lacks a runtime at least as new: the plug-ins use that runtime
; (0.17.4, as DeepFuzz 0.10.3).
; Defines passed in: Version, OxDir, OxLiteDir (the merged bundles), LicenceFile, OutDir, GuideDir, Redist (the vc_redist.x64.exe
; file) and RedistVersion (its version, major.minor.build). ScanOnly=1 leaves out the guides and the runtime installer and names
; the file "... Setup (scan copy)": a small copy for virus scanners, never published.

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
#ifdef ScanOnly
OutputBaseFilename=Ox and OxLite {#Version} Setup (scan copy)
#else
OutputBaseFilename=Ox and OxLite {#Version} Setup
#endif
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
#ifndef ScanOnly
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\Ox - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Components: ox; Flags: ignoreversion
Source: "{#GuideDir}\OxLite - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Components: oxlite; Flags: ignoreversion
; (Microsoft's runtime installer: unpacked to a temporary folder only when it is needed, and deleted afterwards)
Source: "{#Redist}"; DestDir: "{tmp}"; DestName: "vc_redist.x64.exe"; Flags: deleteafterinstall; Check: RuntimeNeeded
#endif

[UninstallDelete]
Type: filesandordirs; Name: "{app}\Ox.vst3"
Type: filesandordirs; Name: "{app}\OxLite.vst3"

[Messages]
FinishedLabel=Setup has installed [name] as VST3 effect plug-ins in C:\Program Files\Common Files\VST3, where music apps look for them (the "NY Plug-ins" folder holds only the guides). Close your music app and open it again; Ox and OxLite are listed under NY. If they are not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan". If this PC needed it, Setup also installed Microsoft's Visual C++ runtime.

#ifndef ScanOnly
[Code]
// Microsoft's Visual C++ runtime: what the PC has (Microsoft's documented registry key, in either registry view), and running
// Microsoft's installer when it is older or missing. Setup's /FORCERUNTIME=1 runs it anyway (the CI test uses it).
const
  RedistVersion = '{#RedistVersion}';
  HelpAddress = 'https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist';
var
  RestartWanted: Boolean;

function Part(var S: String): Integer;
var
  P: Integer;
begin
  P := Pos('.', S);
  if P = 0 then begin
    Result := StrToIntDef(S, 0);
    S := '';
  end else begin
    Result := StrToIntDef(Copy(S, 1, P - 1), 0);
    S := Copy(S, P + 1, Length(S));
  end;
end;

function HasRuntime(Root: Integer; Arch: String): Boolean;
var
  Key, Want: String;
  Installed, Major, Minor, Bld: Cardinal;
  WMajor, WMinor, WBld: Integer;
begin
  Result := False;
  Key := 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\' + Arch;
  if not (RegQueryDWordValue(Root, Key, 'Installed', Installed) and (Installed = 1) and
          RegQueryDWordValue(Root, Key, 'Major', Major) and RegQueryDWordValue(Root, Key, 'Minor', Minor) and
          RegQueryDWordValue(Root, Key, 'Bld', Bld)) then
    exit;
  Want := RedistVersion;
  WMajor := Part(Want);
  WMinor := Part(Want);
  WBld := Part(Want);
  Result := (Major > WMajor) or ((Major = WMajor) and ((Minor > WMinor) or ((Minor = WMinor) and (Bld >= WBld))));
end;

function HasArch(Arch: String): Boolean;
begin
  Result := HasRuntime(HKLM32, Arch) or HasRuntime(HKLM64, Arch);
end;

function RuntimeNeeded: Boolean;
begin
  if ExpandConstant('{param:FORCERUNTIME|0}') = '1' then
    Result := True
  else if IsArm64 then
    Result := not (HasArch('x64') and HasArch('ARM64'))   // (x64 music apps load the x64 build, Arm ones the Arm64 build)
  else
    Result := not HasArch('x64');
  Log('Microsoft Visual C++ runtime ' + RedistVersion + ' or newer needed: ' + IntToStr(Ord(Result)));
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
  Redist: String;
begin
  if CurStep <> ssPostInstall then
    exit;
  Redist := ExpandConstant('{tmp}\vc_redist.x64.exe');
  if not FileExists(Redist) then
    exit;   // (not needed: the PC has it)
  WizardForm.StatusLabel.Caption := 'Installing Microsoft Visual C++ runtime...';
  if not Exec(Redist, '/install /quiet /norestart', '', SW_HIDE, ewWaitUntilTerminated, Code) then
    Code := -1;
  Log('Microsoft Visual C++ runtime installer exit code: ' + IntToStr(Code));
  case Code of
    0, 1638: ;                  // installed, or a newer one is there already
    3010: RestartWanted := True;   // installed; Windows wants a restart
  else
    SuppressibleMsgBox('Ox and OxLite are installed, but Microsoft''s Visual C++ runtime, which they need, could not be installed (code ' +
      IntToStr(Code) + '). Without it your music app may not list them.' + #13#10#13#10 +
      'Please install "Microsoft Visual C++ Redistributable (x64)" from Microsoft: ' + HelpAddress, mbError, MB_OK, IDOK);
  end;
end;

function NeedRestart: Boolean;
begin
  Result := RestartWanted;
end;
#endif
