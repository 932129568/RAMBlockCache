#Requires -Version 5.1
<#
.SYNOPSIS
    RAMBlockCache V11.0 Clean Uninstaller & Optional Driver Removal
#>
[CmdletBinding()]
param(
    [string]$InstallDir = "$env:ProgramFiles\RAMBlockCache",
    [switch]$RemoveDriver
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Continue'

Write-Host "[INFO] Stopping RAMBlockCache processes, tasks, and services..."
Unregister-ScheduledTask -TaskName "RAMBlockCacheBridge" -Confirm:$false -ErrorAction SilentlyContinue
Stop-Service -Name "RBCBridgeDaemon" -Force -ErrorAction SilentlyContinue
foreach ($procName in @("RAMBlockCacheHost", "rbc-bridge-daemon")) {
    Get-Process -Name $procName -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
}
Start-Sleep -Milliseconds 400

Remove-ItemProperty -Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run" -Name "RAMBlockCacheHost" -ErrorAction SilentlyContinue
Remove-Item -Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\RAMBlockCache" -Recurse -Force -ErrorAction SilentlyContinue

$startMenuDir = Join-Path $env:ProgramData "Microsoft\Windows\Start Menu\Programs\RAMBlockCache"
$desktopLnk   = Join-Path ([Environment]::GetFolderPath("CommonDesktopDirectory")) "RAMBlockCache V11.0.lnk"
Remove-Item -LiteralPath $startMenuDir -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath $desktopLnk -Force -ErrorAction SilentlyContinue

if ($RemoveDriver) {
    $inf = Get-ChildItem -LiteralPath (Join-Path $InstallDir "driver") -Filter "*.inf" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($inf) {
        Write-Host "[INFO] Removing kernel driver package via pnputil..."
        & pnputil.exe /delete-driver $inf.Name /uninstall /force
    }
}

if (Test-Path -LiteralPath $InstallDir) {
    Remove-Item -LiteralPath $InstallDir -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host "[OK] RAMBlockCache V11.0 has been uninstalled." -ForegroundColor Green
