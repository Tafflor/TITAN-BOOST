; Aufruf ueber scripts\package.cmd. Erwartet das fertige Programmverzeichnis in ..\dist
#define AppExe "TitanBoost.exe"
#define AppVersion GetStringFileInfo("..\dist\" + AppExe, "ProductVersion")

; Testvariante (ISCC /DTest): beruehrt eine echte Installation nicht.
#ifdef Test
  #define Name "TITAN BOOST Test"
  #define Id "{{0D4B7C52-52A5-4B0B-8E0A-1E6F2A7C9B10}"
  #define Mutex "TitanBoostTestInstance"
#else
  #define Name "TITAN BOOST"
  #define Id "{{6E0F5D1C-3B0E-4C57-9A55-7B1F0C2D8E41}"
  #define Mutex "TitanBoostSingleInstance"
#endif

[Setup]
AppId={#Id}
AppName={#Name}
AppVersion={#AppVersion}
AppPublisher=TITAN BOOST
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\{#Name}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
AppMutex={#Mutex}
SetupIconFile=..\assets\titanboost.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#Name}
OutputDir=..\build\installer
OutputBaseFilename=TitanBoost-{#AppVersion}-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "..\dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

#ifndef Test
[Registry]
; Den Autostart-Eintrag legt nur das Programm selbst an. Die Deinstallation entfernt ihn.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "TitanBoost"; Flags: dontcreatekey uninsdeletevalue
#endif

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,TITAN BOOST}"; Flags: nowait postinstall skipifsilent
#ifdef Test
Filename: "{cmd}"; Parameters: "/c echo ok> ""{app}\neustart.txt"""; Flags: nowait runhidden runasoriginaluser; Check: IsUpdate
#else
Filename: "{app}\{#AppExe}"; Flags: nowait runasoriginaluser; Check: IsUpdate
#endif

#ifdef Test
[UninstallDelete]
Type: files; Name: "{app}\neustart.txt"
#else
[UninstallRun]
; Setzt Aenderungen zurueck, die nach einem Absturz noch offen waeren.
Filename: "{app}\{#AppExe}"; Parameters: "--revert-temporary"; Flags: runhidden waituntilterminated; RunOnceId: "RevertTemporary"
#endif

[Code]
// TITAN BOOST startet Updates mit /UPDATE=1 und beendet sich. So lange wartet das Setup.
function IsUpdate(): Boolean;
begin
  Result := ExpandConstant('{param:UPDATE|0}') = '1';
end;

function InitializeSetup(): Boolean;
var
  I: Integer;
begin
  if IsUpdate() then
    for I := 1 to 100 do begin
      if not CheckForMutexes('{#Mutex}') then Break;
      Sleep(200);
    end;
  Result := True;
end;

function InitializeUninstall(): Boolean;
begin
  Result := UninstallSilent or (MsgBox('Dauerhafte Änderungen, zum Beispiel am Autostart oder Energieprofil, bleiben nach der Deinstallation bestehen.' + #13#10#13#10 +
    'Möchtest du sie rückgängig machen, brich hier ab und öffne in TITAN BOOST die Seite Wiederherstellung.' + #13#10#13#10 +
    'Deinstallation fortsetzen?', mbConfirmation, MB_YESNO) = IDYES);
end;
