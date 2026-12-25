#Requires -RunAsAdministrator
param([string]$Account = (Get-CimInstance Win32_ComputerSystem).UserName)
$ErrorActionPreference = 'Stop'
# Invoked by the elevated package installer after placing the binaries in Program Files.
$directory = Join-Path $env:ProgramFiles 'AgreeVPN'
$exe = Join-Path $directory 'agreevpn-helper.exe'
foreach ($file in 'agreevpn-helper.exe','xray.exe','wintun.dll') {
    if (-not (Test-Path -LiteralPath (Join-Path $directory $file) -PathType Leaf)) {
        throw "Missing $file"
    }
}
$sid = ([System.Security.Principal.NTAccount]::new($Account)).Translate([System.Security.Principal.SecurityIdentifier]).Value
$command = '"{0}" {1}' -f $exe, $sid
if (Get-Service -Name AgreeVPN -ErrorAction SilentlyContinue) {
    Stop-Service -Name AgreeVPN
    $svc = Get-CimInstance Win32_Service -Filter "Name='AgreeVPN'"
    $changed = Invoke-CimMethod -InputObject $svc -MethodName Change -Arguments @{PathName=$command}
    if ($changed.ReturnValue -ne 0) { throw 'Service configuration failed' }
} else {
    New-Service -Name AgreeVPN -DisplayName 'AgreeVPN Tunnel' -BinaryPathName $command -StartupType Automatic
}
Start-Service -Name AgreeVPN
