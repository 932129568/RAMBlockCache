#Requires -Version 5.1
<#
    RB-install-diag.ps1 -- READ-ONLY diagnosis for "installer: engine exit code 1"

    ramboostsetup.c has TEN paths that return 1. This reads the preconditions of
    every one of them, so ONE run on the failing machine identifies the cause.

    Reads only. Writes only its own output file. No registry write, no service
    change, no bcdedit call, no file copy, no driver touch.

    Uses PowerShell native cmdlets (Get-Service / CIM / registry provider) so it
    still works where security software blocks sc.exe / reg.exe / bcdedit.
#>
[CmdletBinding()]
param([string]$OutFile = (Join-Path $env:TEMP 'rb-install-diag.txt'))

$ErrorActionPreference = 'Continue'
$lines = New-Object System.Collections.Generic.List[string]
function W([string]$s = '') { $lines.Add($s); Write-Host $s }
function T([string]$name) { W ''; W ("=== $name ===") }

W '============================================================'
W ' RAMBlockCache install diagnosis - READ ONLY'
W (" time    : " + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
W (" machine : " + $env:COMPUTERNAME + " / " + $env:USERNAME)
W '============================================================'

# ---------------------------------------------------------------- 1 identity
T '1 WINDOWS / ELEVATION'
try {
  $os = Get-CimInstance Win32_OperatingSystem
  W ("  OS      : " + $os.Caption + " " + $os.Version + " (build " + $os.BuildNumber + ")")
} catch { W ("  OS      : unreadable - " + $_.Exception.Message) }
$id = [Security.Principal.WindowsIdentity]::GetCurrent()
$isAdmin = (New-Object Security.Principal.WindowsPrincipal($id)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
W ("  elevated: " + $isAdmin)

# ------------------------------------------------------------- 2 Secure Boot
T '2 SECURE BOOT  (if ENABLED a test-signed driver CANNOT load -> engine exit 1)'
$sbKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\SecureBoot\State'
try {
  if (Test-Path $sbKey) {
    $v = (Get-ItemProperty -Path $sbKey -Name UEFISecureBootEnabled -ErrorAction Stop).UEFISecureBootEnabled
    W ("  UEFISecureBootEnabled = " + $v + $(if ($v -eq 1) { '   <<< BLOCKER: Secure Boot ON' } else { '   (off - OK)' }))
  } else {
    W '  State key ABSENT (legacy BIOS / CSM) - OK to continue'
  }
} catch { W ("  unreadable: " + $_.Exception.Message) }

# ------------------------------------------------------------- 3 testsigning
T '3 TESTSIGNING  (must be ON for this driver)'
try {
  $so = (Get-ItemProperty -Path 'HKLM:\SYSTEM\CurrentControlSet\Control' -Name SystemStartOptions -ErrorAction Stop).SystemStartOptions
  if ($so -match 'TESTSIGNING') { W '  SystemStartOptions contains TESTSIGNING  -> ON (OK)' }
  else { W '  SystemStartOptions has NO TESTSIGNING  -> OFF (engine tries to set it; blocked bcdedit = exit 1)' }
  W ("  raw: " + $so)
} catch { W ("  SystemStartOptions unreadable: " + $_.Exception.Message) }

# --------------------------------------------------- 4 existing service/driver
T '4 EXISTING RAMBlockCache SERVICE / DRIVER  (live BOOT_START cannot be stopped)'
try {
  $svc = Get-Service -Name RAMBlockCache -ErrorAction SilentlyContinue
  if ($svc) { W ("  service : " + $svc.Status + " / StartType=" + $svc.StartType) }
  else { W '  service : ABSENT' }
} catch { W ("  service read failed: " + $_.Exception.Message) }
try {
  $drv = Get-CimInstance Win32_SystemDriver -Filter "Name='RAMBlockCache'" -ErrorAction SilentlyContinue
  if ($drv) { W ("  driver  : State=" + $drv.State + " Started=" + $drv.Started + " StartMode=" + $drv.StartMode + " Path=" + $drv.PathName) }
  else { W '  driver  : not present in CIM driver list' }
} catch { W ("  driver read failed: " + $_.Exception.Message) }
$sys = Join-Path $env:SystemRoot 'System32\drivers\RAMBlockCache.sys'
if (Test-Path $sys) {
  $f = Get-Item $sys
  $h = (Get-FileHash $sys -Algorithm SHA256).Hash.ToLower()
  W ("  file    : " + $f.Length + " B  mtime=" + $f.LastWriteTime.ToString('yyyy-MM-dd HH:mm') + "  sha=" + $h.Substring(0,16) + "...")
  try { W ("  sig     : " + (Get-AuthenticodeSignature -LiteralPath $sys).Status) } catch { W '  sig     : unreadable' }
} else { W '  file    : ABSENT in System32\drivers' }
try {
  $p = Get-ItemProperty -Path 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters' -ErrorAction Stop
  W ("  params  : FilterArmed=" + $p.FilterArmed + " DeploySeq=" + $p.DeploySeq + " DeployAck=" + $p.DeployAck + " BootFailCount=" + $p.BootFailCount)
} catch { W '  params  : Parameters key ABSENT' }

# ------------------------------------------------------------ 5 UpperFilters
T '5 VOLUME CLASS UpperFilters'
$cls = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{71a27cdd-812a-11d0-bec7-08002be2092f}'
try {
  $uf = (Get-ItemProperty -Path $cls -Name UpperFilters -ErrorAction Stop).UpperFilters
  W ("  UpperFilters = [" + ($uf -join ', ') + "]")
  if ($uf -contains 'RAMBlockCache') { W '  NOTE: reference present. If the driver cannot load -> 0x7B risk. offline_rollback.cmd exists for WinRE.' }
} catch { W ("  unreadable: " + $_.Exception.Message) }

# ------------------------------------------------------- 6 security software
T '6 SECURITY SOFTWARE  (blocks bcdedit / schtasks / driver write)'
foreach ($n in '360tray','ZhuDongFangYu','360Safe','QHSafeTray','MsMpEng') {
  $pr = Get-Process -Name $n -ErrorAction SilentlyContinue
  if ($pr) { W ("  " + $n + " : RUNNING  <<< may block bcdedit/schtasks") }
}
W '  (only running ones are listed)'

# ---------------------------------------------------------- 7 install dir
T '7 INSTALL DIR'
$inst = 'C:\Program Files\RAMBlockCache'
if (Test-Path $inst) {
  $files = Get-ChildItem $inst -File -ErrorAction SilentlyContinue
  W ("  " + $inst + " : " + $files.Count + " file(s)")
  $files | Select-Object -First 12 | ForEach-Object { W ("    " + $_.Name + "  " + $_.Length + " B") }
} else { W ("  " + $inst + " ABSENT") }

# ------------------------------------------------------------- 8 setup log
T '8 SETUP LOG  (authoritative record; last 80 lines)'
$logDir = Join-Path $env:ProgramData 'RAMBlockCache\logs'
if (Test-Path $logDir) {
  $log = Get-ChildItem $logDir -Filter 'setup-*.log' -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1
  if ($log) {
    W ("  newest: " + $log.FullName + "  (" + $log.Length + " B, " + $log.LastWriteTime.ToString('yyyy-MM-dd HH:mm') + ")")
    W '  ---------- begin log tail ----------'
    Get-Content -LiteralPath $log.FullName -Tail 80 -Encoding UTF8 | ForEach-Object { W ("  " + $_) }
    W '  ---------- end log tail ----------'
  } else { W '  no setup-*.log (engine never wrote one)' }
} else { W ("  " + $logDir + " ABSENT (engine never ran)") }

# ---------------------------------------------------------------- 9 verdict
T '9 VERDICT (automatic, from the readings above)'
$causes = New-Object System.Collections.Generic.List[string]
try {
  if ((Test-Path $sbKey) -and ((Get-ItemProperty -Path $sbKey -Name UEFISecureBootEnabled -ErrorAction SilentlyContinue).UEFISecureBootEnabled -eq 1)) {
    $causes.Add('Secure Boot is ON -> test-signed driver cannot load. Disable Secure Boot in BIOS/UEFI, then re-run. (engine aborts before any change)')
  }
} catch {}
try {
  $so2 = (Get-ItemProperty -Path 'HKLM:\SYSTEM\CurrentControlSet\Control' -Name SystemStartOptions -ErrorAction SilentlyContinue).SystemStartOptions
  if ($so2 -notmatch 'TESTSIGNING') {
    $causes.Add('testsigning is OFF. If security software blocks bcdedit the engine exits 1. Manual: admin cmd -> bcdedit /set testsigning on -> reboot -> install again.')
  }
} catch {}
foreach ($n in '360tray','ZhuDongFangYu','360Safe') {
  if (Get-Process -Name $n -ErrorAction SilentlyContinue) {
    $causes.Add("Security software ($n) is running - it commonly blocks bcdedit/schtasks. Exit it, re-run, re-enable after.")
    break
  }
}
$d = Get-CimInstance Win32_SystemDriver -Filter "Name='RAMBlockCache'" -ErrorAction SilentlyContinue
if ($d -and $d.State -eq 'Running') {
  $causes.Add('An OLD RAMBlockCache driver is RUNNING (BOOT_START). A live image cannot be replaced in-place; the engine should queue replace-on-reboot. If it instead aborted, stop it: sc stop RAMBlockCache, or reboot first, then re-run.')
}
if ($causes.Count -eq 0) {
  W '  No precondition above looks blocking. The setup log tail (section 8) holds the exact Fail() line - send it back.'
} else {
  $i = 0
  foreach ($c in $causes) { $i++; W ("  [" + $i + "] " + $c) }
}

W ''
W '============================================================'
W ' END - send this whole output back'
W '============================================================'

$text = ($lines -join "`r`n") + "`r`n"
try { [IO.File]::WriteAllText($OutFile, $text, (New-Object Text.UTF8Encoding($true))) } catch { }
Write-Host ''
Write-Host ("saved: " + $OutFile)
