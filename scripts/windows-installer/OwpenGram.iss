; OwpenGram Windows installer (Inno Setup 6, per-user, no admin rights).
;
; Build it with scripts/build-windows-installer.ps1 (build-windows.bat runs
; that after every Release build). Release asset: OwpenGram-setup-x64.exe,
; published next to the portable OwpenGram.exe that the in-app updater
; downloads.
;
; Layout: one file, {userpf}\OwpenGram\OwpenGram.exe, which is
; %LOCALAPPDATA%\Programs\OwpenGram. Exactly what the portable exe is, only
; at a fixed place: the app keeps its data (tdata) next to the exe when that
; folder is writable, and the in-app updater swaps OwpenGram.exe in place
; without UAC (Program Files is what needed elevation in O10).
;
; Setup registers the tg:// owpg:// ton:// tonsite:// handlers for the
; installed exe, with the same keys and values the app writes: the app does
; it only on the first start of a new version (Application::run), and
; copied-over settings are not "new". On other starts the app only takes
; back a scheme whose handler exe is gone (repairDeadUrlSchemes), never one
; that another live copy holds. Uninstall removes the ones still
; pointing at this copy and keeps the user's data unless they ask to
; delete it.
;
; Saved as UTF-8 with a BOM: Inno Setup needs it for the translated
; messages below.

#ifndef ExePath
  #error Pass /DExePath=<path to OwpenGram.exe>
#endif
#ifndef MyAppVersion
  #define MyAppVersion "0.0"
#endif
#ifndef MyAppLabel
  #define MyAppLabel "dev"
#endif
#ifndef OutputDir
  #define OutputDir SourcePath
#endif
#ifndef OutputName
  #define OutputName "OwpenGram-setup-x64"
#endif

#define MyAppName "OwpenGram"
#define MyAppPublisher "OwpenGram"
#define MyAppURL "https://owpengram.org"
#define MyAppExeName "OwpenGram.exe"
; Never change it: Windows ties the installed copy and its uninstall entry to
; it. Deliberately not Telegram Desktop's {53F49750-...} (still the app's own
; AppId in core/version.h): that one would take over Telegram's entry.
#define MyAppId "8491CE25-14B2-4409-A178-5A27C8716CBE"
#define ArtDir SourcePath + "..\..\Telegram\Resources\OwpenGram\art\"

[Setup]
AppId={{{#MyAppId}}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppLabel}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL=https://github.com/owpengram/owpengram-desktop-client/issues
AppUpdatesURL=https://github.com/owpengram/owpengram-desktop-client/releases
VersionInfoVersion={#MyAppVersion}.0.0
VersionInfoProductName={#MyAppName}
VersionInfoProductTextVersion={#MyAppLabel}
VersionInfoDescription={#MyAppName} Setup
VersionInfoCompany={#MyAppPublisher}
DefaultDirName={userpf}\{#MyAppName}
DisableDirPage=auto
; The folder is expected to exist when a reinstall finds the tdata an
; earlier uninstall kept: no "Folder exists, install anyway?" question.
DirExistsWarning=no
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}
SetupIconFile=installer-icon.ico
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}
WizardStyle=modern
WizardImageFile=wizard-large-100.bmp,wizard-large-150.bmp,wizard-large-200.bmp
WizardSmallImageFile=wizard-small-100.bmp,wizard-small-150.bmp,wizard-small-200.bmp
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
ShowLanguageDialog=auto
SetupLogging=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "ukrainian"; MessagesFile: "compiler:Languages\Ukrainian.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "polish"; MessagesFile: "compiler:Languages\Polish.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[CustomMessages]
ImportTitle=Your accounts
ImportDescription=OwpenGram is already used on this computer.
ImportText=Its accounts and settings are in:%n%1%n%nSetup can copy them into the installed app, so you don't have to log in again. The old copy stays as it is; delete it once the installed app works. The media cache is not copied, it downloads again when needed.
ImportCheck=Copy my accounts and settings
ImportCloseFirst=Close the running OwpenGram first (tray icon > Quit), then click Next again.
ImportProgress=Copying your accounts and settings...
ImportFailed=Could not copy your accounts from:%n%1%n%nOwpenGram is installed: log in again, or copy the tdata folder by hand while OwpenGram is closed.
UninstallDeleteData=Also delete your OwpenGram data (logged-in accounts, settings, cache) in:%n%1%n%nChoose No to keep it: if you install OwpenGram again, you are logged in right away.
ukrainian.ImportTitle=Ваші акаунти
ukrainian.ImportDescription=На цьому комп'ютері вже є OwpenGram.
ukrainian.ImportText=Його акаунти й налаштування лежать тут:%n%1%n%nУстановник може скопіювати їх у встановлену програму, щоб не входити знову. Стара копія залишиться як є; видаліть її, коли переконаєтеся, що встановлена програма працює. Кеш медіа не копіюється, він завантажиться знову, коли знадобиться.
ukrainian.ImportCheck=Скопіювати мої акаунти й налаштування
ukrainian.ImportCloseFirst=Спершу закрийте запущений OwpenGram (значок у треї > Вийти), потім знову натисніть «Далі».
ukrainian.ImportProgress=Копіюю акаунти й налаштування...
ukrainian.ImportFailed=Не вдалося скопіювати акаунти з:%n%1%n%nOwpenGram встановлено: увійдіть знову або скопіюйте теку tdata вручну, коли OwpenGram закрито.
ukrainian.UninstallDeleteData=Видалити також дані OwpenGram (акаунти, налаштування, кеш) у:%n%1%n%nОберіть «Ні», щоб їх зберегти: якщо встановите OwpenGram знову, одразу будете в акаунтах.
russian.ImportTitle=Ваши аккаунты
russian.ImportDescription=На этом компьютере уже есть OwpenGram.
russian.ImportText=Его аккаунты и настройки находятся здесь:%n%1%n%nУстановщик может скопировать их в установленную программу, чтобы не входить заново. Старая копия останется как есть; удалите её, когда убедитесь, что установленная программа работает. Кеш медиа не копируется, он загрузится снова, когда понадобится.
russian.ImportCheck=Скопировать мои аккаунты и настройки
russian.ImportCloseFirst=Сначала закройте запущенный OwpenGram (значок в трее > Выход), затем снова нажмите «Далее».
russian.ImportProgress=Копирую аккаунты и настройки...
russian.ImportFailed=Не удалось скопировать аккаунты из:%n%1%n%nOwpenGram установлен: войдите заново или скопируйте папку tdata вручную, когда OwpenGram закрыт.
russian.UninstallDeleteData=Удалить также данные OwpenGram (аккаунты, настройки, кеш) в:%n%1%n%nВыберите «Нет», чтобы сохранить их: если установите OwpenGram снова, сразу будете в аккаунтах.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#ExePath}"; DestDir: "{app}"; DestName: "{#MyAppExeName}"; Flags: ignoreversion

[Icons]
Name: "{userprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{userdesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent

; What the app writes next to itself besides the user's data. tdata is the
; data and is never listed here: see CurUninstallStepChanged.
[UninstallDelete]
Type: files; Name: "{app}\log.txt"
Type: files; Name: "{app}\log_start*.txt"
Type: files; Name: "{app}\.{#MyAppExeName}.old"
Type: files; Name: "{app}\.{#MyAppExeName}.new"
Type: filesandordirs; Name: "{app}\DebugLogs"
Type: filesandordirs; Name: "{app}\tupdates"
Type: filesandordirs; Name: "{app}\owpengram-update"
Type: filesandordirs; Name: "{app}\tdumps"
Type: filesandordirs; Name: "{app}\modules"
Type: dirifempty; Name: "{app}"

[Code]
var
  ImportPage: TInputOptionWizardPage;
  { Folder holding the tdata of an OwpenGram already used here, or ''. }
  ImportSource: String;
  { That copy's executable, '' when only its data folder is known. }
  ImportExe: String;

function SameDir(const A, B: String): Boolean;
begin
  Result := CompareText(RemoveBackslashUnlessRoot(A),
    RemoveBackslashUnlessRoot(B)) = 0;
end;

function HasAccounts(const Dir: String): Boolean;
begin
  Result := (Dir <> '') and FileExists(AddBackslash(Dir) + 'tdata\key_datas');
end;

{ The app registers itself as '"<exe>" [-workdir "<dir>"] -- "%1"'. }
procedure ParseHandler(const Command: String; var Exe, WorkDir: String);
var
  Rest: String;
  P: Integer;
begin
  Exe := '';
  WorkDir := '';
  if (Length(Command) < 2) or (Command[1] <> '"') then
    Exit;
  Rest := Copy(Command, 2, MaxInt);
  P := Pos('"', Rest);
  if P = 0 then
    Exit;
  Exe := Copy(Rest, 1, P - 1);
  Rest := Copy(Rest, P + 1, MaxInt);
  P := Pos('-workdir "', Rest);
  if P > 0 then
  begin
    Rest := Copy(Rest, P + Length('-workdir "'), MaxInt);
    P := Pos('"', Rest);
    if P > 0 then
    begin
      WorkDir := Copy(Rest, 1, P - 1);
      StringChangeEx(WorkDir, '/', '\', True);
    end;
  end;
end;

{ Where an OwpenGram used on this computer keeps its data, the same way the
  app picks it (Logs::start): -workdir if it was started with one, else
  TelegramForcePortable or the exe's own folder, else %APPDATA%\OwpenGram
  Desktop when the exe's folder is read-only. The owpg:// handler names the
  copy that ran last; owpg is OwpenGram's own scheme. }
procedure FindOldCopy;
var
  Command, Exe, WorkDir, Dir: String;
begin
  ImportSource := '';
  ImportExe := '';
  if RegQueryStringValue(HKCU, 'Software\Classes\owpg\shell\open\command',
    '', Command) then
  begin
    ParseHandler(Command, Exe, WorkDir);
    ImportExe := Exe;
    if WorkDir <> '' then
      Dir := WorkDir
    else if Exe = '' then
      Dir := ''
    else if HasAccounts(ExtractFileDir(Exe) + '\TelegramForcePortable') then
      Dir := ExtractFileDir(Exe) + '\TelegramForcePortable'
    else
      Dir := ExtractFileDir(Exe);
    if HasAccounts(Dir) then
    begin
      ImportSource := RemoveBackslashUnlessRoot(Dir);
      Exit;
    end;
  end;
  Dir := ExpandConstant('{userappdata}\OwpenGram Desktop');
  if HasAccounts(Dir) then
    ImportSource := Dir;
end;

function OldCopyRunning: Boolean;
var
  Locator, Service, Found: Variant;
  Path, Query: String;
begin
  Result := False;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Service := Locator.ConnectServer('.', 'root\CIMV2');
    if ImportExe <> '' then
    begin
      Path := ImportExe;
      StringChangeEx(Path, '\', '\\', True);
      StringChangeEx(Path, '''', '\''', True);
      Query := 'SELECT ProcessId FROM Win32_Process WHERE ExecutablePath = '''
        + Path + '''';
    end
    else
      Query := 'SELECT ProcessId FROM Win32_Process WHERE Name = ''{#MyAppExeName}''';
    Found := Service.ExecQuery(Query);
    Result := Found.Count > 0;
  except
    Result := False;
  end;
end;

function ImportOffered: Boolean;
begin
  Result := (ImportSource <> '') and not WizardSilent
    and not SameDir(ImportSource, WizardDirValue)
    and not HasAccounts(WizardDirValue);
end;

procedure InitializeWizard;
begin
  FindOldCopy;
  ImportPage := CreateInputOptionPage(wpSelectTasks,
    CustomMessage('ImportTitle'), CustomMessage('ImportDescription'),
    FmtMessage(CustomMessage('ImportText'), [ImportSource]), False, False);
  ImportPage.Add(CustomMessage('ImportCheck'));
  ImportPage.Values[0] := True;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = ImportPage.ID) and not ImportOffered;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = ImportPage.ID) and ImportPage.Values[0] and OldCopyRunning then
  begin
    MsgBox(CustomMessage('ImportCloseFirst'), mbInformation, MB_OK);
    Result := False;
  end;
end;

{ Everything in tdata but the media cache (user_data, user_data#2, ...):
  that one can be gigabytes and downloads again. Never over existing data. }
procedure ImportAccounts;
var
  Params: String;
  Code: Integer;
begin
  WizardForm.StatusLabel.Caption := CustomMessage('ImportProgress');
  Params := '"' + ImportSource + '\tdata" "' + ExpandConstant('{app}\tdata')
    + '" /E /XD user_data* /R:1 /W:1 /NP /NFL /NDL /NJH /NJS';
  if not Exec(ExpandConstant('{sys}\robocopy.exe'), Params, '', SW_HIDE,
    ewWaitUntilTerminated, Code) or (Code >= 8) then
  begin
    Log(Format('Import from %s failed, robocopy code %d', [ImportSource, Code]));
    MsgBox(FmtMessage(CustomMessage('ImportFailed'), [ImportSource]),
      mbError, MB_OK);
  end
  else
    Log(Format('Imported tdata from %s, robocopy code %d', [ImportSource, Code]));
end;

{ The keys base::Platform::RegisterUrlScheme (lib_base,
  base_url_scheme_win.cpp) writes for Application::RegisterUrlScheme, value
  for value, so the app sees them as its own and leaves them alone. }
procedure RegisterUrlScheme(const Protocol, ProtocolName, Exe: String);
var
  Command, Icon, Named: String;
begin
  Command := '"' + Exe + '"  -- "%1"';
  Icon := '"' + Exe + ',1"';
  Named := 'tdesktop.' + Protocol;
  RegWriteStringValue(HKCU, 'Software\Classes\' + Named + '\DefaultIcon', '', Icon);
  RegWriteStringValue(HKCU, 'Software\Classes\' + Named + '\shell\open\command', '', Command);
  RegWriteStringValue(HKCU, 'Software\OwpengramDesktop\Capabilities', 'ApplicationName', 'OwpenGram Desktop');
  RegWriteStringValue(HKCU, 'Software\OwpengramDesktop\Capabilities', 'ApplicationDescription', 'OwpenGram Desktop');
  RegWriteStringValue(HKCU, 'Software\OwpengramDesktop\Capabilities\UrlAssociations', Protocol, Named);
  RegWriteStringValue(HKCU, 'Software\RegisteredApplications', 'OwpenGram Desktop', 'SOFTWARE\OwpengramDesktop\Capabilities');
  RegWriteStringValue(HKCU, 'Software\Classes\' + Protocol, 'URL Protocol', '');
  RegWriteStringValue(HKCU, 'Software\Classes\' + Protocol, '', 'URL:' + ProtocolName);
  RegWriteStringValue(HKCU, 'Software\Classes\' + Protocol + '\DefaultIcon', '', Icon);
  RegWriteStringValue(HKCU, 'Software\Classes\' + Protocol + '\shell\open\command', '', Command);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Exe: String;
begin
  if CurStep = ssPostInstall then
  begin
    if ImportOffered and ImportPage.Values[0] then
      ImportAccounts;
    Exe := ExpandConstant('{app}\{#MyAppExeName}');
    RegisterUrlScheme('tg', 'OwpenGram Link', Exe);
    RegisterUrlScheme('tonsite', 'TonSite Link', Exe);
    RegisterUrlScheme('owpg', 'OwpenGram Link', Exe);
    RegisterUrlScheme('ton', 'Ton Link', Exe);
  end;
end;

function PointsAt(const Key, Exe: String): Boolean;
var
  Command: String;
begin
  Result := RegQueryStringValue(HKCU, Key + '\shell\open\command', '', Command)
    and (Pos(Lowercase('"' + Exe + '"'), Lowercase(Command)) = 1);
end;

{ Only the handlers still pointing at this copy: another OwpenGram (or
  Telegram Desktop, which shares tdesktop.<scheme>) may own them by now. }
procedure RemoveOwnUrlHandlers(const Exe: String);
var
  Schemes: TArrayOfString;
  I: Integer;
begin
  SetArrayLength(Schemes, 4);
  Schemes[0] := 'tg';
  Schemes[1] := 'owpg';
  Schemes[2] := 'ton';
  Schemes[3] := 'tonsite';
  for I := 0 to GetArrayLength(Schemes) - 1 do
  begin
    if PointsAt('Software\Classes\' + Schemes[I], Exe) then
      RegDeleteKeyIncludingSubkeys(HKCU, 'Software\Classes\' + Schemes[I]);
    if PointsAt('Software\Classes\tdesktop.' + Schemes[I], Exe) then
    begin
      RegDeleteKeyIncludingSubkeys(HKCU,
        'Software\Classes\tdesktop.' + Schemes[I]);
      if Schemes[I] = 'owpg' then
      begin
        RegDeleteKeyIncludingSubkeys(HKCU, 'Software\OwpengramDesktop');
        RegDeleteValue(HKCU, 'Software\RegisteredApplications',
          'OwpenGram Desktop');
      end;
    end;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  App: String;
  Code: Integer;
begin
  App := ExpandConstant('{app}');
  if CurUninstallStep = usUninstall then
  begin
    { Closes a running instance and removes autostart and the app's own
      Start-menu shortcut, as upstream's uninstaller does. }
    Exec(App + '\{#MyAppExeName}', '-cleanup', App, SW_HIDE,
      ewWaitUntilTerminated, Code);
    RemoveOwnUrlHandlers(App + '\{#MyAppExeName}');
  end
  else if (CurUninstallStep = usPostUninstall) and DirExists(App + '\tdata')
    and not UninstallSilent then
  begin
    if MsgBox(FmtMessage(CustomMessage('UninstallDeleteData'), [App]),
      mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      DelTree(App, True, True, True);
  end;
end;
