; ArSonMix x64 per-user Inno Setup: safe in-place upgrade + single launch.
; Exact independently verified FAT app; no new DSP or GUI.
#ifndef SourceRoot
  #error "Supply /DSourceRoot with SHA-verified staging directory"
#endif
#ifndef OutputRoot
  #error "Supply /DOutputRoot with destination directory"
#endif
#ifndef SourceAppVersion
  #error "Supply /DSourceAppVersion from the authoritative CMake project version"
#endif
#ifndef VBCableSha256
  #error "Supply the verified standard VB-CABLE archive hash"
#endif
[Setup]
AppId=ArSonMix.LiveStudio
AppName=ArSonMix
AppVersion={#SourceAppVersion}
AppVerName=ArSonMix {#SourceAppVersion} Preview
AppPublisher=ArSonMix
AppPublisherURL=https://masarray.github.io/arsonmix/
DefaultDirName={localappdata}\Programs\ArSonMix
PrivilegesRequired=lowest
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; No product-specific Windows build floor; installer compiler and payload determine executable compatibility.
WizardStyle=modern
OutputDir={#OutputRoot}
#ifdef NativeSvgInstallerPreview
OutputBaseFilename=ArSonMix-NativeSVG-Windows-x64-Setup-Preview
#else
OutputBaseFilename=ArSonMix-Windows-x64-Setup-Preview
#endif
SetupIconFile={#SourceRoot}\arsonmix-app.ico
UninstallDisplayIcon={app}\ArSonMix.exe
#ifdef BundledBrowserRuntime
; Compress the large, qualified CEF tree once. The public updater's existing
; 200 MiB limit must stay compatible with already installed versions.
Compression=lzma2/ultra64
LZMANumBlockThreads=1
#else
Compression=lzma2
#endif
SolidCompression=yes
UsePreviousAppDir=yes
DisableWelcomePage=yes
DisableDirPage=yes
DisableReadyPage=yes
DisableFinishedPage=no
SetupMutex=ArSonMix.PerUserInstaller.SingleInstance
; Our pre-install shutdown owns the lifecycle for BOTH new and legacy
; releases. Do not let Windows Restart Manager issue a second shutdown or
; force a hung mixer after our preflight. Only a user-confirmed exact
; installed-process close is allowed when normal shutdown times out.
CloseApplications=no
RestartApplications=no
; The vendor can queue driver files for the next boot. Setup still opens ArSonMix.
RestartIfNeededByRun=no
; Clean only explicitly retired installer-owned paths (documents and links).
; No wildcards, recursion, Studio data, shows, presets or third-party dirs.
; Per-user Start Menu only; do not touch other accounts, pinned links or Desktop.
; Inno processes [InstallDelete] before [Files], including in-place upgrades.
[InstallDelete]
#ifdef StandardCefProduct
; Retire exactly the obsolete installer-owned optional filter data on standard-edition upgrade.
Type: files; Name: "{app}\BrowserRuntime\AD-FILTER-NOTICES.txt"
Type: files; Name: "{app}\BrowserRuntime\AD-FILTER-SOURCES.zip"
#endif
Type: files; Name: "{app}\LICENSE"
Type: files; Name: "{app}\LICENSE-NOTICE.txt"
Type: files; Name: "{app}\LICENSE-SIGNALSMITH-STRETCH.txt"
Type: files; Name: "{app}\LICENSE-SIGNALSMITH-LINEAR.txt"
Type: files; Name: "{app}\OFL-LICENSE-Inter.txt"
Type: files; Name: "{app}\THIRD_PARTY_8D_SONKU_HRTF.md"
Type: files; Name: "{app}\README.md"
; Retire only the three installer-owned files from the pinned ArSonEQ bundle.
; No directory recursion or deletion of user/external VST3s.
Type: files; Name: "{app}\FactoryFX\ArSonEQ\ArSonEQ.vst3\Contents\x86_64-win\ArSonEQ.vst3"
Type: files; Name: "{app}\FactoryFX\ArSonEQ\ArSonEQ.vst3\Contents\Resources\moduleinfo.json"
Type: files; Name: "{app}\FactoryFX\licenses\arson-eq.txt"
; Retire the old flat Start Menu entries on clean install, update and repair.
Type: files; Name: "{autoprograms}\Start ArSonMix with Recovery Profile.lnk"
Type: files; Name: "{autoprograms}\Archive ArSonMix Mixer Session.lnk"
Type: files; Name: "{autoprograms}\Repair ArSonMix.lnk"
Type: files; Name: "{autoprograms}\Diagnose ArSonMix Startup.lnk"
Type: files; Name: "{autoprograms}\Install optional VB-CABLE (Administrator approval required).lnk"
[Files]
#ifdef BundledBrowserRuntime
; Release builds may include only a manifest-verified CEF tree, no runtime download from Setup.
Source: "{#SourceRoot}\BrowserRuntime\*"; DestDir: "{app}\BrowserRuntime"; Flags: ignoreversion recursesubdirs createallsubdirs
#endif
#ifdef NativeSvgInstallerPreview
Source: "{#SourceRoot}\AntiVals-LICENSE.txt"; DestDir: "{app}\ThirdParty\NativeSVGSource"; Flags: ignoreversion
Source: "{#SourceRoot}\AntiVals-SOURCE-NOTICE.txt"; DestDir: "{app}\ThirdParty\NativeSVGSource"; Flags: ignoreversion
#endif
#ifdef M9PublicBeta
; Exact-source delivery is scoped to this public Beta, not the installed root.
Source: "{#SourceRoot}\CORRESPONDING_SOURCE.json"; DestDir: "{app}\ThirdParty\M9Source"; Flags: ignoreversion
Source: "{#SourceRoot}\AntiVals-LICENSE.txt"; DestDir: "{app}\ThirdParty\M9Source"; Flags: ignoreversion
#endif
; The vendor standard cable ZIP is kept AS IS, with mandatory attribution.
; Do not redistribute extra A+B / C+D driver packages.
Source: "{#SourceRoot}\VBCABLE_Driver_Pack45.zip"; DestDir: "{app}\ThirdParty\VB-Audio"; Flags: ignoreversion
Source: "{#SourceRoot}\VB-CABLE-NOTICE.txt"; DestDir: "{app}\ThirdParty\VB-Audio"; Flags: ignoreversion
Source: "ArSonMixVBCableInstall.ps1"; DestDir: "{app}\ThirdParty\VB-Audio"; Flags: ignoreversion
; Microsoft-signed WebView2 Evergreen prerequisite, no bundled old runtime.
#ifndef NativeSvgInstallerPreview
Source: "ArSonMixWebView2Prerequisite.ps1"; DestDir: "{app}"; Flags: ignoreversion
#endif
; The shutdown helper is EMBEDDED TEMPORARILY in Setup, never installed.
; It handles installed legacy builds that do not implement the new event.
Source: "ArSonMixUpdateShutdown.ps1"; Flags: dontcopy
; The updater runs outside JUCE, never in the realtime audio callback.
Source: "ArSonMixAutoUpdate.ps1"; DestDir: "{app}"; Flags: ignoreversion
; First-party updater uses the pinned, independently staged upstream verifier.
Source: "{#SourceRoot}\UpdateVerifier\gh.exe"; DestDir: "{app}\UpdateVerifier"; Flags: ignoreversion
Source: "{#SourceRoot}\UpdateVerifier\verifier.json"; DestDir: "{app}\UpdateVerifier"; Flags: ignoreversion
Source: "{#SourceRoot}\UpdateVerifier\LICENSE.txt"; DestDir: "{app}\UpdateVerifier"; Flags: ignoreversion
Source: "{#SourceRoot}\UpdateVerifier\THIRD-PARTY-LICENSES.txt"; DestDir: "{app}\UpdateVerifier"; Flags: ignoreversion
Source: "ArSonMixStartupDiagnostics.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceRoot}\verified-gui.exe"; DestDir: "{app}"; DestName: "ArSonMix.exe"; Flags: ignoreversion
Source: "{#SourceRoot}\BUILD_PROVENANCE.json"; DestDir: "{app}"; Flags: ignoreversion
; The complete original and vendor legal documents are embedded both in
; ArSonMix.exe (offline About & Licenses) and inside this Setup payload.
; dontcopy = not installed into {app}; no clickthrough wizard or file litter.
Source: "..\LICENSE"; Flags: dontcopy
Source: "..\LICENSE-NOTICE.txt"; Flags: dontcopy
Source: "..\docs\THIRD_PARTY_8D_SONKU_HRTF.md"; Flags: dontcopy
Source: "..\third_party\signalsmith\LICENSE-STRETCH.txt"; Flags: dontcopy
Source: "..\third_party\signalsmith\LICENSE-LINEAR.txt"; Flags: dontcopy
Source: "..\web\assets\fonts\OFL-LICENSE-Inter.txt"; Flags: dontcopy
; VB-CABLE vendor notice is already inside the vendor [Files] payload.
Source: "{#SourceRoot}\FactoryFX\*"; DestDir: "{app}\FactoryFX"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceRoot}\SoundPad Starter\*"; DestDir: "{app}\SoundPad Starter"; Flags: ignoreversion skipifsourcedoesntexist
[INI]
; A fresh generation for every successful install/update, including reinstall
; of the same binary. Separate from Studio and Browser preferences.
Filename: "{app}\browser-welcome.ini"; Section: "Setup"; Key: "Generation"; String: "{code:BrowserWelcomeGeneration}"; Flags: uninsdeleteentry uninsdeletesectionifempty
[Icons]
Name: "{autoprograms}\ArSonMix"; Filename: "{app}\ArSonMix.exe"; WorkingDir: "{app}"
; Keep a single normal launcher; group non-destructive support actions separately.
; Emergency session archive and alternate browser profile remain support-only CLI.
; User-facing fallback when the main EXE cannot even open. The helper
; authenticates the published current release and repairs in place.
Name: "{autoprograms}\ArSonMix Support\Repair ArSonMix"; Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File ""{app}\ArSonMixAutoUpdate.ps1"" -RecoveryMode"; WorkingDir: "{app}"
Name: "{autoprograms}\ArSonMix Support\Diagnose ArSonMix Startup"; Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File ""{app}\ArSonMixStartupDiagnostics.ps1"" -ShowReport"; WorkingDir: "{app}"
; VB-CABLE is optional. Its signed vendor setup requires an Administrator
; approval and an explicit Install Driver click. Offer a discoverable action
; instead of blocking installation or launching driver UI without consent.
Name: "{autoprograms}\ArSonMix Support\Install optional VB-CABLE (Administrator approval required)"; Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoLogo -NoProfile -ExecutionPolicy Bypass -File ""{app}\ThirdParty\VB-Audio\ArSonMixVBCableInstall.ps1"" -Archive ""{app}\ThirdParty\VB-Audio\VBCABLE_Driver_Pack45.zip"" -ExpectedSha256 ""{#VBCableSha256}"""; WorkingDir: "{app}"
; Do not create a second copy of an already running mixer. Upgrade
; preflight closes the prior verified app before [Files]; [Run] launches exactly
; one new executable only after a successful interactive install/update.
; Silent enterprise/FAT installs deliberately do not launch desktop audio.
[Run]
; WebView2 is a real GUI prerequisite. Check/install only when missing;
; silent/enterprise/auto-update installs never fetch or alter OS components.
#ifndef NativeSvgInstallerPreview
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoLogo -NoProfile -ExecutionPolicy Bypass -File ""{app}\ArSonMixWebView2Prerequisite.ps1"""; WorkingDir: "{app}"; StatusMsg: "Checking Microsoft WebView2 for ArSonMix..."; Flags: runasoriginaluser skipifsilent waituntilterminated runhidden
#endif
; The helper checks Windows for existing or pending VB-CABLE first, then
; opens only the pinned vendor installer when genuinely missing. Windows
; retains UAC and the vendor UI; neither delays the main app installation.
Filename: "{sys}\WindowsPowerShell\v1.0\powershell.exe"; Parameters: "-NoLogo -NoProfile -ExecutionPolicy Bypass -File ""{app}\ThirdParty\VB-Audio\ArSonMixVBCableInstall.ps1"" -Archive ""{app}\ThirdParty\VB-Audio\VBCABLE_Driver_Pack45.zip"" -ExpectedSha256 ""{#VBCableSha256}"""; WorkingDir: "{app}"; StatusMsg: "Checking VB-CABLE..."; Flags: skipifsilent nowait runasoriginaluser runhidden; Check: IsInteractiveUserSetup
; Start once without a Finish-page checkbox. The updater owns its own restart.
Filename: "{app}\ArSonMix.exe"; WorkingDir: "{app}"; Flags: nowait runasoriginaluser skipifsilent; Check: IsInteractiveUserSetup

; Never delete private Studio data on install/update/uninstall; never install
; portable_mode.txt or silently ARM an audio output.

; Upgrade preflight operates BEFORE [Files]: save+close native apps, support
; legacy versions with no shutdown handshake, verify the EXE is replaceable.
; Never force silently, skip an occupied file, or erase Studio.
[Code]
function BrowserSetupTicks(): LongWord;
  external 'GetTickCount@kernel32.dll stdcall';

function BrowserWelcomeGeneration(Param: String): String;
begin
  Result := GetDateTimeString('yyyymmddhhnnss', #0, #0) + '-' + IntToStr(BrowserSetupTicks());
end;

function CloseWinHandle(EventHandle: THandle): Boolean;
  external 'CloseHandle@kernel32.dll stdcall';
function OpenExclusiveFile(Path: string; DesiredAccess, ShareMode: LongWord;
  SecurityAttributes: LongWord; CreationDisposition, Flags: LongWord;
  Template: THandle): THandle;
  external 'CreateFileW@kernel32.dll stdcall';

function InstalledExeOpenError(Path: string): Integer;
var
  H: THandle;
begin
  H := OpenExclusiveFile(Path, $C0000000, 0, 0, 3, $80, 0);
  if H = THandle(-1) then
  begin
    Result := DLLGetLastError;
    if Result = 0 then
      Result := -1;
  end
  else
  begin
    Result := 0;
    CloseWinHandle(H);
  end;
end;

function InstalledExeReplaceable(Path: string): Boolean;
begin
  if not FileExists(Path) then
    Result := True
  else
    Result := InstalledExeOpenError(Path) = 0;
end;

function WaitForInstalledExe(Path: string): Integer;
var
  Attempt: Integer;
begin
  { Allow brief filesystem locks to clear before changing any files. }
  for Attempt := 0 to 32 do
  begin
    Result := InstalledExeOpenError(Path);
    if (Result <> 5) and (Result <> 32) and (Result <> 33) and
       (Result <> 1224) then
      Exit;
    if Attempt = 0 then
      Log('Waiting for ArSonMix.exe to be replaceable, Windows error ' + IntToStr(Result));
    if Attempt < 32 then
      Sleep(125);
  end;
end;

{ An automatic update must never close a new live-mixing session.
  Manual/interactive setup retains the existing graceful-close workflow. }
function IsArSonMixAutoUpdate: Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), '/ARSONMIXAUTOUPDATE') = 0 then
    begin
      Result := True;
      Exit;
    end;
end;

function IsArSonMixRecovery: Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 1 to ParamCount do
    if CompareText(ParamStr(I), '/ARSONMIXRECOVERY') = 0 then
    begin
      Result := True;
      Exit;
    end;
end;

function IsInteractiveUserSetup: Boolean;
begin
  Result := not WizardSilent and not IsArSonMixAutoUpdate and not IsArSonMixRecovery;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Target, HelperPath, PowerShellExe, Params: string;
  ExitCode, WinError: Integer;
begin
  Result := '';
  Target := ExpandConstant('{app}\ArSonMix.exe');
  if IsArSonMixAutoUpdate then
  begin
    { Never send InstallShutdown, CloseMainWindow or WM_CLOSE in auto mode.
      Exact-path ProbeOnly + locked-PE preflight is strictly fail-closed. }
    if not FileExists(Target) and not IsArSonMixRecovery then
    begin
      Result := 'Automatic update requires an existing ArSonMix installation.';
      Exit;
    end;
    { The recovery flag is allowed only with automatic (no-close) mode.
      An absent EXE is permitted, but the same exact-image running-process
      probe and exclusive-image checks are still mandatory. }
    if CheckForMutexes('Local\ArSonMix.MixerRunning.v1') then
    begin
      Result := 'ArSonMix is running; automatic update deferred to a later normal exit.';
      Exit;
    end;
    ExtractTemporaryFile('ArSonMixUpdateShutdown.ps1');
    HelperPath := ExpandConstant('{tmp}\ArSonMixUpdateShutdown.ps1');
    PowerShellExe := ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe');
    Params := '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File ' +
      AddQuotes(HelperPath) + ' -TargetPath ' + AddQuotes(Target) +
      ' -ProbeOnly';
    ExitCode := -1;
    if not Exec(PowerShellExe, Params, '', SW_HIDE,
        ewWaitUntilTerminated, ExitCode) then
    begin
      Result := 'Unable to verify that no ArSonMix session is active. No files replaced.';
      Exit;
    end;
    if ExitCode <> 0 then
    begin
      Log('Automatic update refused: active/unknown process, probe exit=' + IntToStr(ExitCode));
      Result := 'ArSonMix session is active or cannot be verified. Automatic update deferred; no files replaced.';
      Exit;
    end;
    if not InstalledExeReplaceable(Target) then
      Result := 'ArSonMix.exe is occupied; automatic update deferred without closing a live session.';
    Exit;
  end;
  if not FileExists(Target) then
    Exit; { first install: there is no existing exe to close }

  { The exact-image helper chooses the native save-and-quit handshake or
    legacy WM_CLOSE. Windows Restart Manager stays out of this transaction. }
  ExtractTemporaryFile('ArSonMixUpdateShutdown.ps1');
  HelperPath := ExpandConstant('{tmp}\ArSonMixUpdateShutdown.ps1');
  PowerShellExe := ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe');
  Params := '-NoProfile -NonInteractive -ExecutionPolicy Bypass -File ' +
    AddQuotes(HelperPath) + ' -TargetPath ' + AddQuotes(Target) +
    ' -WaitSeconds 25';
  if not WizardSilent then
    Params := Params + ' -OfferForceClose';
  ExitCode := -1;
  if not Exec(PowerShellExe, Params, '', SW_HIDE,
      ewWaitUntilTerminated, ExitCode) then
  begin
    Result := 'Unable to check the running ArSonMix process before update. Close ArSonMix normally and run Setup again. No program files were replaced.';
    Exit;
  end;
  if ExitCode <> 0 then
  begin
    Log('ArSonMix close preflight failed, helper exit=' + IntToStr(ExitCode));
    if ExitCode = 23 then
      Result := 'Force close declined. Save and close the mixer normally before trying Setup again. No files were replaced.'
    else if ExitCode = 21 then
      Result := 'ArSonMix is still running. Save and close the mixer, then run Setup again. No files were replaced.'
    else
      Result := 'Setup could not verify or close the installed ArSonMix process. Save and close it in its Windows session, then retry. No files were replaced.';
    Exit;
  end;

  WinError := WaitForInstalledExe(Target);
  if WinError = 0 then
    Exit;
  Log('ArSonMix EXE replacement probe failed after shutdown, Windows error ' + IntToStr(WinError));
  if (WinError = 32) or (WinError = 33) or (WinError = 1224) then
    Result := 'Windows still has ArSonMix.exe open (error ' + IntToStr(WinError) + '). Wait a moment or restart Windows, then retry Setup.'
  else if WinError = 5 then
    Result := 'Windows denied access to ArSonMix.exe (error 5). Check the installation folder permissions or Windows Security protection history before retrying Setup.'
  else
    Result := 'Windows could not open ArSonMix.exe for replacement (error ' + IntToStr(WinError) + ').';
  Result := Result + ' Your Studio data and existing executable were not modified.';
end;
