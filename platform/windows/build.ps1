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
    Copy-Item -Path AgreeVPN.exe,agreevpn-helper.exe,xray.exe,wintun.dll,../platform/windows/install-network.ps1 -Destination package
    windeployqt --release --qmldir ../ui --no-translations --compiler-runtime package/AgreeVPN.exe package/agreevpn-helper.exe
    & ./package/xray.exe version
    $compiler = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe'
    & $compiler ../platform/windows/setup.iss
} finally {
    Pop-Location
}
