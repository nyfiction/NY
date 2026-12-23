; DeepMorph's Windows installer, built by Tools/make_windows_installer.sh on GitHub's Windows machines with Inno Setup
; (modelled on Ox's). It installs DeepMorph into the standard VST3 folder (C:\Program Files\Common Files\VST3), where every
; VST3 host looks. The bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): a host loads the one that
; matches it, so one installer covers Intel / AMD and Arm PCs.
; It also carries Microsoft's own Visual C++ runtime installer (vc_redist.x64.exe, signed by Microsoft, unchanged; the x64 package holds
; the Arm64 files too) and runs it, quietly, when the PC lacks a runtime at least as new: the plug-in uses that runtime.
; Defines passed in: Version, BundleDir (the merged bundle), LicenceFile, OutDir, GuideDir, Redist (the vc_redist.x64.exe file) and
; RedistVersion (its version, major.minor.build). ScanOnly=1 leaves out the guide and the runtime installer and names the file
; "... Setup (scan copy)": a small copy for virus scanners, never published.

[Setup]
AppId={{E6175450-0AE2-4C27-A622-D45056DCBC54}
AppName=DeepMorph
AppVersion={#Version}
AppVerName=DeepMorph {#Version}
AppPublisher=NY
AppPublisherURL=https://github.com/nyfiction/deepmorph-releases
DefaultDirName={commoncf64}\VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir={#OutDir}
#ifdef ScanOnly
OutputBaseFilename=DeepMorph {#Version} Setup (scan copy)
#else
OutputBaseFilename=DeepMorph {#Version} Setup
#endif
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
MinVersion=10.0
PrivilegesRequired=admin
LicenseFile={#LicenceFile}
UninstallDisplayName=DeepMorph (VST3 plug-in)

[Files]
Source: "{#BundleDir}\*"; DestDir: "{app}\DeepMorph.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
#ifndef ScanOnly
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\DeepMorph - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Flags: ignoreversion
; (Microsoft's runtime installer: unpacked to a temporary folder only when it is needed, and deleted afterwards)
Source: "{#Redist}"; DestDir: "{tmp}"; DestName: "vc_redist.x64.exe"; Flags: deleteafterinstall; Check: RuntimeNeeded
#endif

[UninstallDelete]
Type: filesandordirs; Name: "{app}\DeepMorph.vst3"

[Messages]
FinishedLabel=Setup has installed [name] as a VST3 effect plug-in in C:\Program Files\Common Files\VST3, where music apps look for it (the "NY Plug-ins" folder holds only the guide). Close your music app and open it again; DeepMorph is listed under NY. If it is not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan". If this PC needed it, Setup also installed Microsoft's Visual C++ runtime.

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
    SuppressibleMsgBox('DeepMorph is installed, but Microsoft''s Visual C++ runtime, which it needs, could not be installed (code ' +
      IntToStr(Code) + '). Without it your music app may not list DeepMorph.' + #13#10#13#10 +
      'Please install "Microsoft Visual C++ Redistributable (x64)" from Microsoft: ' + HelpAddress, mbError, MB_OK, IDOK);
  end;
end;

function NeedRestart: Boolean;
begin
  Result := RestartWanted;
end;
#endif
