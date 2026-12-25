param([Parameter(Mandatory)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$root = (New-Item -ItemType Directory -Force -Path $BuildDirectory).FullName
function Expand-VerifiedRelease([string]$Url, [string]$Digest, [string]$Name) {
    $file = Join-Path $root "$Name.zip"
    Invoke-WebRequest -Uri $Url -OutFile $file
    if ((Get-FileHash -Algorithm SHA256 $file).Hash -ne $Digest) { throw "Invalid digest for $Name" }
    Expand-Archive -Path $file -DestinationPath (Join-Path $root $Name) -Force
}
Expand-VerifiedRelease 'https://github.com/XTLS/Xray-core/releases/download/v26.12.22/Xray-windows-64.zip' '911102b2e68f91e38c44a54081657c25c586a1f4119a809b68e24c2e382a369d' 'core'
Expand-VerifiedRelease 'https://www.wintun.net/builds/wintun-0.14.1.zip' '07c256185d6ee3652e09fa55c0b673e2624b565e02c4b9091c79ca7d2f24ef51' 'driver'
Copy-Item -Path "$root/core/xray.exe","$root/driver/wintun/bin/amd64/wintun.dll" -Destination $root -Force
