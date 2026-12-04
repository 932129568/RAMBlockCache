# RB bridge keeper (runs as SYSTEM from scheduled task).
# V11.0: launches native Rust rbc-bridge-daemon.exe (or cargo run fallback),
# resolving RepoRoot dynamically without hardcoded user paths.

$ErrorActionPreference = 'Stop'
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = Split-Path -Parent (Split-Path -Parent $scriptDir)
$daemonExe = Join-Path $root 'src\bridge-daemon\target\release\rbc-bridge-daemon.exe'
$cargoToml = Join-Path $root 'src\bridge-daemon\Cargo.toml'
$webDist = Join-Path $root 'src\ui\web\dist'
$logd = 'C:\ProgramData\rb-bridge'
if (-not (Test-Path -LiteralPath $logd)) { New-Item -ItemType Directory -Force -Path $logd | Out-Null }
$log = Join-Path $logd 'keeper.log'

function W($m) { Add-Content -Path $log -Value ("[{0}] {1}" -f (Get-Date -Format 'HH:mm:ss'), $m) }

$hasExe = Test-Path -LiteralPath $daemonExe
$hasCargo = (Test-Path -LiteralPath $cargoToml) -and [bool](Get-Command cargo -ErrorAction SilentlyContinue)
W "keeper start; pid=$PID exe=$hasExe cargo=$hasCargo root=$root"

if (-not $hasExe -and -not $hasCargo) {
    W 'FATAL: neither rbc-bridge-daemon.exe nor cargo+Cargo.toml found; keeper exiting'
    exit 1
}

$mutexName = 'Global\RAMBlockCacheBridgeKeeper'
$mutex = New-Object System.Threading.Mutex($false, $mutexName)
$haveLock = $false
try { $haveLock = $mutex.WaitOne(0, $false) } catch [System.Threading.AbandonedMutexException] { $haveLock = $true }
if (-not $haveLock) {
    W "another keeper owns $mutexName; this instance exits"
    exit 0
}

$runLog = Join-Path $logd 'bridge-run.log'
if (Test-Path -LiteralPath $webDist) { $env:RBC_WEB_ROOT = $webDist }

while ($true) {
    $busy = $false
    try {
        $busy = [bool](Get-NetTCPConnection -LocalPort 5199 -State Listen -ErrorAction SilentlyContinue)
    } catch { $busy = $false }
    if (-not $busy) {
        try {
            if (Test-Path -LiteralPath $daemonExe) {
                & $daemonExe >> $runLog 2>&1
            } else {
                & cargo run --manifest-path $cargoToml --release >> $runLog 2>&1
            }
            W "bridge-daemon exited code=$LASTEXITCODE"
        } catch {
            W ("bridge-daemon launch failed: " + $_.Exception.Message)
        }
    }
    Start-Sleep -Seconds 5
}
