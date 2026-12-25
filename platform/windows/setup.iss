[Setup]
AppName=AgreeVPN
AppVersion={#PackageVersion}
DefaultDirName={autopf}\AgreeVPN
DisableDirPage=yes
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
Name: "{autoprograms}\AgreeVPN"; Filename: "{app}\AgreeVPN.exe"

[UninstallRun]
Filename: "{sys}\sc.exe"; Parameters: "stop AgreeVPN"; Flags: runhidden waituntilterminated
Filename: "{sys}\sc.exe"; Parameters: "delete AgreeVPN"; Flags: runhidden waituntilterminated

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
begin
  if CurStep = ssInstall then
    Exec(ExpandConstant('{sys}\sc.exe'), 'stop AgreeVPN', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  if CurStep = ssPostInstall then
    if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
        ExpandConstant('-NoProfile -NonInteractive -File "{app}\install-network.ps1"'), '',
        SW_HIDE, ewWaitUntilTerminated, ResultCode) or (ResultCode <> 0) then
      RaiseException('AgreeVPN network service installation failed.');
end;
