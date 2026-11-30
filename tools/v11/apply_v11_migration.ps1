#Requires -Version 5.1
<#
.SYNOPSIS
    RAMBlockCache V11.0 Safe Override & Legacy Dead-Code Quarantine Script
#>
[CmdletBinding(SupportsShouldProcess=$true)]
param(
    [Parameter(Mandatory=$true)]
    [string]$RepoRoot,
    [string]$PackageRoot = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $RepoRoot)) {
    throw "RepoRoot does not exist: $RepoRoot"
}

$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$quarantineDir = Join-Path $RepoRoot "_legacy_quarantine_v10_$stamp"

$legacyTargets = @(
    "src/ui/controller/RAMBlockCache.Controller",
    "src/ui/web/bridge/server",
    "src/ui/web/src/components/LiquidGlassFilter.tsx",
    "src/ui/web/src/hooks/useLiquidWave.ts"
)

foreach ($rel in $legacyTargets) {
    $full = Join-Path $RepoRoot ($rel -replace '/', '\')
    if (Test-Path -LiteralPath $full) {
        $dest = Join-Path $quarantineDir ($rel -replace '/', '\')
        $destParent = Split-Path -Parent $dest
        if ($PSCmdlet.ShouldProcess($full, "Quarantine to $dest")) {
            New-Item -ItemType Directory -Force -Path $destParent | Out-Null
            Move-Item -LiteralPath $full -Destination $dest -Force
            Write-Host "[QUARANTINED] $rel -> $dest"
        }
    }
}

if (-not [string]::IsNullOrWhiteSpace($PackageRoot) -and (Test-Path -LiteralPath $PackageRoot)) {
    foreach ($sub in @("src", "setup", "tools", "INTEGRATION_ANCHORS.md", "ITERATION_10_CHANGELOG.md", "SHA256SUMS.txt")) {
        $srcItem = Join-Path $PackageRoot $sub
        if (Test-Path -LiteralPath $srcItem) {
            Copy-Item -LiteralPath $srcItem -Destination $RepoRoot -Recurse -Force
        }
    }
    Write-Host "[OK] Applied V11.0 override tree from $PackageRoot into $RepoRoot."
}

$pyVerifier = Join-Path $RepoRoot "tools\v11\verify_encoding_contracts.py"
$pyCmd = Get-Command python.exe -ErrorAction SilentlyContinue
if ($pyCmd -and (Test-Path -LiteralPath $pyVerifier)) {
    & $pyCmd $pyVerifier $RepoRoot
    if ($LASTEXITCODE -ne 0) {
        throw "Encoding contract verification failed!"
    }
}

Write-Host "[OK] V11.0 legacy quarantine & override complete. Next: run setup\OneClick_Install.cmd or follow INTEGRATION_ANCHORS.md."
