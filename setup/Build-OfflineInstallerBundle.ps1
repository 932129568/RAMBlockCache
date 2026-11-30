#Requires -Version 5.1
<#
.SYNOPSIS
    Builds a self-contained, zero-network cross-machine offline installer folder & ZIP.
#>
[CmdletBinding()]
param(
    [string]$RepoRoot = (Resolve-Path (Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "..")).Path,
    [switch]$IncludeRedistributables
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$OutBundle = Join-Path $RepoRoot "dist\RAMBlockCache_V11_0_Offline_Setup"
if (Test-Path -LiteralPath $OutBundle) {
    Remove-Item -LiteralPath $OutBundle -Recurse -Force
}
New-Item -ItemType Directory -Force -Path (Join-Path $OutBundle "bin") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $OutBundle "setup\redist") | Out-Null

Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\OneClick_Install.cmd") -Destination (Join-Path $OutBundle "OneClick_Install.cmd") -Force
Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\Install-RAMBlockCache.ps1") -Destination (Join-Path $OutBundle "setup\Install-RAMBlockCache.ps1") -Force
Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\OneClick_Uninstall.cmd") -Destination (Join-Path $OutBundle "setup\OneClick_Uninstall.cmd") -Force
Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\Uninstall-RAMBlockCache.ps1") -Destination (Join-Path $OutBundle "setup\Uninstall-RAMBlockCache.ps1") -Force

$cargoToml = Join-Path $RepoRoot "src\bridge-daemon\Cargo.toml"
& cargo build --release --manifest-path $cargoToml
if ($LASTEXITCODE -ne 0) { throw "Cargo build failed." }
Copy-Item -LiteralPath (Join-Path $RepoRoot "src\bridge-daemon\target\release\rbc-bridge-daemon.exe") `
          -Destination (Join-Path $OutBundle "bin\rbc-bridge-daemon.exe") -Force

$hostSrc   = Join-Path $RepoRoot "src\host-native"
$hostBuild = Join-Path $hostSrc "build-release"
& cmake -S $hostSrc -B $hostBuild -A x64
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed." }
& cmake --build $hostBuild --config Release
if ($LASTEXITCODE -ne 0) { throw "CMake build failed." }

$exePath = Join-Path $hostBuild "Release\RAMBlockCacheHost.exe"
if (-not (Test-Path -LiteralPath $exePath)) { $exePath = Join-Path $hostBuild "RAMBlockCacheHost.exe" }
Copy-Item -LiteralPath $exePath -Destination (Join-Path $OutBundle "bin\RAMBlockCacheHost.exe") -Force

if (Test-Path -LiteralPath (Join-Path $hostBuild "shaders")) {
    Copy-Item -LiteralPath (Join-Path $hostBuild "shaders") -Destination (Join-Path $OutBundle "bin\shaders") -Recurse -Force
}
Copy-Item -LiteralPath (Join-Path $hostSrc "shaders") -Destination (Join-Path $OutBundle "bin\shaders_src") -Recurse -Force

$webDist = Join-Path $RepoRoot "src\ui\web\dist"
if (Test-Path -LiteralPath $webDist) {
    Copy-Item -LiteralPath $webDist -Destination (Join-Path $OutBundle "web") -Recurse -Force
}

$driverPayload = Join-Path $RepoRoot "build\output\driver"
if (Test-Path -LiteralPath $driverPayload) {
    Copy-Item -LiteralPath $driverPayload -Destination (Join-Path $OutBundle "driver") -Recurse -Force
}

if ($IncludeRedistributables) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest -Uri "https://go.microsoft.com/fwlink/p/?LinkId=2124703" `
                      -OutFile (Join-Path $OutBundle "setup\redist\MicrosoftEdgeWebview2Setup.exe") -UseBasicParsing
    Invoke-WebRequest -Uri "https://aka.ms/vs/17/release/vc_redist.x64.exe" `
                      -OutFile (Join-Path $OutBundle "setup\redist\vc_redist.x64.exe") -UseBasicParsing
}

$manifestLines = @("# RAMBlockCache V11.0 Offline Setup Bundle SHA-256 Manifest", "")
Get-ChildItem -LiteralPath $OutBundle -Recurse -File | Sort-Object FullName | ForEach-Object {
    $rel = $_.FullName.Substring($OutBundle.Length + 1) -replace '\\', '/'
    $hash = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifestLines += "$hash  $rel"
}
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllLines((Join-Path $OutBundle "SHA256SUMS.txt"), $manifestLines, $utf8NoBom)

Write-Host "[OK] Offline cross-machine installer bundle ready at: $OutBundle" -ForegroundColor Green
