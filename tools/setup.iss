; The Windows installer, made with Inno Setup 6: iscc /DVersion=0.7.0 /DFrom=<folder with the built programs> tools\setup.iss
; For one person, without an administrator. Running it again updates; uninstalling leaves the library and settings in %LOCALAPPDATA%\Backdrop.
#ifndef Version
  #error Say which version: /DVersion=...
#endif
#ifndef From
  #define From "..\out"
#endif
[Setup]
AppId={{5E0B7C52-6A0C-4B0E-9C39-2D1C7F6E8A41}
AppName=Backdrop
AppVersion={#Version}
AppVerName=Backdrop {#Version}
AppPublisher=Mukul Nanda
AppPublisherURL=https://github.com/muknan/backdrop
AppSupportURL=https://github.com/muknan/backdrop/issues
DefaultDirName={localappdata}\Programs\Backdrop
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.22000
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
WizardStyle=modern
SetupIconFile=..\src\backdrop.ico
UninstallDisplayIcon={app}\Backdrop.exe
UninstallDisplayName=Backdrop
VersionInfoVersion={#Version}
OutputBaseFilename=Backdrop-{#Version}-windows-setup
Compression=lzma2/ultra64
SolidCompression=yes
CloseApplications=no

[Tasks]
Name: desktop; Description: "Put an icon on the desktop"; Flags: unchecked

[InstallDelete]
Type: filesandordirs; Name: "{app}\ui"

[Files]
Source: "{#From}\Backdrop*.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#From}\WebView2Loader.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#From}\ui\*"; DestDir: "{app}\ui"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{autoprograms}\Backdrop"; Filename: "{app}\Backdrop.exe"
Name: "{autodesktop}\Backdrop"; Filename: "{app}\Backdrop.exe"; Tasks: desktop

[Run]
Filename: "{app}\Backdrop.exe"; Description: "Open Backdrop"; Flags: nowait postinstall skipifsilent

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "Backdrop"; Flags: dontcreatekey uninsdeletevalue

[Code]
const
  One = 'Local\BackdropController';

procedure Say(Order: String);
var Code: Integer;
begin
  Exec(ExpandConstant('{app}\Backdrop.exe'), Order, '', SW_HIDE, ewWaitUntilTerminated, Code);
end;

{ It ends within a moment; its players a little later }
function Ended: Boolean;
var I: Integer;
begin
  Result := True;
  if not CheckForMutexes(One) then Exit;
  if FileExists(ExpandConstant('{app}\Backdrop.exe')) then Say('exit');
  for I := 1 to 80 do
  begin
    if not CheckForMutexes(One) then begin Sleep(3000); Exit; end;
    Sleep(100);
  end;
  Result := False;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not Ended then Result := 'Backdrop is still running from another folder. Right-click its icon by the clock, choose Exit, and try again.';
end;

{ The Windows colour and the lock screen go back to what they were before Backdrop changed them }
procedure CurUninstallStepChanged(Step: TUninstallStep);
var State: AnsiString; Code: Integer;
begin
  if Step <> usUninstall then Exit;
  if LoadStringFromFile(ExpandConstant('{localappdata}\Backdrop\state.txt'), State) and ((Pos(#10'set'#9'accent'#9'1', State) > 0) or (Pos(#10'set'#9'lock'#9'1', State) > 0)) then
  begin
    if not CheckForMutexes(One) then begin Exec(ExpandConstant('{app}\Backdrop.exe'), 'start', '', SW_HIDE, ewNoWait, Code); Sleep(1500); end;
    Say('set accent 0'); Say('set lock 0'); Sleep(1000);
  end;
  Ended;
end;
