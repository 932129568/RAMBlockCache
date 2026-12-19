$ErrorActionPreference = 'Stop'

# Load the recovery functions without invoking the runner or its machine adapters.
$tokens = $null
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile(
    (Join-Path $PSScriptRoot 'run_v12_readstage_ab.ps1'), [ref]$tokens, [ref]$errors)
if ($errors) { throw ($errors | Out-String) }
$names = @('Publish-Transaction', 'Get-RecoveryState', 'Assert-ActivationBaseline',
           'Remove-StoppedCandidate', 'Start-SecondArmBaseline', 'Restore-Transaction',
           'Invoke-Benchmark', 'Get-ReadTrialArguments')
foreach ($node in $ast.FindAll({
    param($item)
    $item -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $item.Name -in $names
}, $false)) {
    . ([scriptblock]::Create($node.Extent.Text))
}

function Assert-Test([bool]$Condition, [string]$Message) {
    if (-not $Condition) { throw $Message }
}

$temp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
$transactionRoot = Join-Path $temp ('rbc-recovery-test-' + [guid]::NewGuid().ToString('N'))
$pending = Join-Path $transactionRoot 'pending.json'
$activationPending = $pending
$sys = Join-Path $transactionRoot 'driver.sys'
$pnputil = 'fake-pnputil'
$ps = 'fake-powershell'
$diagnostic = 'fake-diagnostic.ps1'
$journal = [pscustomobject]@{
    schema = 1
    id = [guid]::NewGuid().ToString('N')
    originalOem = 'oem14.inf'
    profile = [pscustomobject]@{ EnableTelemetry = $null; EnableMaintenance = 0 }
    baseline = [pscustomobject]@{ sys = 'baseline-sys'; inf = 'baseline-inf'; cat = 'baseline-cat' }
    candidate = [pscustomobject]@{ sys = 'candidate-sys'; inf = 'candidate-inf'; cat = 'candidate-cat' }
}
$directory = Join-Path $transactionRoot $journal.id
$device = [pscustomobject]@{
    state = 'Running'
    profile = [pscustomobject]@{ EnableTelemetry = 1; EnableMaintenance = 0 }
    image = $journal.candidate.sys
    candidateOem = @('oem15.inf')
    manifestChanged = $false
    failStart = $true
    failRegistration = $false
    removeService = $false
    processInFlight = $false
}
$operations = [Collections.Generic.List[string]]::new()

function Get-VerifiedPackage([string]$Package) {
    if ((Split-Path -Leaf $Package) -eq 'baseline') { return $journal.baseline }
    if ($device.manifestChanged) { return $journal.baseline }
    $journal.candidate
}
function Get-CimInstance {
    if ($device.processInFlight) {
        [pscustomobject]@{ ProcessId = $PID + 1; CommandLine = $device.processInFlight }
    }
}
function Get-Driver {
    if ($device.state) {
        [pscustomobject]@{ State = $device.state; StartMode = 'Manual'; PathName = $sys }
    }
}
function Get-Hash { $device.image }
function Find-PublishedPackage([string]$InfHash) {
    if ($InfHash -eq $journal.baseline.inf) { return $journal.originalOem }
    $device.candidateOem
}
function Get-Profile { $device.profile }
function Set-Profile($Profile) {
    $operations.Add('profile')
    $device.profile = $Profile
}
function Stop-Filter {
    $operations.Add('stop')
    if ($device.state) { $device.state = 'Stopped' }
}
function Invoke-Checked([string]$Tool, [string[]]$Arguments) {
    if ($Tool -eq $ps) {
        Assert-Test ($Arguments[-1] -eq '-InstallOnly' -and $Arguments[6] -eq 'Baseline') 'Expected install without load.'
        Assert-Test ($device.candidateOem.Count -eq 0) 'Candidate still registered during baseline installation.'
        $operations.Add('register')
        if ($device.failRegistration) { throw 'Injected registration failure.' }
        $device.image = $journal.baseline.sys
        $device.state = 'Stopped'
        return
    }
    Assert-Test ($Tool -eq $pnputil -and ($Arguments -join ' ') -eq '/delete-driver oem15.inf /uninstall') 'Wrong driver deletion.'
    Assert-Test ($device.state -eq 'Stopped') 'Candidate deletion happened while the filter was running.'
    $operations.Add('delete')
    $device.candidateOem = @()
    if ($device.removeService) {
        $device.state = $null
        $device.image = $null
        $device.profile = [pscustomobject]@{ EnableTelemetry = $null; EnableMaintenance = $null }
    }
}
function Start-Filter([string]$Profile, [string]$Package, [string]$Hash) {
    Assert-Test ($Hash -eq $journal.baseline.sys) 'Wrong package selected.'
    if ($Profile -eq 'Telemetry') {
        Assert-Test ($device.state -eq 'Stopped' -and $device.image -eq $journal.baseline.sys -and
                     $device.profile.EnableTelemetry -eq 1) 'Baseline was loaded before verified registration and telemetry.'
        $operations.Add('load-telemetry')
    } else {
        Assert-Test ($Profile -eq 'Baseline') 'Wrong recovery profile.'
        $operations.Add('load')
    }
    if ($device.failStart) { throw 'Injected load failure.' }
    $device.image = $Hash
    $device.state = 'Running'
}
function Assert-Blocked([string]$Expected) {
    try {
        Restore-Transaction $journal
        throw 'Recovery unexpectedly succeeded.'
    } catch {
        if ($_.Exception.Message -notlike $Expected) { throw }
    }
    Assert-Test (Test-Path -LiteralPath $pending) 'Recovery lost its pending transaction.'
}

try {
    $null = New-Item -ItemType Directory -Path $directory
    Set-Content -LiteralPath $sys -Value 'fixture'
    Publish-Transaction $journal

    $device.candidateOem = @('oem15.inf', 'oem16.inf')
    Assert-Blocked 'Ambiguous Driver Store identity.'
    $device.candidateOem = @('oem15.inf')
    $device.image = 'foreign-sys'
    Assert-Blocked 'The installed SYS does not match*'
    $device.image = $journal.candidate.sys
    $device.manifestChanged = $true
    Assert-Blocked 'Recovery package changed*'
    $device.manifestChanged = $false
    $device.processInFlight = 'pnputil.exe /delete-driver oem15.inf /uninstall'
    Assert-Blocked 'A driver change or benchmark is still in flight*'
    $device.processInFlight = '"C:\Python\python.exe" "C:\tests\v12_read_benchmark.py" "run" "C:\fixtures\test.bin"'
    Assert-Blocked 'A driver change or benchmark is still in flight*'
    $device.processInFlight = $false
    Assert-Test ($operations.Count -eq 0) 'A blocked recovery changed the driver.'

    Assert-Blocked 'Injected load failure.'
    Assert-Test (($operations -join ',') -eq 'stop,delete,profile,load') 'Unexpected failed recovery sequence.'
    Assert-Test ($device.candidateOem.Count -eq 0) 'Candidate was not deleted.'
    $device.failStart = $false
    Restore-Transaction $journal
    Assert-Test (@($operations | Where-Object { $_ -eq 'delete' }).Count -eq 1) 'Retry deleted the candidate again.'
    Assert-Test (-not (Test-Path -LiteralPath $pending)) 'Verified recovery kept the transaction pending.'
    Assert-Test (Test-Path -LiteralPath (Join-Path $directory 'restored.json')) 'Missing completion record.'
    Assert-Test ($null -eq $device.profile.EnableTelemetry -and $device.profile.EnableMaintenance -eq 0) 'Profile presence changed.'

    $activation = [pscustomobject]@{
        schema = 1
        id = [guid]::NewGuid().ToString('N')
        originalOem = 'oem13.inf'
        baseline = [pscustomobject]@{ sys = 'previous-sys'; inf = 'previous-inf'; cat = 'previous-cat' }
        candidate = $journal.baseline
    }
    Publish-Transaction $activation
    $device.candidateOem = @('oem14.inf')
    Assert-Test ((Assert-ActivationBaseline $journal.baseline) -eq $activation.id) 'Current activation was not accepted.'

    $pending = Join-Path $transactionRoot 'pending-comparison.json'
    $directory = Join-Path $transactionRoot ([guid]::NewGuid().ToString('N'))
    $journal.id = Split-Path -Leaf $directory
    $journal | Add-Member -NotePropertyName activationId -NotePropertyValue $activation.id
    $null = New-Item -ItemType Directory -Path $directory
    $device.image = $journal.candidate.sys
    $device.candidateOem = @('oem15.inf')
    Publish-Transaction $journal
    $activationBytes = [IO.File]::ReadAllText($activationPending)
    $activation.id = [guid]::NewGuid().ToString('N')
    ($activation | ConvertTo-Json -Depth 5) | Set-Content -LiteralPath $activationPending -Encoding UTF8
    $priorOps = $operations.Count
    Assert-Blocked 'The prior activation record cannot be verified.'
    Assert-Test ($priorOps -eq $operations.Count) 'A mismatched activation allowed a machine change.'
    [IO.File]::WriteAllText($activationPending, $activationBytes)
    Restore-Transaction $journal
    Assert-Test (-not (Test-Path -LiteralPath $pending)) 'Temporary comparison remained pending.'
    Assert-Test ([IO.File]::ReadAllText($activationPending) -ceq $activationBytes) 'Comparison changed the activation record.'
    Assert-Test (Test-Path -LiteralPath (Join-Path $directory 'restored.json')) 'Missing child comparison restore record.'

    foreach ($originalTelemetry in @($null, 0)) {
        $journal.id = [guid]::NewGuid().ToString('N')
        $directory = Join-Path $transactionRoot $journal.id
        $null = New-Item -ItemType Directory -Path $directory
        $journal.profile = [pscustomobject]@{ EnableTelemetry = $originalTelemetry; EnableMaintenance = 0 }
        $device.image = $journal.candidate.sys
        $device.state = 'Running'
        $device.candidateOem = @('oem15.inf')
        $device.removeService = $true
        Publish-Transaction $journal
        $operations.Clear()
        if ($null -eq $originalTelemetry) {
            $device.failRegistration = $true
            try {
                Start-SecondArmBaseline $journal (Join-Path $directory 'baseline')
                throw 'The second arm ignored registration failure.'
            } catch {
                if ($_.Exception.Message -ne 'Injected registration failure.') { throw }
            }
            Assert-Test (($operations -join ',') -eq 'stop,delete,profile,register') 'Failed registration permitted a load.'
            Assert-Test (Test-Path -LiteralPath $pending) 'Failed registration removed the recovery record.'
        } else {
            $device.failRegistration = $false
            Start-SecondArmBaseline $journal (Join-Path $directory 'baseline')
            Assert-Test (($operations -join ',') -eq 'stop,delete,profile,register,profile,load-telemetry') 'Incorrect second-arm order.'
            Assert-Test ($device.profile.EnableMaintenance -eq 0) 'Second arm changed the maintenance profile.'
        }
        Restore-Transaction $journal
        Assert-Test ($originalTelemetry -ceq $device.profile.EnableTelemetry) 'Reverse comparison lost the original telemetry profile.'
        Assert-Test ([IO.File]::ReadAllText($activationPending) -ceq $activationBytes) 'Reverse comparison changed the activation record.'
    }
    Write-Host 'Candidate-first recovery passed: missing service registration, rejected registration and profile presence.'

    $python = (Get-Command python.exe -CommandType Application | Select-Object -First 1).Source
    $reader = Join-Path $directory 'mock reader.py'
    $resultDir = $directory
    $reference = Join-Path $directory 'source file.bin'
    $FreshSource = $reference
    $arguments = @(Get-ReadTrialArguments 'baseline-4k' 'old.bin')
    Assert-Test ($arguments.Count -eq 4 -and $arguments[1] -eq (Join-Path $directory 'baseline-4k.bin') -and
        $arguments[2] -eq '--fresh-from' -and $arguments[3] -eq $reference) 'Wrong same-process fixture arguments.'
    $FreshSource = $null
    $arguments = @(Get-ReadTrialArguments 'baseline-4k' $reference)
    Assert-Test ($arguments.Count -eq 2 -and $arguments[1] -eq $reference) 'Existing-fixture entry point changed.'
    $CaseTimeoutSeconds = 1
    @'
import json
import sys
import time

if sys.argv[1] == "wait":
    time.sleep(60)
else:
    print(json.dumps(sys.argv[1:]))
'@ | Set-Content -LiteralPath $reader -Encoding ASCII
    $response = Invoke-Benchmark 'success' @('a b', 'c\') | ConvertFrom-Json
    Assert-Test ($response[0] -eq 'a b' -and $response[1] -eq 'c\') 'Benchmark lost arguments.'
    try {
        Invoke-Benchmark 'timeout' @('wait')
        throw 'The stalled benchmark was not stopped.'
    } catch {
        if ($_.Exception.Message -notlike 'Benchmark timeout timed out after 1 seconds.*') { throw }
    }
    Write-Host 'V12 recovery passed: ambiguous OEM, unknown image, changed package, active tool, and restart after failed load.'
    Write-Host 'Temporary comparison recovery passed: prior activation identity and protected record retained.'
    Write-Host 'V12 benchmark watchdog passed: exact arguments, valid output, owned stalled process stopped.'
} finally {
    if (Test-Path -LiteralPath $transactionRoot -PathType Container) {
        $resolved = (Resolve-Path -LiteralPath $transactionRoot).Path
        if ((Split-Path -Parent $resolved) -ne $temp -or
            (Split-Path -Leaf $resolved) -notmatch '^rbc-recovery-test-[a-f0-9]{32}$') {
            throw 'Unexpected fixture path.'
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
