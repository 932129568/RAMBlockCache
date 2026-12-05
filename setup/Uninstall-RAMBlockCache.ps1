#Requires -Version 5.1
<#
.SYNOPSIS
    RAMBlockCache V11.0 Clean Uninstaller & Optional Driver Removal
#>
[CmdletBinding()]
param(
    [string]$InstallDir = "$env:ProgramFiles\RAMBlockCache",
    [switch]$RemoveDriver,
    [switch]$Silent
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Continue'

Write-Host "[INFO] Stopping RAMBlockCache processes, tasks, and services..."
foreach ($tName in @("RAMBlockCacheBridge", "RAMBoostBootGuard", "RAMBoostLogonDisarm")) {
    try {
        Unregister-ScheduledTask -TaskName $tName -Confirm:$false -ErrorAction Stop
    } catch {
        try {
            $svc = New-Object -ComObject Schedule.Service
            $svc.Connect()
            $svc.GetFolder("\").DeleteTask($tName, 0)
        } catch { }
    }
}
Stop-Service -Name "RBCBridgeDaemon" -Force -ErrorAction SilentlyContinue
foreach ($procName in @("RAMBlockCacheHost", "rbc-bridge-daemon")) {
    Get-Process -Name $procName -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
}
Start-Sleep -Milliseconds 400

Remove-ItemProperty -Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run" -Name "RAMBlockCacheHost" -ErrorAction SilentlyContinue
Remove-ItemProperty -Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run" -Name "RAMBlockCacheBridge" -ErrorAction SilentlyContinue
[Environment]::SetEnvironmentVariable("RBC_WEB_ROOT", $null, "Machine")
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
    Get-ChildItem -LiteralPath $InstallDir -Recurse -Force -ErrorAction SilentlyContinue | ForEach-Object {
        try { $_.Attributes = "Normal" } catch { }
    }
    Remove-Item -LiteralPath $InstallDir -Recurse -Force -ErrorAction SilentlyContinue
}

Write-Host "[OK] RAMBlockCache V11.0 has been uninstalled." -ForegroundColor Green
