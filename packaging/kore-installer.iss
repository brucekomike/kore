#ifndef MyAppVersion
  #define MyAppVersion "0.3.0"
#endif

#ifndef SourceDir
  #error "SourceDir preprocessor define is required"
#endif

#ifndef OutputDir
  #error "OutputDir preprocessor define is required"
#endif

[Setup]
AppId={{B8F7C6D2-4A31-4E5A-9C1E-7A2F4B8D9E10}
AppName=kore
AppVersion={#MyAppVersion}
DefaultDirName={autopf}\kore
DefaultGroupName=kore
DisableDirPage=no
DisableProgramGroupPage=auto
OutputDir={#OutputDir}
OutputBaseFilename=kore-windows
SetupIconFile=..\assets\icons\icon.ico
Compression=lzma
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog commandline
Uninstallable=not IsPortableMode

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop icon"; GroupDescription: "Additional icons:"; Check: not IsPortableMode

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{autoprograms}\kore"; Filename: "{app}\kore.exe"; Check: not IsPortableMode
Name: "{autodesktop}\kore"; Filename: "{app}\kore.exe"; Tasks: desktopicon; Check: not IsPortableMode

[Run]
Filename: "{app}\kore.exe"; Description: "Launch kore"; Flags: nowait postinstall skipifsilent

[Code]
var
  ModePage: TInputOptionWizardPage;

function HasCmdLineSwitch(const SwitchName: string): Boolean;
var
  I: Integer;
  Arg, Target: string;
begin
  Result := False;
  Target := Uppercase(SwitchName);
  for I := 1 to ParamCount do
  begin
    Arg := Uppercase(ParamStr(I));
    if (Arg = Target) or (Copy(Arg, 1, Length(Target) + 1) = Target + '=') then
    begin
      Result := True;
      Exit;
    end;
  end;
end;

function HasDirSwitch(): Boolean;
var
  I: Integer;
  Arg: string;
begin
  Result := False;
  for I := 1 to ParamCount do
  begin
    Arg := Uppercase(ParamStr(I));
    if Copy(Arg, 1, 5) = '/DIR=' then
    begin
      Result := True;
      Exit;
    end;
  end;
end;

function IsPortableMode(): Boolean;
begin
  if ModePage <> nil then
    Result := ModePage.SelectedValueIndex = 1
  else
    Result := HasCmdLineSwitch('/PORTABLE');
end;

procedure InitializeWizard();
var
  StandardLabel: string;
begin
  if IsAdminInstallMode() then
    StandardLabel := 'Standard install — System-wide (All Users, Program Files, Start Menu & uninstaller)'
  else
    StandardLabel := 'Standard install — Per-user (Current User, AppData, Start Menu & uninstaller)';

  ModePage := CreateInputOptionPage(
    wpWelcome,
    'Installation Mode',
    'Choose how kore should be installed.',
    'Select a standard installation (system-wide or per-user depending on your earlier choice) or extract a self-contained portable copy.',
    True,
    False
  );
  ModePage.Add(StandardLabel);
  ModePage.Add('Portable extraction (self-contained folder; no shortcuts, registry entries, or uninstaller)');

  if HasCmdLineSwitch('/PORTABLE') then
    ModePage.SelectedValueIndex := 1
  else
    ModePage.SelectedValueIndex := 0;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if IsPortableMode() and ((PageID = wpSelectProgramGroup) or (PageID = wpSelectTasks)) then
    Result := True;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (ModePage <> nil) and (CurPageID = ModePage.ID) and (not HasDirSwitch()) then
  begin
    if IsPortableMode() then
      WizardForm.DirEdit.Text := AddBackslash(ExtractFileDir(ExpandConstant('{srcexe}'))) + 'kore-portable'
    else
      WizardForm.DirEdit.Text := ExpandConstant('{autopf}\kore');
  end;
end;
