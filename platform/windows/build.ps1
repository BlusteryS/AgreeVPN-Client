$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
& "$PSScriptRoot/prepare.ps1" -BuildDirectory build
New-Item -ItemType Directory -Force -Path dist,build/package | Out-Null
Push-Location build
try {
    qmake ../platform/desktop/helper.pro -o Makefile.helper CONFIG+=release CONFIG-=debug_and_release
    nmake /NOLOGO /F Makefile.helper
    qmake ../AgreeVPN.pro CONFIG+=release CONFIG-=debug_and_release
    nmake /NOLOGO
    python ../tests/fixtures.py
    qmake ../tests/check.pro -o Makefile.check CONFIG+=release CONFIG-=debug_and_release
    nmake /NOLOGO /F Makefile.check
    $env:QT_QPA_PLATFORM = 'offscreen'
    $env:QT_QUICK_BACKEND = 'software'
    try {
        & ./check-client.exe -o "check-results.txt,txt"
    } finally {
        if (Test-Path check-results.txt) { Get-Content check-results.txt }
    }
    if (-not (Select-String -Quiet -Path check-results.txt -SimpleMatch "PASS   : Check::screens()")) { throw "Missing UI test result" }
    Remove-Item Env:QT_QPA_PLATFORM,Env:QT_QUICK_BACKEND
    Copy-Item -Path AgreeVPN.exe,agreevpn-helper.exe,xray.exe,wintun.dll -Destination package
    windeployqt --release --qmldir ../ui --no-translations --compiler-runtime package/AgreeVPN.exe package/agreevpn-helper.exe
    & ./package/xray.exe version
    $oldPath = $env:Path
    try {
        $env:Path = "$env:SystemRoot\System32;$env:SystemRoot"
        $client = Start-Process -FilePath "$PWD/package/AgreeVPN.exe" -ArgumentList "-platform", "offscreen" -PassThru
        if ($client.WaitForExit(5000)) { throw "Packaged client exited with $($client.ExitCode)" }
        $client.Kill()
        $client.WaitForExit()
    } finally {
        $env:Path = $oldPath
    }
    $compiler = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe'
    if (-not $env:APP_VERSION) { $env:APP_VERSION = "1.1.3" }
    & $compiler "/DPackageVersion=$env:APP_VERSION" ../platform/windows/setup.iss
} finally {
    Pop-Location
}

function Invoke-Installer([string]$Path) {
    $process = Start-Process -FilePath $Path -ArgumentList '/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/LOG="install.log"' -PassThru -Wait
    if ($process.ExitCode -ne 0) {
        Get-Content install.log -Tail 30
        throw "Installer exited with $($process.ExitCode)"
    }
}

$folder = Join-Path $env:ProgramFiles 'AgreeVPN'
$shortcut = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) 'AgreeVPN.lnk'
Invoke-Installer "$PWD/dist/AgreeVPN-Windows-x64.exe"
if (!(Test-Path -LiteralPath $shortcut)) { throw 'Start menu shortcut is missing' }
$link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
$exe = Join-Path $folder 'AgreeVPN.exe'
if ($link.TargetPath -ne $exe -or $link.WorkingDirectory -ne $folder) { throw 'Wrong Start menu shortcut' }
Add-Type -AssemblyName System.Drawing
$icon = [System.Drawing.Icon]::ExtractAssociatedIcon($exe)
if (!$icon) { throw 'Missing executable icon' }
$icon.Dispose()
if ((Get-Service AgreeVPN).Status -ne 'Running') { throw 'Service is not running' }
$pipe = [System.IO.Pipes.NamedPipeClientStream]::new('.', 'AgreeVPN.Control', [System.IO.Pipes.PipeDirection]::InOut)
try { $pipe.Connect(5000) } finally { $pipe.Dispose() }
Invoke-Installer "$folder/unins000.exe"
if (Test-Path -LiteralPath $shortcut) { throw 'Start menu shortcut was not removed' }
if (Get-Service AgreeVPN -ErrorAction SilentlyContinue) { throw 'Service was not removed' }
