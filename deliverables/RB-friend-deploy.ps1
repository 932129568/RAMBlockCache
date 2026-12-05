#Requires -RunAsAdministrator
<#
.SYNOPSIS
  RAMBlockCache Self-Signed Friend-PC Safe Deploy / Repair / Uninstall Script (338)
  Enforces:
    1. Zero .pfx private key leakage guard
    2. Secure Boot preflight (blocks 0xC0000428 boot failures)
    3. V11 (RAMBlockCache) / V12 (RAMBlockCacheFlt) strict mutual exclusion
    4. Dual-store certificate import (Root + TrustedPublisher)
    5. testsigning on + Windows Update repair
    6. Safe Write-Through (Flags=0) enforcement on friend PCs
#>
[CmdletBinding()]
param(
    [ValidateSet('Install', 'Repair', 'Uninstall')]
    [string]$Mode = 'Install',
    [ValidateSet('V11', 'V12')]
    [string]$Track = 'V11',
    [string]$CertPath = '',
    [string]$InfPath = ''
)

$ErrorActionPreference = 'Stop'
$Here = $PSScriptRoot

function Fail([string]$Msg) {
    Write-Host "[FAIL] $Msg" -ForegroundColor Red
    exit 1
}

# 1. Hard guard: never allow private key (.pfx/.p12) in distribution folder
$pfx = @(Get-ChildItem -LiteralPath $Here -Filter '*.pfx' -File -ErrorAction SilentlyContinue) +
       @(Get-ChildItem -LiteralPath $Here -Filter '*.p12' -File -ErrorAction SilentlyContinue)
if ($pfx.Count -gt 0) {
    Fail ("Private key file detected ({0}). Remove .pfx/.p12 immediately; only distribute .cer." -f $pfx[0].Name)
}

# 2. Check Secure Boot before modifying BCD or installing unsigned/self-signed driver
$sb = $false
try {
    $sb = [bool](Confirm-SecureBootUEFI)
} catch {
    $sb = $false
}
if ($Mode -ne 'Uninstall' -and $sb) {
    Fail 'Secure Boot is ENABLED. Disable Secure Boot in BIOS/UEFI first, otherwise testsigning will not load the driver (0xC0000428).'
}

$TargetSvc = if ($Track -eq 'V12') { 'RAMBlockCacheFlt' } else { 'RAMBlockCache' }
$OtherSvc  = if ($Track -eq 'V12') { 'RAMBlockCache' } else { 'RAMBlockCacheFlt' }

if ($Mode -eq 'Uninstall') {
    Write-Host "=== Uninstalling $TargetSvc ===" -ForegroundColor Cyan
    & sc.exe stop $TargetSvc | Out-Null
    & sc.exe delete $TargetSvc | Out-Null
    if ($InfPath -and (Test-Path -LiteralPath $InfPath)) {
        & pnputil.exe /delete-driver $InfPath /uninstall /force | Out-Null
    }
    Write-Host "[OK] Service $TargetSvc removed. Run 'bcdedit /set testsigning off' + reboot if no longer needed." -ForegroundColor Green
    exit 0
}

# 3. Hard V11/V12 mutual exclusion (337 §5.3)
$otherQuery = & sc.exe query $OtherSvc 2>&1
if ($LASTEXITCODE -eq 0) {
    Fail "Mutual exclusion violation: '$OtherSvc' is already installed. Uninstall '$OtherSvc' before installing '$TargetSvc'."
}

# 4. Resolve certificate (.cer) and import to BOTH Root and TrustedPublisher
if (-not $CertPath) {
    $CertPath = Join-Path $Here 'RAMBoostFS_Root.cer'
}
if (-not (Test-Path -LiteralPath $CertPath)) {
    Fail "Certificate not found: $CertPath"
}

Write-Host "=== Importing certificate to Root & TrustedPublisher ===" -ForegroundColor Cyan
& certutil.exe -addstore -f Root $CertPath | Out-Null
if ($LASTEXITCODE -ne 0) { Fail 'certutil Root import failed' }
& certutil.exe -addstore -f TrustedPublisher $CertPath | Out-Null
if ($LASTEXITCODE -ne 0) { Fail 'certutil TrustedPublisher import failed' }

# 5. Ensure testsigning on (and detect whether reboot is pending)
$bcdOut = (& bcdedit.exe /enum '{current}' 2>&1) -join "`n"
$testSigningOn = ($bcdOut -match 'testsigning\s+Yes')
if (-not $testSigningOn) {
    Write-Host "=== Enabling testsigning ===" -ForegroundColor Cyan
    & bcdedit.exe /set testsigning on | Out-Null
    if ($LASTEXITCODE -ne 0) { Fail 'bcdedit /set testsigning on failed' }
    Write-Host "[ACTION REQUIRED] testsigning enabled. Reboot Windows now, then re-run RB-friend-deploy.cmd -Mode $Mode -Track $Track" -ForegroundColor Yellow
    exit 0
}

if ($Mode -eq 'Repair') {
    Write-Host "[OK] Repair complete (Secure Boot OFF, certs imported, testsigning ON). Reboot if Windows Update reset testsigning." -ForegroundColor Green
    exit 0
}

# 6. Install driver via INF and verify RUNNING
if (-not $InfPath) {
    $defaultInf = if ($Track -eq 'V12') { 'RAMBlockCacheFlt.inf' } else { 'RAMBlockCache.inf' }
    $InfPath = Join-Path $Here $defaultInf
}
if (-not (Test-Path -LiteralPath $InfPath)) {
    Fail "INF not found: $InfPath"
}

Write-Host "=== Installing $TargetSvc via pnputil ===" -ForegroundColor Cyan
& pnputil.exe /add-driver $InfPath /install
if ($LASTEXITCODE -ne 0) { Fail "pnputil failed (exit $LASTEXITCODE)" }

# 7. Enforce safe Write-Through defaults on friend PCs (337 §4.5: Flags=0, SyncReadFill=1 for V11)
if ($Track -eq 'V11') {
    $pKey = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'
    $fKey = Join-Path $pKey 'Features'
    if (-not (Test-Path -LiteralPath $pKey)) { New-Item -Path $pKey -Force | Out-Null }
    if (-not (Test-Path -LiteralPath $fKey)) { New-Item -Path $fKey -Force | Out-Null }
    Set-ItemProperty -LiteralPath $fKey -Name 'Flags' -Value 0 -Type DWord
    Set-ItemProperty -LiteralPath $pKey -Name 'WriteBack' -Value 0 -Type DWord
    Set-ItemProperty -LiteralPath $pKey -Name 'CachePagingIo' -Value 0 -Type DWord
    Set-ItemProperty -LiteralPath $pKey -Name 'SyncReadFill' -Value 1 -Type DWord
    Write-Host "[OK] Enforced safe friend-PC profile: Write-Through (Flags=0), SyncReadFill=1." -ForegroundColor Green
}

$q = (& sc.exe query $TargetSvc 2>&1) -join "`n"
Write-Host $q
Write-Host "[OK] $TargetSvc deployment finished." -ForegroundColor Green
