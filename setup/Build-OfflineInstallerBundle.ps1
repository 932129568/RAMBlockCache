#Requires -Version 5.1
<#
.SYNOPSIS
    Builds a self-contained, zero-network cross-machine offline installer folder & ZIP.
#>
[CmdletBinding()]
param(
    # [FIX 2026-12-05] Was $MyInvocation.MyCommand.Path: that is null when this
    # script is started with `-File` from another script (the V11 delegate path in
    # build_setup.ps1), so the default evaluated to null and Split-Path threw.
    # $PSScriptRoot is always populated for a script file at param-default time.
    [string]$RepoRoot = (Resolve-Path -LiteralPath (Split-Path -Parent $PSScriptRoot)).Path,
    [switch]$IncludeRedistributables
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$sysCand = Join-Path $RepoRoot "dist\RAMBlockCache.sys"
$infPath = Join-Path $RepoRoot "src\driver\RAMBlockCache.inf"
foreach ($required in @($sysCand, $infPath)) {
    if (-not (Test-Path -LiteralPath $required -PathType Leaf)) {
        throw "Offline package requires the signed release payload: $required"
    }
}

$signature = Get-AuthenticodeSignature -LiteralPath $sysCand
if ($signature.Status -ne 'Valid' -or -not $signature.SignerCertificate) {
    throw "Offline package requires a valid driver signature: $($signature.Status) ($sysCand)"
}

$isPnpInf = (Get-Content -LiteralPath $infPath -Raw) -match '(?im)^\s*\[(Manufacturer|DefaultInstall)'
$setupExeCand = @(
    (Join-Path $RepoRoot "dist\ramboostsetup.exe"),
    (Join-Path $RepoRoot "src\setup\ramboostsetup.exe")
) | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
if (-not $isPnpInf -and -not $setupExeCand) {
    throw 'The non-PnP driver package requires the native setup engine.'
}

$OutBundle = Join-Path $RepoRoot "dist\RAMBlockCache_V11_0_Offline_Setup"
if (Test-Path -LiteralPath $OutBundle) {
    Remove-Item -LiteralPath $OutBundle -Recurse -Force
}
New-Item -ItemType Directory -Force -Path (Join-Path $OutBundle "bin") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $OutBundle "setup\redist") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $OutBundle "certs") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $OutBundle "scripts") | Out-Null

# Place OneClick wrappers at both root and setup\ so either entry works
foreach ($dstDir in @($OutBundle, (Join-Path $OutBundle "setup"))) {
    Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\OneClick_Install.cmd") -Destination (Join-Path $dstDir "OneClick_Install.cmd") -Force
    Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\OneClick_Uninstall.cmd") -Destination (Join-Path $dstDir "OneClick_Uninstall.cmd") -Force
}
Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\Install-RAMBlockCache.ps1") -Destination (Join-Path $OutBundle "setup\Install-RAMBlockCache.ps1") -Force

# [2026-12-05] User-facing install guide: plain-text Chinese .txt (openable in
# Notepad without mojibake), staged at root AND under setup\ (the guide documents
# both). Fail-closed: a bundle shipped without its install instructions is a
# defect, not a warning, so a missing source aborts the build.
$guideName = '安装说明.txt'
$guideSrc = Join-Path $RepoRoot ("setup\" + $guideName)
if (-not (Test-Path -LiteralPath $guideSrc)) {
    throw "Install guide missing: $guideSrc (the offline bundle must ship install instructions)."
}
Copy-Item -LiteralPath $guideSrc -Destination (Join-Path $OutBundle $guideName) -Force
Copy-Item -LiteralPath $guideSrc -Destination (Join-Path $OutBundle ("setup\" + $guideName)) -Force
Copy-Item -LiteralPath (Join-Path $RepoRoot "setup\Uninstall-RAMBlockCache.ps1") -Destination (Join-Path $OutBundle "setup\Uninstall-RAMBlockCache.ps1") -Force

$buildPs1 = Join-Path $RepoRoot "build\build.ps1"
$psExe = Get-Command pwsh.exe -ErrorAction SilentlyContinue
if (-not $psExe) { $psExe = "powershell.exe" }

Write-Host "[1/5] Building rbc-bridge-daemon.exe..."
& $psExe -NoProfile -ExecutionPolicy Bypass -File $buildPs1 -Target bridge-daemon
if ($LASTEXITCODE -ne 0) { throw "bridge-daemon build failed." }
Copy-Item -LiteralPath (Join-Path $RepoRoot "src\bridge-daemon\target\release\rbc-bridge-daemon.exe") `
          -Destination (Join-Path $OutBundle "bin\rbc-bridge-daemon.exe") -Force

Write-Host "[2/5] Building RAMBlockCacheHost.exe + shaders (no CMake required)..."
& $psExe -NoProfile -ExecutionPolicy Bypass -File $buildPs1 -Target host-native-v11
if ($LASTEXITCODE -ne 0) { throw "host-native-v11 build failed." }
Copy-Item -LiteralPath (Join-Path $RepoRoot "src\host-native\build\RAMBlockCacheHost.exe") `
          -Destination (Join-Path $OutBundle "bin\RAMBlockCacheHost.exe") -Force
$wv2BuiltDll = Join-Path $RepoRoot "src\host-native\build\WebView2Loader.dll"
if (Test-Path -LiteralPath $wv2BuiltDll) {
    Copy-Item -LiteralPath $wv2BuiltDll -Destination (Join-Path $OutBundle "bin\WebView2Loader.dll") -Force
}
if (Test-Path -LiteralPath (Join-Path $RepoRoot "src\host-native\build\shaders")) {
    Copy-Item -LiteralPath (Join-Path $RepoRoot "src\host-native\build\shaders") -Destination (Join-Path $OutBundle "bin\shaders") -Recurse -Force
}
Copy-Item -LiteralPath (Join-Path $RepoRoot "src\host-native\shaders") -Destination (Join-Path $OutBundle "bin\shaders_src") -Recurse -Force

Write-Host "[3/5] Building CLI tools & staging Web UI..."
& $psExe -NoProfile -ExecutionPolicy Bypass -File $buildPs1 -Target ctl
if ($LASTEXITCODE -ne 0) { throw "ctl build failed." }
foreach ($cli in @("src\ctl\ramboostctl.exe", "src\ctl\rbfeatctl.exe")) {
    $p = Join-Path $RepoRoot $cli
    if (Test-Path -LiteralPath $p) { Copy-Item -LiteralPath $p -Destination (Join-Path $OutBundle "bin") -Force }
}

$webDist = Join-Path $RepoRoot "src\ui\web\dist"
& $psExe -NoProfile -ExecutionPolicy Bypass -File $buildPs1 -Target web
if ($LASTEXITCODE -ne 0) { throw "web build failed." }
if (-not (Test-Path -LiteralPath (Join-Path $webDist "index.html") -PathType Leaf)) {
    throw "Web build did not produce index.html."
}
Copy-Item -LiteralPath $webDist -Destination (Join-Path $OutBundle "web") -Recurse -Force

Write-Host "[4/5] Staging kernel driver, root certificate & rollback scripts..."
New-Item -ItemType Directory -Force -Path (Join-Path $OutBundle "driver") | Out-Null
Copy-Item -LiteralPath $sysCand -Destination (Join-Path $OutBundle "driver\RAMBlockCache.sys") -Force
Copy-Item -LiteralPath $infPath -Destination (Join-Path $OutBundle "driver\RAMBlockCache.inf") -Force
if ($setupExeCand) {
    Copy-Item -LiteralPath $setupExeCand -Destination (Join-Path $OutBundle "driver\ramboostsetup.exe") -Force
}
$cerPath = Join-Path $RepoRoot "certs\RAMBoostFS-Root.cer"
if (Test-Path -LiteralPath $cerPath) {
    Copy-Item -LiteralPath $cerPath -Destination (Join-Path $OutBundle "certs\RAMBoostFS-Root.cer") -Force
}
foreach ($sc in @("offline_rollback.cmd", "boot_guard.ps1", "logon_disarm.ps1")) {
    $sp = Join-Path $RepoRoot "src\scripts\$sc"
    if (Test-Path -LiteralPath $sp) { Copy-Item -LiteralPath $sp -Destination (Join-Path $OutBundle "scripts\$sc") -Force }
}

Write-Host "[5/5] Staging redistributables & generating SHA256SUMS.txt..."
$localRedist = Join-Path $RepoRoot "setup\redist"
if (Test-Path -LiteralPath $localRedist) {
    # [2026-12-05 FIX] -LiteralPath 不支持通配符：写 "$localRedist\*" 会把 * 当字面字符
    # => 目录存在时反而报 "找不到路径 ...\redist\*"。改用 Get-ChildItem 枚举后逐个复制。
    # 此 bug 只在 setup\redist 非空时暴露（之前该目录不存在，Test-Path 直接跳过）。
    Get-ChildItem -LiteralPath $localRedist -File -Force |
        Copy-Item -Destination (Join-Path $OutBundle "setup\redist") -Force
}
if ($IncludeRedistributables) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $wv2 = Join-Path $OutBundle "setup\redist\MicrosoftEdgeWebview2Setup.exe"
    $vcr = Join-Path $OutBundle "setup\redist\vc_redist.x64.exe"
    if (-not (Test-Path -LiteralPath $wv2)) {
        Invoke-WebRequest -Uri "https://go.microsoft.com/fwlink/p/?LinkId=2124703" -OutFile $wv2 -UseBasicParsing -TimeoutSec 60
    }
    if (-not (Test-Path -LiteralPath $vcr)) {
        Invoke-WebRequest -Uri "https://aka.ms/vs/17/release/vc_redist.x64.exe" -OutFile $vcr -UseBasicParsing -TimeoutSec 60
    }
}

$manifestLines = @("# RAMBlockCache V11.0 Offline Setup Bundle SHA-256 Manifest", "")
Get-ChildItem -LiteralPath $OutBundle -Recurse -File | Sort-Object FullName | ForEach-Object {
    $rel = $_.FullName.Substring($OutBundle.Length + 1) -replace '\\', '/'
    $hash = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $manifestLines += "$hash  $rel"
}
$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllLines((Join-Path $OutBundle "SHA256SUMS.txt"), $manifestLines, $utf8NoBom)

$outZip = Join-Path $RepoRoot "dist\RAMBlockCache_V11_0_Offline_Setup.zip"
if (Test-Path -LiteralPath $outZip) { Remove-Item -LiteralPath $outZip -Force }
Compress-Archive -Path "$OutBundle\*" -DestinationPath $outZip -CompressionLevel Optimal

Write-Host "[OK] Offline cross-machine installer bundle ready:" -ForegroundColor Green
Write-Host "     Folder: $OutBundle"
Write-Host "     ZIP   : $outZip"
