; CheckIT installer (Inno Setup 6.7+, https://jrsoftware.org/isinfo.php)
;
; Build with installer\build.ps1, which compiles CheckIT and the Settings app first.
; What the installer does:
;   - installs CheckIT for all users into Program Files (admin rights: CheckIT reads hardware sensors)
;   - installs the Microsoft Visual C++ 2015-2022 x64 runtime when it is missing or older than the build needs
;     (bundled, unmodified vc_redist.x64.exe from https://aka.ms/vc14/vc_redist.x64.exe, signed by Microsoft)
;   - optionally installs the PawnIO driver (CPU/mainboard temperatures). It is NOT bundled: it is downloaded
;     from the official GitHub release and its SHA-256 is checked before it runs.
;   - the Settings app is self-contained (.NET 10 + Windows App SDK 1.8 inside), so no .NET install is needed
;   - registers CheckIT's own sign-in task (CheckIT.exe --set-autorun) and removes it on uninstall

#define AppName       "CheckIT"
#define AppVersion    "1.0.5"
#define AppLabel      AppVersion       ; shown and in the file name (a pre-release adds a suffix, e.g. "1.0.2-beta.1")
#define AppPublisher  "CheckIT"
#define AppExe        "CheckIT.exe"
#define MainWndClass  "CheckIT_prDCPu62EzpB9pxI"

; The build machine's MSVC toolset (14.44): the target PC needs this runtime version or newer
#define VCRedistMinMinor 44

; PawnIO, pinned: https://github.com/namazso/PawnIO.Setup/releases/tag/2.2.0
#define PawnIOVersion "2.2.0"
#define PawnIOUrl     "https://github.com/namazso/PawnIO.Setup/releases/download/2.2.0/PawnIO_setup.exe"
#define PawnIOSha256  "1f519a22e47187f70a1379a48ca604981c4fcf694f4e65b734aaa74a9fba3032"

#define Root     ".."
#define BinDir   Root + "\Bin\x64\Release"
#define SetDir   Root + "\Bin\settings-publish"
#define SrcDir   Root + "\TrafficMonitor"

[Setup]
AppId={{12BD0B29-5DB8-44B3-8926-F8121F59E606}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppLabel}
AppPublisher={#AppPublisher}
AppCopyright=© 2026 {#AppPublisher}
VersionInfoVersion={#AppVersion}.0
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
; Native x64 Windows only: the PawnIO driver and the sensor libraries are x64 builds
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
; Windows 10 2004 or newer (the Settings app's minimum)
MinVersion=10.0.19041
LicenseFile={#Root}\LICENSE
SetupIconFile={#SrcDir}\res\CheckIT.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
WizardStyle=modern dynamic
Compression=lzma2/ultra64
SolidCompression=yes
LZMAUseSeparateProcess=yes
OutputDir=output
OutputBaseFilename=CheckIT-{#AppLabel}-Setup-x64
; CheckIT is closed gracefully in [Code]; a forced close loses unsaved history
CloseApplications=no
RestartIfNeededByRun=no
SetupLogging=yes
#ifdef SIGN
; Code signing: build.ps1 passes /DSIGN and /Ssigntool=... (see installer\README.md)
SignTool=signtool $f
SignedUninstaller=yes
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autorun";     Description: "Start {#AppName} when I sign in"
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "pawnio";      Description: "Install the PawnIO driver for CPU and mainboard temperatures (downloads {#PawnIOVersion} from github.com/namazso, signed by namazso.eu)"; Check: not PawnIOInstalled

[Files]
; CheckIT engine and its sensor libraries (LibreHardwareMonitor 0.9.6 and dependencies, unmodified nuget.org builds)
Source: "{#BinDir}\{#AppExe}";                     DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\OpenHardwareMonitorApi.dll";    DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\LibreHardwareMonitorLib.dll";   DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\BlackSharp.Core.dll";           DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\DiskInfoToolkit.dll";           DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\HidSharp.dll";                  DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\RAMSPDToolkit-NDD.dll";         DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\System.Buffers.dll";            DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\System.Memory.dll";             DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\System.Numerics.Vectors.dll";   DestDir: "{app}"; Flags: ignoreversion
Source: "{#BinDir}\System.Runtime.CompilerServices.Unsafe.dll"; DestDir: "{app}"; Flags: ignoreversion
; Settings app (self-contained)
Source: "{#SetDir}\*"; DestDir: "{app}\Settings"; Flags: ignoreversion recursesubdirs createallsubdirs
; Languages and skins
Source: "{#SrcDir}\language\*"; DestDir: "{app}\language"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SrcDir}\skins\*";    DestDir: "{app}\skins";    Flags: ignoreversion recursesubdirs createallsubdirs
; Documents
Source: "{#Root}\docs\USER_GUIDE.md";         DestDir: "{app}\docs"; Flags: ignoreversion
Source: "{#Root}\docs\SETTINGS_REFERENCE.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "{#Root}\docs\images\*";              DestDir: "{app}\docs\images"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Root}\docs\guide\*";               DestDir: "{app}\docs\guide"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Root}\LICENSE";                    DestDir: "{app}"; Flags: ignoreversion
Source: "{#Root}\LICENSE_CN";                 DestDir: "{app}"; Flags: ignoreversion
Source: "{#Root}\CHANGELOG.md";               DestDir: "{app}"; Flags: ignoreversion
Source: "THIRD-PARTY-NOTICES.txt";            DestDir: "{app}"; Flags: ignoreversion
Source: "{#Root}\third_party\lhm-0.9.6\licenses\HidSharp-LICENSE.txt"; DestDir: "{app}\licenses"; Flags: ignoreversion
; Microsoft Visual C++ runtime installer: extracted to {tmp} and run only when needed (see PrepareToInstall)
Source: "redist\vc_redist.x64.exe"; Flags: dontcopy

[InstallDelete]
; Settings app files of 1.0.0 that later builds no longer ship; left behind, they override CheckIT.Settings.pri and
; the Settings app crashes on open (CoreMessagingXP / Microsoft.UI.Xaml, seen upgrading 1.0.0 -> 1.0.3)
Type: files; Name: "{app}\Settings\resources.pri"
Type: files; Name: "{app}\Settings\*.xbf"
Type: files; Name: "{app}\Settings\Pages\*.xbf"
Type: files; Name: "{app}\Settings\Styles\*.xbf"
Type: files; Name: "{app}\Settings\Controls\*.xbf"
Type: files; Name: "{app}\Settings\runtimes\win-x64\native\WebView2Loader.dll"

[INI]
; Program Files is read-only for normal processes: settings and history always go to %APPDATA%\CheckIT
Filename: "{app}\global_cfg.ini"; Section: "config"; Key: "portable_mode"; String: "false"

[Icons]
Name: "{autoprograms}\{#AppName}";  Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}";   Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
; CheckIT's own sign-in task (Task Scheduler, highest privileges, for the user running Setup)
Filename: "{app}\{#AppExe}"; Parameters: "--set-autorun"; StatusMsg: "Registering the sign-in task..."; Flags: runhidden waituntilterminated runascurrentuser; Tasks: autorun
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: postinstall nowait skipifsilent runascurrentuser

[UninstallRun]
Filename: "{app}\{#AppExe}"; Parameters: "--remove-autorun"; Flags: runhidden waituntilterminated; RunOnceId: "RemoveAutorun"

[UninstallDelete]
Type: files;          Name: "{app}\global_cfg.ini"
Type: filesandordirs; Name: "{app}\Settings"

[Code]
const
  WM_CLOSE = $0010;

var
  DownloadPage: TDownloadWizardPage;
  PawnIODownloaded: Boolean;

function PawnIOInstalled: Boolean;
begin
  Result := RegKeyExists(HKLM, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\PawnIO');
end;

{ Microsoft documents this key for detecting the VC++ 2015-2022 runtime:
  https://learn.microsoft.com/cpp/windows/redistributing-visual-cpp-files }
function VCRedistNeeded: Boolean;
var
  Installed, Major, Minor: Cardinal;
  Key: String;
begin
  Key := 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64';
  Result := True;
  if RegQueryDWordValue(HKLM64, Key, 'Installed', Installed) and (Installed = 1) and
     RegQueryDWordValue(HKLM64, Key, 'Major', Major) and RegQueryDWordValue(HKLM64, Key, 'Minor', Minor) then
    Result := (Major < 14) or ((Major = 14) and (Minor < {#VCRedistMinMinor}));
end;

{ Ask a running CheckIT to close the normal way (it saves its history on exit) and wait for it }
function CloseCheckIT: Boolean;
var
  Wnd: HWND;
  I: Integer;
begin
  Result := True;
  Wnd := FindWindowByClassName('{#MainWndClass}');
  if Wnd = 0 then
    Exit;
  Log('Closing the running CheckIT');
  PostMessage(Wnd, WM_CLOSE, 0, 0);
  for I := 1 to 75 do
  begin
    Sleep(200);
    if FindWindowByClassName('{#MainWndClass}') = 0 then
    begin
      Sleep(500);   { let the process finish writing and exit }
      Exit;
    end;
  end;
  Result := False;
end;

procedure InitializeWizard;
begin
  DownloadPage := CreateDownloadPage(SetupMessage(msgWizardPreparing), SetupMessage(msgPreparingDesc), nil);
  DownloadPage.ShowBaseNameInsteadOfUrl := True;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  PawnIODownloaded := False;
  if (CurPageID = wpReady) and WizardIsTaskSelected('pawnio') then
  begin
    DownloadPage.Clear;
    { The SHA-256 is checked by Inno Setup; a file that does not match is rejected }
    DownloadPage.Add('{#PawnIOUrl}', 'PawnIO_setup.exe', '{#PawnIOSha256}');
    DownloadPage.Show;
    try
      try
        DownloadPage.Download;
        PawnIODownloaded := True;
      except
        if not DownloadPage.AbortedByUser then
          SuppressibleMsgBox('PawnIO could not be downloaded (' + GetExceptionMessage + ').' + #13#10#13#10 +
            'CheckIT will be installed without it. Temperatures from the CPU and mainboard stay empty until ' +
            'PawnIO is installed from https://pawnio.eu.', mbInformation, MB_OK, IDOK);
      end;
    finally
      DownloadPage.Hide;
    end;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Code: Integer;
begin
  Result := '';

  if not CloseCheckIT then
  begin
    Result := 'CheckIT is still running. Close it from its tray icon menu (Exit) and run Setup again.';
    Exit;
  end;

  if VCRedistNeeded then
  begin
    WizardForm.PreparingLabel.Caption := 'Installing the Microsoft Visual C++ runtime...';
    ExtractTemporaryFile('vc_redist.x64.exe');
    if not Exec(ExpandConstant('{tmp}\vc_redist.x64.exe'), '/install /quiet /norestart', '', SW_HIDE,
                ewWaitUntilTerminated, Code) then
      Code := -1;
    Log(Format('vc_redist.x64.exe exit code %d', [Code]));
    { 0 = done, 1638 = a newer version is already installed, 3010 = done, restart needed }
    if Code = 3010 then
      NeedsRestart := True
    else if (Code <> 0) and (Code <> 1638) then
    begin
      Result := Format('The Microsoft Visual C++ runtime could not be installed (error %d). ' +
        'Install it from https://aka.ms/vc14/vc_redist.x64.exe and run Setup again.', [Code]);
      Exit;
    end;
  end;

  if PawnIODownloaded then
  begin
    WizardForm.PreparingLabel.Caption := 'Installing the PawnIO driver...';
    if not Exec(ExpandConstant('{tmp}\PawnIO_setup.exe'), '-install -silent', '', SW_HIDE,
                ewWaitUntilTerminated, Code) then
      Code := -1;
    Log(Format('PawnIO_setup.exe exit code %d', [Code]));
    if Code = 3010 then
      NeedsRestart := True
    else if Code <> 0 then
      SuppressibleMsgBox(Format('The PawnIO driver could not be installed (error %d). CheckIT will work ' +
        'without CPU and mainboard temperatures. You can install PawnIO later from https://pawnio.eu.', [Code]),
        mbInformation, MB_OK, IDOK);
  end;
end;

function InitializeUninstall: Boolean;
begin
  Result := CloseCheckIT;
  if not Result then
    MsgBox('CheckIT is still running. Close it from its tray icon menu (Exit) and try again.', mbError, MB_OK);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: String;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    DataDir := ExpandConstant('{userappdata}\CheckIT');
    if DirExists(DataDir) and not UninstallSilent then
      if MsgBox('Also delete your CheckIT settings and traffic history?' + #13#10#13#10 + DataDir,
                mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
        DelTree(DataDir, True, True, True);
  end;
end;
