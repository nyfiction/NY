; Chop's Windows installer (2.20.0), built by Tools/make_windows_installer.sh on GitHub's Windows machines with Inno
; Setup. It installs the VST3 plug-in bundle into the standard VST3 folder (C:\Program Files\Common Files\VST3), where
; every VST3 host looks, and the factory presets into C:\ProgramData\NY\Chop\Factory Presets (replaced whole, as the
; Mac installer does). The bundle holds both builds (Contents\x86_64-win and Contents\arm64-win): each host loads the
; one that matches it, so one installer covers Intel / AMD and Arm PCs.
; It also carries Microsoft's own Visual C++ runtime installer (2.21.6: vc_redist.x64.exe, signed by Microsoft, unchanged; the
; x64 package holds the Arm64 files too) and runs it, quietly, when the PC lacks a runtime at least as new: the plug-in uses it.
; Defines passed in: Version, BundleDir (the merged "Chop.vst3" folder), PresetsDir, LicenceFile, OutDir, GuideDir, Redist (the
; vc_redist.x64.exe file) and RedistVersion (its version, major.minor.build). ScanOnly=1 leaves out the guide, the factory
; presets and the runtime installer and names the file "... Setup (scan copy)": a small copy for virus scanners, never published.
#define AppName "Chop"

[Setup]
AppId={{792987AC-1889-47F8-82DA-8D0B031DDA35}
AppName={#AppName}
AppVersion={#Version}
AppVerName={#AppName} {#Version}
AppPublisher=NY
AppPublisherURL=https://github.com/nyfiction/chop-releases
DefaultDirName={commoncf64}\VST3\{#AppName}.vst3
DisableDirPage=yes
DisableProgramGroupPage=yes
CreateAppDir=yes
OutputDir={#OutDir}
#ifdef ScanOnly
OutputBaseFilename=Chop {#Version} Setup (scan copy)
#else
OutputBaseFilename=Chop {#Version} Setup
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
Type: filesandordirs; Name: "{commonappdata}\NY\Chop\Factory Presets"

[Files]
Source: "{#BundleDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#ifndef ScanOnly
Source: "{#PresetsDir}\*"; DestDir: "{commonappdata}\NY\Chop\Factory Presets"; Flags: ignoreversion recursesubdirs createallsubdirs
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\Chop - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Flags: ignoreversion
; (Microsoft's runtime installer: unpacked to a temporary folder only when it is needed, and deleted afterwards)
Source: "{#Redist}"; DestDir: "{tmp}"; DestName: "vc_redist.x64.exe"; Flags: deleteafterinstall; Check: RuntimeNeeded
#endif

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
Type: filesandordirs; Name: "{commonappdata}\NY\Chop\Factory Presets"

[Messages]
FinishedLabel=Setup has installed [name] as a VST3 instrument plug-in in C:\Program Files\Common Files\VST3, where music apps look for it (the "NY Plug-ins" folder holds only the guide). Close your music app and open it again, then load Chop on an instrument track; it is listed under NY. If it is not listed, rescan the plug-ins. In Ableton Live: Preferences > Plug-ins, turn on "Use VST3 Plug-in System Folders", then hold Alt and click "Rescan". If this PC needed it, Setup also installed Microsoft's Visual C++ runtime.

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
    SuppressibleMsgBox('Chop is installed, but Microsoft''s Visual C++ runtime, which it needs, could not be installed (code ' +
      IntToStr(Code) + '). Without it your music app may not list Chop.' + #13#10#13#10 +
      'Please install "Microsoft Visual C++ Redistributable (x64)" from Microsoft: ' + HelpAddress, mbError, MB_OK, IDOK);
  end;
end;

function NeedRestart: Boolean;
begin
  Result := RestartWanted;
end;
#endif
