; Wuv's Windows installer (1.0.28), built by Tools/make_windows_installer.sh on GitHub's Windows machines with Inno Setup.
; One installer for both kinds of PC: it installs the Arm64 build on an Arm PC and the x64 build elsewhere.
; It also carries Microsoft's own Visual C++ runtime installer (vc_redist.x64.exe, signed by Microsoft, unchanged; the x64
; package holds the Arm64 files too) and runs it, quietly, when the PC lacks a runtime at least as new: Wuv uses that runtime.
; It runs before the last page, so before Setup offers to open Wuv.
; Defines passed in: Version, X64Dir, Arm64Dir, OutDir, GuideDir, LicenceFile (Microsoft's terms, then Wuv's licences),
; Redist (the vc_redist.x64.exe file) and RedistVersion (its version, major.minor.build). ScanOnly=1 leaves out the guide
; and the runtime installer and names the file "... Setup (scan copy)": a small copy for virus scanners, never published.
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
#ifdef ScanOnly
OutputBaseFilename=Wuv {#Version} Setup (scan copy)
#else
OutputBaseFilename=Wuv {#Version} Setup
#endif
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible or arm64
ArchitecturesInstallIn64BitMode=x64compatible or arm64
MinVersion=10.0
PrivilegesRequired=admin
SetupIconFile=..\Resources\AppIcon.ico
; (the page the user must accept: Microsoft's Redistributable terms first, then Wuv's libraries)
LicenseFile={#LicenceFile}

[Files]
Source: "{#Arm64Dir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs; Check: IsArm64
Source: "{#X64Dir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs; Check: not IsArm64
#ifndef ScanOnly
; (the guide: the "?" in the window looks for it there, Libs/GuideButton)
Source: "{#GuideDir}\Wuv - Getting Started.pdf"; DestDir: "{commonpf64}\NY Plug-ins"; Flags: ignoreversion
; (Microsoft's runtime installer: unpacked to a temporary folder only when it is needed, and deleted afterwards)
Source: "{#Redist}"; DestDir: "{tmp}"; DestName: "vc_redist.x64.exe"; Flags: deleteafterinstall; Check: RuntimeNeeded
#endif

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

[Messages]
FinishedLabel=Setup has finished installing [name] on your computer. The application may be launched by selecting the installed shortcuts. If this PC needed it, Setup also installed Microsoft's Visual C++ runtime.

#ifndef ScanOnly
[Code]
// Microsoft's Visual C++ runtime: what the PC has (Microsoft's documented registry key, in either registry view), and running
// Microsoft's installer when it is older or missing (at ssPostInstall: before the last page, where Setup offers to open Wuv).
// Setup's /FORCERUNTIME=1 runs it anyway (the CI test uses it).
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
    Result := not HasArch('ARM64')   // (an Arm PC gets the Arm64 build)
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
    0, 1638: ;                     // installed, or a newer one is there already
    3010: RestartWanted := True;   // installed; Windows wants a restart
  else
    SuppressibleMsgBox('Wuv is installed, but Microsoft''s Visual C++ runtime, which it needs, could not be installed (code ' +
      IntToStr(Code) + '). Without it Wuv may not start.' + #13#10#13#10 +
      'Please install "Microsoft Visual C++ Redistributable" from Microsoft: ' + HelpAddress, mbError, MB_OK, IDOK);
  end;
end;

function NeedRestart: Boolean;
begin
  Result := RestartWanted;
end;
#endif
