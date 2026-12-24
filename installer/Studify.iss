; Il Setup di Studify per Windows: lo crea «build.cmd setup» (Inno Setup 6) in build\Studify-Setup.exe, con Studify già compilato.
; La prima volta installa; se Studify c'è già propone di aggiornarlo, ripararlo o disinstallarlo. I programmi che Studify usa
; li controlla e li installa programmi.ps1. Senza finestre: /VERYSILENT, con /PROGRAMMI="tex git" per installare anche quelli.
#ifndef Version
  #error Si lancia con build.cmd setup
#endif
#define Id "{B7D9A0C2-4E1F-4A65-8F37-19C5E2D8640B}"

[Setup]
AppId={{#Id}
AppName=Studify
AppVersion={#Version}
AppVerName=Studify {#Version}
AppPublisher=Studify
AppPublisherURL=https://github.com/cheeeccooo/studify
AppUpdatesURL=https://github.com/cheeeccooo/studify/releases/latest
VersionInfoVersion={#Version}
; nell'utente, senza diritti di amministratore
PrivilegesRequired=lowest
DefaultDirName={autopf}\Studify
DisableDirPage=auto
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; il nome che Studify tiene finché è aperto (core/install.cpp): così non si aggiorna e non si disinstalla mentre si gioca
AppMutex=Studify-aperto
WizardStyle=modern
SetupIconFile=icone\studify.ico
Compression=lzma2/max
SolidCompression=yes
SourceDir=..
OutputDir=build
OutputBaseFilename=Studify-Setup
UninstallDisplayName=Studify
UninstallDisplayIcon={app}\Studify.exe

[Languages]
Name: "it"; MessagesFile: "compiler:Languages\Italian.isl"

[Messages]
WizardSelectTasks=Icone
SelectTasksDesc=Dove vuoi trovare Studify?
SelectTasksLabel2=Scegli dove mettere un'icona, poi seleziona "Avanti". Se le togli tutte e due, Studify si apre dalla sua cartella.
FinishedLabel=Studify è installato.%n%nSe non l'hai mai fatto, apri un terminale e lancia «claude» una volta: serve per l'accesso del Demiurgo.
FinishedLabelNoIcons=Studify è installato.%n%nSe non l'hai mai fatto, apri un terminale e lancia «claude» una volta: serve per l'accesso del Demiurgo.

[Tasks]
Name: "desktop"; Description: "Aggiungi un'icona sul &desktop"
Name: "start"; Description: "Aggiungi al menu &Start"; Flags: unchecked

[InstallDelete]
; le risorse di prima che non ci sono più
Type: filesandordirs; Name: "{app}\data"; Check: Ours
Type: filesandordirs; Name: "{app}\assets"; Check: Ours
Type: filesandordirs; Name: "{app}\microtex"; Check: Ours
; una scelta tolta aggiornando toglie anche il collegamento di prima
Type: files; Name: "{autodesktop}\Studify.lnk"; Tasks: not desktop
Type: files; Name: "{autoprograms}\Studify.lnk"; Tasks: not start

[Files]
Source: "build\Release\Studify.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\pdfium.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "build\Release\data\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "build\Release\assets\*"; DestDir: "{app}\assets"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "build\Release\microtex\*"; DestDir: "{app}\microtex"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Crt}\*.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "installer\programmi.ps1"; Flags: dontcopy

[Icons]
Name: "{autodesktop}\Studify"; Filename: "{app}\Studify.exe"; Tasks: desktop
Name: "{autoprograms}\Studify"; Filename: "{app}\Studify.exe"; Tasks: start

[Run]
Filename: "{app}\Studify.exe"; Description: "Apri Studify"; Flags: nowait postinstall skipifsilent

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{#Id}_is1';

var
  ChoicePage, ProgramsPage: TInputOptionWizardPage;
  Working: TOutputProgressWizardPage;
  TimeLabel: TNewStaticText;
  Keys, Lines: TStringList;       { le chiavi dei programmi, nell'ordine della pagina; le righe di programmi.ps1 }
  Failed: String;
  Leaving: Boolean;
  Began: DWORD;

function GetTickCount: DWORD; external 'GetTickCount@kernel32.dll stdcall';

{ ---- quanto manca ---- }
function InWords(Seconds: Integer): String;
begin
  if Seconds < 5 then Result := 'mancano pochi secondi'
  else if Seconds < 60 then Result := Format('mancano circa %d secondi', [((Seconds + 4) div 5) * 5])
  else if Seconds < 90 then Result := 'manca circa 1 minuto'
  else Result := Format('mancano circa %d minuti', [(Seconds + 30) div 60]);
end;

procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
var
  Part: Extended;
  Spent: DWORD;
  Text: String;
begin
  if MaxProgress <= 0 then Exit;
  if Began = 0 then Began := GetTickCount;
  Part := 1.0 * CurProgress / MaxProgress;
  Text := IntToStr(Round(100 * Part)) + '%';
  Spent := GetTickCount - Began;
  if (Spent > 1000) and (Part > 0.05) and (Part < 1) then      { prima la stima non dice niente }
    Text := Text + ', ' + InWords(Round(Spent / 1000 * (1 - Part) / Part));
  TimeLabel.Caption := Text;
end;

{ ---- i programmi che Studify usa ---- }
procedure OnLine(const S: String; const Error, FirstLine: Boolean);
var
  Rest, Percent, What: String;
  P: Integer;
begin
  Log(S);
  if Copy(S, 1, 2) = '!!' then
    Failed := Failed + #13#10 + '  - ' + Copy(S, 3, Length(S))
  else if Copy(S, 1, 2) = '@@' then begin
    Rest := Copy(S, 3, Length(S));
    P := Pos('|', Rest); Percent := Copy(Rest, 1, P - 1); Delete(Rest, 1, P);
    P := Pos('|', Rest); What := Copy(Rest, 1, P - 1); Delete(Rest, 1, P);
    if Rest <> '' then Rest := ', ' + InWords(StrToIntDef(Rest, 0)) + ' per questo programma';
    Working.SetText(What, Percent + '%' + Rest);
    Working.SetProgress(StrToIntDef(Percent, 0), 100);
  end else if not Error then
    Lines.Add(S);
end;

procedure RunPrograms(Arguments: String);
var
  Code: Integer;
begin
  Lines.Clear;
  Failed := '';
  ExtractTemporaryFile('programmi.ps1');
  if not ExecAndLogOutput(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -ExecutionPolicy Bypass -File "' + ExpandConstant('{tmp}\programmi.ps1') + '" ' + Arguments,
      '', SW_HIDE, ewWaitUntilTerminated, Code, @OnLine) or (Code <> 0) then
    Log('programmi.ps1 non riuscito: ' + IntToStr(Code));
end;

function MissingPrograms: Boolean;
var
  I, P: Integer;
  Line, Key: String;
  Present: Boolean;
begin
  Result := False;
  Working.SetText('Controllo quali programmi ci sono già…', '');
  Working.SetProgress(0, 0);
  Working.Show;
  try
    RunPrograms('-Elenca');
  finally
    Working.Hide;
  end;
  Keys.Clear;
  ProgramsPage.CheckListBox.Items.Clear;
  for I := 0 to Lines.Count - 1 do begin
    Line := Lines[I];
    P := Pos('|', Line);
    if (P = 0) or (Copy(Line, P + 2, 1) <> '|') or (Pos(Copy(Line, P + 1, 1), '01') = 0) then Continue;      { un errore di PowerShell non è un programma }
    Key := Copy(Line, 1, P - 1);
    Present := Copy(Line, P + 1, 1) = '1';
    Delete(Line, 1, P + 2);
    if Present then Line := Line + ': c''è già' else Result := True;
    ProgramsPage.Add(Line);
    Keys.Add(Key);
    ProgramsPage.Values[Keys.Count - 1] := not Present;
    ProgramsPage.CheckListBox.ItemEnabled[Keys.Count - 1] := not Present;
  end;
end;

function Wanted(Names: Boolean): String;
var
  I: Integer;
begin
  Result := '';
  for I := 0 to Keys.Count - 1 do
    if ProgramsPage.Values[I] then
      if Names then Result := Result + '      ' + ProgramsPage.CheckListBox.ItemCaption[I] + #13#10
      else Result := Result + ' ' + Keys[I];
  if not Names then Result := Trim(Result);
end;

{ ---- la finestra ---- }
procedure InitializeWizard;
var
  Before, First: String;
  Old, New: Int64;
begin
  Keys := TStringList.Create;
  Lines := TStringList.Create;
  if RegQueryStringValue(HKA, UninstallKey, 'DisplayVersion', Before) then begin
    First := 'Aggiorna alla versione {#Version}';
    if StrToVersion(Before, Old) and StrToVersion('{#Version}', New) then begin
      if ComparePackedVersion(Old, New) = 0 then First := 'Ripara: rimette i file di Studify com''erano';
      if ComparePackedVersion(Old, New) > 0 then First := 'Torna alla versione {#Version}, più vecchia di quella installata';
    end;
    ChoicePage := CreateInputOptionPage(wpWelcome, 'Studify è già installato', 'C''è la versione ' + Before + '. Che cosa vuoi fare?',
      'I tuoi file di salvataggio restano dove sono.', True, False);
    ChoicePage.Add(First);
    ChoicePage.Add('Disinstalla Studify');
    ChoicePage.Values[0] := True;
  end;
  ProgramsPage := CreateInputOptionPage(wpSelectTasks, 'Programmi che Studify usa', 'Alcuni mancano: quali installo?',
    'Senza Claude Code non c''è il Demiurgo, che costruisce i world; Poppler gli serve per leggere i PDF, TeX per scrivere le prove. ' +
    'TeX può richiedere parecchi minuti.', False, False);
  Working := CreateOutputProgressPage('Programmi che Studify usa', 'Ci può volere un po'': la finestra si aggiorna da sé.');
  TimeLabel := TNewStaticText.Create(WizardForm);
  TimeLabel.Parent := WizardForm.InstallingPage;
  TimeLabel.Top := WizardForm.ProgressGauge.Top + WizardForm.ProgressGauge.Height + ScaleY(8);
end;

{ solo dove c'è già Studify: una cartella «data» di altri non si tocca }
function Ours: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\Studify.exe'));
end;

function Writable(Dir: String): Boolean;
var
  Existing, Probe: String;
begin
  Existing := Dir;
  while not DirExists(Existing) and (ExtractFileDir(Existing) <> Existing) do Existing := ExtractFileDir(Existing);
  Probe := GenerateUniqueName(Existing, '.tmp');
  Result := CreateDir(Probe) and RemoveDir(Probe);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Command: String;
  Code: Integer;
begin
  Result := True;
  if WizardSilent then Exit;
  if (ChoicePage <> nil) and (CurPageID = ChoicePage.ID) and ChoicePage.Values[1] then begin
    Result := False;
    if RegQueryStringValue(HKA, UninstallKey, 'UninstallString', Command)
        and Exec(RemoveQuotes(Command), '', '', SW_SHOW, ewNoWait, Code) then begin
      Leaving := True;
      WizardForm.Close;
    end else
      MsgBox('Non riesco ad aprire la disinstallazione: prova da Impostazioni, App installate.', mbError, MB_OK);
  end else if (CurPageID = wpSelectDir) and not Writable(WizardDirValue) then begin
    Result := False;
    MsgBox('In questa cartella non posso scrivere. Scegline un''altra, oppure chiudi e riapri il Setup con «Esegui come amministratore».', mbError, MB_OK);
  end else if CurPageID = wpSelectTasks then
    MissingPrograms;
end;

procedure CancelButtonClick(CurPageID: Integer; var Cancel, Confirm: Boolean);
begin
  if Leaving then Confirm := False;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
var
  I: Integer;
begin
  Result := False;
  if PageID = ProgramsPage.ID then begin
    Result := True;
    for I := 0 to Keys.Count - 1 do
      if ProgramsPage.CheckListBox.ItemEnabled[I] then Result := False;
  end;
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := MemoDirInfo;
  if MemoTasksInfo <> '' then Result := Result + NewLine + NewLine + MemoTasksInfo;
  if Wanted(True) <> '' then Result := Result + NewLine + NewLine + 'Programmi da installare:' + NewLine + Wanted(True);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  What: String;
begin
  if CurStep <> ssPostInstall then Exit;
  if WizardSilent then What := ExpandConstant('{param:PROGRAMMI|}') else What := Wanted(False);
  if What = '' then Exit;
  Working.SetText('Comincio…', '');
  Working.SetProgress(0, 100);
  Working.Show;
  try
    RunPrograms('-Installa "' + What + '"');
  finally
    Working.Hide;
  end;
  if Failed <> '' then
    SuppressibleMsgBox('Studify è installato, ma questi programmi no:' + Failed + #13#10#13#10 +
      'Rilancia il Setup per riprovare, o installali a mano.', mbError, MB_OK, IDOK);
end;

{ ---- la disinstallazione: i file di salvataggio solo se lo si chiede ---- }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Data: String;
begin
  Data := ExpandConstant('{userappdata}\Studify');
  if (CurUninstallStep = usPostUninstall) and not UninstallSilent and DirExists(Data) then
    if MsgBox('Cancello anche i tuoi file di salvataggio?' + #13#10#13#10 + 'Tutti e tre, con i world, il materiale, i progressi e lo storico. Non si recuperano.' + #13#10#13#10 + 'Con «No» restano in ' + Data,
        mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      DelTree(Data, True, True, True);
end;
