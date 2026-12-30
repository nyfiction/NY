; Jung's Windows installer (1.3.0), built by Tools/make_windows_installer.sh on GitHub's Windows machines with Inno
; Setup. It installs the VST3 plug-in bundle into the standard VST3 folder (C:\Program Files\Common Files\VST3), where
; every VST3 host looks, and the factory sample library into C:\ProgramData\NY\Jung\Samples (for all users: where Jung
; looks for it on Windows). The bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): each host loads
; the one that matches it, so one installer covers Intel / AMD and Arm PCs.
; 1.7.3: it also carries Microsoft's own Visual C++ runtime installer (vc_redist.x64.exe, signed by Microsoft, unchanged; the
; x64 package holds the Arm64 files too) and runs it, quietly, when the PC lacks a runtime at least as new: the plug-in uses it
; (as DeepFuzz 0.10.3).
; 1.11.0: JungBass (Jung's bass alone) comes with it: a second bundle beside Jung's.
; Defines passed in: Version, BundleDir (the merged "Jung.vst3" folder), BassBundleDir (JungBass.vst3), SamplesDir (the factory library), GuideFile,
; LicenceFile, OutDir, Redist (the vc_redist.x64.exe file) and RedistVersion (its version, major.minor.build). ScanOnly=1
; leaves out the sounds, the guide and the runtime installer and names the file "... Setup (scan copy)": a small copy for
; virus scanners, never published.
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
#ifdef ScanOnly
OutputBaseFilename=Jung {#Version} Setup (scan copy)
#else
OutputBaseFilename=Jung {#Version} Setup
#endif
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
Source: "{#BassBundleDir}\*"; DestDir: "{commoncf64}\VST3\JungBass.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
#ifndef ScanOnly
Source: "{#SamplesDir}\*"; DestDir: "{commonappdata}\NY\Jung\Samples"; Flags: ignoreversion recursesubdirs createallsubdirs
; 1.7.1: the guide, where the window's "?" looks for it (Libs/GuideButton)
Source: "{#GuideFile}"; DestDir: "{commonpf64}\NY Plug-ins"; DestName: "Jung - Getting Started.pdf"; Flags: ignoreversion
; (Microsoft's runtime installer: unpacked to a temporary folder only when it is needed, and deleted afterwards)
Source: "{#Redist}"; DestDir: "{tmp}"; DestName: "vc_redist.x64.exe"; Flags: deleteafterinstall; Check: RuntimeNeeded
#endif

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
Type: filesandordirs; Name: "{commoncf64}\VST3\JungBass.vst3"
Type: filesandordirs; Name: "{commonappdata}\NY\Jung\Samples"

[Messages]
FinishedLabel=Setup has installed [name] as a VST3 instrument plug-in in C:\Program Files\Common Files\VST3, where music apps look for it, with its factory sounds (the "NY Plug-ins" folder holds only the guide). Close your music app and open it again; Jung and JungBass are listed with the instruments, under NY. If it is not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan". If this PC needed it, Setup also installed Microsoft's Visual C++ runtime.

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
    SuppressibleMsgBox('Jung is installed, but Microsoft''s Visual C++ runtime, which it needs, could not be installed (code ' +
      IntToStr(Code) + '). Without it your music app may not list Jung.' + #13#10#13#10 +
      'Please install "Microsoft Visual C++ Redistributable (x64)" from Microsoft: ' + HelpAddress, mbError, MB_OK, IDOK);
  end;
end;

function NeedRestart: Boolean;
begin
  Result := RestartWanted;
end;
#endif
