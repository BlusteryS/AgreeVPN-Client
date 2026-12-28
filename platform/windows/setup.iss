[Setup]
AppName=AgreeVPN
AppVersion={#PackageVersion}
DefaultDirName={autopf}\AgreeVPN
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableFinishedPage=yes
SetupIconFile=..\..\assets\AgreeVPN.ico
ChangesAssociations=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\dist
OutputBaseFilename=AgreeVPN-Windows-x64
Compression=lzma2
SolidCompression=yes
UninstallDisplayIcon={app}\AgreeVPN.exe

[Files]
Source: "..\..\build\package\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{commonprograms}\AgreeVPN"; Filename: "{app}\AgreeVPN.exe"; WorkingDir: "{app}"; IconFilename: "{app}\AgreeVPN.exe"; AppUserModelID: "com.tindapp.AgreeVPN"

[Run]
Filename: "{app}\AgreeVPN.exe"; WorkingDir: "{app}"; Flags: nowait runasoriginaluser skipifsilent

[UninstallRun]
Filename: "{app}\agreevpn-helper.exe"; Parameters: "--stop"; Flags: runhidden waituntilterminated
Filename: "{sys}\sc.exe"; Parameters: "delete AgreeVPN"; Flags: runhidden waituntilterminated

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
  Helper: String;
begin
  Helper := ExpandConstant('{app}\agreevpn-helper.exe');
  if (CurStep = ssInstall) and FileExists(Helper) then
    if not Exec(Helper, '--stop', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then
      RaiseException('Could not stop AgreeVPN service. Code ' + IntToStr(ResultCode));
  if CurStep = ssPostInstall then
    if not Exec(Helper, '--install', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then
      RaiseException('Could not install AgreeVPN service. Code ' + IntToStr(ResultCode));
end;
