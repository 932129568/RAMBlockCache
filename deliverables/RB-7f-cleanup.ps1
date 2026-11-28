#Requires -Version 5.1
<#
    RB-7f-cleanup.ps1  -- restore test-state after the 0x7F low-IO observation

    Purpose: undo the two side effects of the 11-28 23:08 test run:
      1) ramboostctl attach D  wrote Parameters\ResumeLetters = D
      2) -ArmFirst             wrote Parameters\FilterArmed   = 1

    This script is ELEVATING (control device + HKLM writes). One UAC only.
    It is IDEMPOTENT: detach when attached, set FilterArmed=0, no-op otherwise.
    It does NOT touch DeploySeq/Ack/FailCount/Flags/Verifier/UpperFilters.
    It does NOT reboot, deploy, sign, or commit.

    Exit: 0 = restored and verified / 4 = refused (not elevated) / 1 = verify failed
#>
[CmdletBinding()]
param(
    [switch]$NoElevate   # internal: set when the elevated child re-invokes us
)

$ErrorActionPreference = 'Stop'
$repoRoot = $PSScriptRoot
$ctl = Join-Path $repoRoot '..\src\ctl\ramboostctl.exe'
$svc = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'

function Test-Elevated {
    try {
        $id = [Security.Principal.WindowsIdentity]::GetCurrent()
        return (New-Object Security.Principal.WindowsPrincipal($id)).IsInRole(
            [Security.Principal.WindowsBuiltInRole]::Administrator)
    } catch { return $false }
}

if (-not (Test-Elevated) -and -not $NoElevate) {
    Write-Host "*** NOT ELEVATED *** requesting UAC (one prompt) ..."
    $self = $PSCommandPath
    $argList = @('-NoProfile','-ExecutionPolicy','Bypass','-File',"`"$self`"",'-NoElevate')
    $exe = 'C:\Program Files\PowerShell\7\pwsh.exe'
    if (-not (Test-Path -LiteralPath $exe)) { $exe = 'powershell.exe' }
    Start-Process -FilePath $exe -Verb RunAs -ArgumentList $argList | Out-Null
    exit 0
}
if (-not (Test-Elevated)) {
    Write-Host "[ABORT] still not elevated with -NoElevate set" -ForegroundColor Red
    exit 4
}

Write-Host "==== 0x7F test-state cleanup (elevated) ===="
Write-Host ""

# ---- 1) detach D if attached (idempotent) --------------------------------
$before = (& $ctl @('vols') 2>&1 | Out-String)
$dBefore = ($before -split "`r?`n" | Where-Object { $_ -match 'D:' }) -join ''
Write-Host ("D: before = {0}" -f $dBefore.Trim())

if ($dBefore -match 'accelerated|attached=1|bound=1') {
    $detachOut = (& $ctl @('detach','D') 2>&1 | Out-String)
    Write-Host ("detach D -> {0}" -f $detachOut.Trim())
} else {
    Write-Host "detach D: skipped (not attached)"
}

$after = (& $ctl @('vols') 2>&1 | Out-String)
$dAfter = ($after -split "`r?`n" | Where-Object { $_ -match 'D:' }) -join ''
Write-Host ("D: after  = {0}" -f $dAfter.Trim())

# ---- 2) restore FilterArmed=0 (idempotent) --------------------------------
$fBefore = (Get-ItemProperty -Path $svc -Name FilterArmed -ErrorAction SilentlyContinue).FilterArmed
if ("$fBefore" -ne '0') {
    Set-ItemProperty -Path $svc -Name FilterArmed -Value 0 -Type DWord
}
$fAfter = (Get-ItemProperty -Path $svc -Name FilterArmed -ErrorAction SilentlyContinue).FilterArmed
Write-Host ("FilterArmed {0} -> {1}" -f $fBefore, $fAfter)

# ---- 3) verify (fail-closed) ----------------------------------------------
Write-Host ""
Write-Host "---- verify ----"
$ok = $true
if ("$fAfter" -ne '0') { Write-Host "[FAIL] FilterArmed != 0"; $ok = $false }
else { Write-Host "[PASS] FilterArmed = 0" }

if ($dAfter -match 'accelerated|bound=1') { Write-Host "[FAIL] D: still attached"; $ok = $false }
else { Write-Host "[PASS] D: not attached" }

foreach ($n in 'DeploySeq','DeployAck','BootFailCount','WriteBack') {
    Write-Host ("  {0,-16} = {1}" -f $n, (Get-ItemProperty -Path $svc -Name $n -ErrorAction SilentlyContinue).$n)
}
Write-Host ("  Features\Flags = " + (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features' -ErrorAction SilentlyContinue).Flags)

if (-not $ok) { Write-Host "[FAIL] cleanup incomplete" -ForegroundColor Red; exit 1 }
Write-Host "[PASS] test-state restored. No reboot. No commit." -ForegroundColor Green
exit 0
