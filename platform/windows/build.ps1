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
    & ./check-client.exe -o "check-results.txt,txt"
    if ($LASTEXITCODE -ne 0) { throw "Qt tests failed with $LASTEXITCODE" }
    Get-Content check-results.txt
    if (-not (Select-String -Quiet -Path check-results.txt -SimpleMatch "PASS   : Check::screens()")) { throw "Missing UI test result" }
    Remove-Item Env:QT_QPA_PLATFORM,Env:QT_QUICK_BACKEND
    Copy-Item -Path AgreeVPN.exe,agreevpn-helper.exe,xray.exe,wintun.dll,../platform/windows/install-network.ps1 -Destination package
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
    if (-not $env:APP_VERSION) { $env:APP_VERSION = "1.0.0" }
    & $compiler "/DPackageVersion=$env:APP_VERSION" ../platform/windows/setup.iss
} finally {
    Pop-Location
}
