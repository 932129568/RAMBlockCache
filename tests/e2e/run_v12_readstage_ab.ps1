[CmdletBinding(DefaultParameterSetName='Compare')]
param(
    [Parameter(Mandatory,ParameterSetName='Compare')][string]$BaselinePackage,
    [Parameter(Mandatory,ParameterSetName='Compare')][string]$CandidatePackage,
    [Parameter(Mandatory,ParameterSetName='Compare')][string]$Fixtures,
    [Parameter(ParameterSetName='Compare')][string]$FreshSource,
    [Parameter(Mandatory,ParameterSetName='Compare')][string]$Python,
    [Parameter(Mandatory,ParameterSetName='Compare')][string]$PoolMon,
    [Parameter(ParameterSetName='Compare')][switch]$CheckPartialMiss,
    [Parameter(ParameterSetName='Compare')][switch]$CheckConcurrentReads,
    [Parameter(ParameterSetName='Compare')][switch]$CheckBypassIo,
    [Parameter(ParameterSetName='Compare')][switch]$CheckMetadataQueries,
    [Parameter(ParameterSetName='Compare')][switch]$ObserveAdmission,
    [Parameter(ParameterSetName='Compare')][switch]$CandidateFirst,
    [Parameter(ParameterSetName='Compare')][string]$KnownHitFixture,
    [Parameter(ParameterSetName='Compare')][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$KnownHitSha256,
    [Parameter(ParameterSetName='Compare')][switch]$RepeatKnownHit,
    [Parameter(ParameterSetName='Compare')][switch]$AgainstCurrentCandidate,
    [Parameter(ParameterSetName='Compare')][switch]$SwitchCandidate,
    [Parameter(ParameterSetName='Compare')][ValidateRange(1,3600)][int]$CaseTimeoutSeconds = 180,
    [Parameter(ParameterSetName='Compare')][switch]$Run,
    [Parameter(Mandatory,ParameterSetName='Recover')][switch]$Recover,
    [Parameter(Mandatory,ParameterSetName='Status')][switch]$RecoveryStatus
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$diagnostic = Join-Path $repo 'deliverables\RB-diag-v12.ps1'
$reader = Join-Path $PSScriptRoot 'v12_read_benchmark.py'
$system = Join-Path $env:SystemRoot 'System32'
$ps = Join-Path $system 'WindowsPowerShell\v1.0\powershell.exe'
$fltmc = Join-Path $system 'fltmc.exe'
$pnputil = Join-Path $system 'pnputil.exe'
$class = '{b86dff51-a31e-4bac-b3cf-e8cfe75c9fc2}'
$service = 'RAMBlockCacheFlt'
$sys = Join-Path $system "drivers\$service.sys"
$serviceKey = "HKLM:\SYSTEM\CurrentControlSet\Services\$service"
$transactionRoot = Join-Path ([Environment]::GetFolderPath('CommonApplicationData')) 'RAMBlockCache-V12-AB'
$pending = Join-Path $transactionRoot 'pending.json'
$activationPending = $pending
$comparisonPending = Join-Path $transactionRoot 'pending-comparison.json'
$profileNames = @('EnableTelemetry', 'EnableMaintenance')

function Get-Hash([string]$Path) {
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Invoke-Checked([string]$Tool, [string[]]$ToolArguments) {
    $output = & $Tool @ToolArguments
    if ($LASTEXITCODE -ne 0) {
        $output | Out-Host
        throw "$(Split-Path -Leaf $Tool) returned $LASTEXITCODE."
    }
    $output
}

function Invoke-Benchmark([string]$Case, [string[]]$Arguments) {
    $outputPath = Join-Path $resultDir "$Case.stdout"
    $errorPath = Join-Path $resultDir "$Case.stderr"
    $quoted = foreach ($argument in @($reader) + $Arguments) {
        if ($argument.Contains('"')) { throw 'Unexpected quote in benchmark argument.' }
        '"' + ($argument -replace '(\\+)$', '$1$1') + '"'
    }
    $start = [Diagnostics.ProcessStartInfo]::new($Python, ($quoted -join ' '))
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = [Text.Encoding]::UTF8
    $start.StandardErrorEncoding = [Text.Encoding]::UTF8
    $start.EnvironmentVariables['PYTHONIOENCODING'] = 'utf-8'
    $process = [Diagnostics.Process]::Start($start)
    try {
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (-not $process.WaitForExit($CaseTimeoutSeconds * 1000)) {
            try {
                if (-not $process.HasExited) { $process.Kill() }
            } catch {
                if (-not $process.HasExited) { throw }
            }
            if (-not $process.WaitForExit(10000)) {
                throw "Benchmark $Case timed out and is still draining I/O (PID $($process.Id))."
            }
            throw "Benchmark $Case timed out after $CaseTimeoutSeconds seconds."
        }
        if (-not [Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout, $stderr), 10000)) {
            throw "Benchmark $Case exited, but its output streams are still open."
        }
        $output = $stdout.Result
        $errors = $stderr.Result
        Set-Content -LiteralPath $outputPath -Value $output -Encoding UTF8
        Set-Content -LiteralPath $errorPath -Value $errors -Encoding UTF8
        if ($process.ExitCode -ne 0) {
            $errors | Out-Host
            throw "Benchmark $Case returned $($process.ExitCode)."
        }
        $output
    } finally {
        $process.Dispose()
    }
}

function Find-PublishedPackage([string]$InfHash) {
    $output = Invoke-Checked $pnputil @('/enum-drivers', '/class', $class)
    $names = [regex]::Matches(($output -join "`n"), '(?im):\s*(oem[0-9]+\.inf)\s*$')
    foreach ($entry in $names) {
        $name = $entry.Groups[1].Value
        if ((Get-Hash (Join-Path $env:SystemRoot "INF\$name")) -ieq $InfHash) { $name }
    }
}

function Get-Driver {
    Get-CimInstance Win32_SystemDriver -Filter "Name='$service'"
}

function Get-Profile {
    $values = @{}
    $key = Get-Item -LiteralPath $serviceKey -ErrorAction SilentlyContinue
    try {
        foreach ($name in $profileNames) {
            if ($key -and $key.GetValueNames() -contains $name) {
                if ($key.GetValueKind($name) -ne [Microsoft.Win32.RegistryValueKind]::DWord) {
                    throw "Expected a DWORD for $name."
                }
                $values[$name] = [int]$key.GetValue($name)
            } else {
                $values[$name] = $null
            }
        }
        [pscustomobject]$values
    } finally {
        if ($key) { $key.Dispose() }
    }
}

function Set-Profile($Profile) {
    $key = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("SYSTEM\CurrentControlSet\Services\$service", $true)
    if (-not $key) { return }
    try {
        foreach ($name in $profileNames) {
            if ($null -eq $Profile.$name) { $key.DeleteValue($name, $false) }
            else { $key.SetValue($name, [int]$Profile.$name, [Microsoft.Win32.RegistryValueKind]::DWord) }
        }
    } finally {
        $key.Dispose()
    }
}

function Assert-Elevated {
    $principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw 'Driver changes require one elevated session in the snapshot-backed guest.'
    }
}

function Open-TransactionLock {
    $admins = [Security.Principal.SecurityIdentifier]::new('S-1-5-32-544')
    $systemAccount = [Security.Principal.SecurityIdentifier]::new('S-1-5-18')
    $users = [Security.Principal.SecurityIdentifier]::new('S-1-5-32-545')
    $folder = [IO.DirectoryInfo]::new($transactionRoot)
    if (-not $folder.Exists) {
        $security = [Security.AccessControl.DirectorySecurity]::new()
        $security.SetOwner($admins)
        $security.SetAccessRuleProtection($true, $false)
        foreach ($account in $admins, $systemAccount, $users) {
            $rights = if ($account -eq $users) { 'ReadAndExecute' } else { 'FullControl' }
            $rule = [Security.AccessControl.FileSystemAccessRule]::new(
                $account, $rights, 'ContainerInherit,ObjectInherit', 'None', 'Allow')
            $security.AddAccessRule($rule)
        }
        if ($PSVersionTable.PSEdition -eq 'Desktop') { $folder.Create($security) }
        else { [IO.FileSystemAclExtensions]::Create($folder, $security) }
        $folder.Refresh()
    }
    $acl = Get-Acl -LiteralPath $folder.FullName
    if (($folder.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        -not $acl.AreAccessRulesProtected -or $acl.GetOwner([Security.Principal.SecurityIdentifier]) -ne $admins) {
        throw 'Unsafe transaction directory.'
    }
    foreach ($rule in $acl.GetAccessRules($true, $true, [Security.Principal.SecurityIdentifier])) {
        $identity = $rule.IdentityReference
        if (($identity -ne $admins -and $identity -ne $systemAccount -and $identity -ne $users) -or
            ($identity -eq $users -and ($rule.FileSystemRights -band -bnot [int](
                [Security.AccessControl.FileSystemRights]'ReadAndExecute,Synchronize')))) {
            throw 'The transaction directory has unexpected access rules.'
        }
    }
    [IO.File]::Open((Join-Path $transactionRoot 'lock'), 'OpenOrCreate', 'ReadWrite', 'None')
}

function Publish-Transaction($Journal) {
    $temporary = Join-Path $transactionRoot "$($Journal.id).tmp"
    $bytes = [Text.Encoding]::UTF8.GetBytes(($Journal | ConvertTo-Json -Depth 5))
    $file = [IO.File]::Open($temporary, 'CreateNew', 'Write', 'None')
    try {
        $file.Write($bytes, 0, $bytes.Length)
        $file.Flush($true)
    } finally {
        $file.Dispose()
    }
    [IO.File]::Move($temporary, $pending)
}

function Assert-Loaded([string]$ExpectedHash) {
    if ((Get-Driver).State -ne 'Running' -or (Get-Hash $sys) -ine $ExpectedHash) {
        throw 'Running driver does not match the requested package.'
    }
}

function Stop-Filter {
    $state = (Get-Driver).State
    if ($state -eq 'Running') { Invoke-Checked $fltmc @('unload', $service) | Out-Host }
    elseif ($state -and $state -ne 'Stopped') { throw "Unexpected filter state: $state" }
    $filters = Invoke-Checked $fltmc @('filters')
    if ((Get-Driver).State -eq 'Running' -or $filters -match "^\s*$service\s") {
        throw 'Filter is still present after unload.'
    }
}

function Start-Filter([string]$Profile, [string]$Package, [string]$ExpectedHash) {
    Invoke-Checked $ps @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $diagnostic,
                         '-Profile', $Profile, '-PackageDir', $Package) | Out-Host
    Assert-Loaded $ExpectedHash
}

function Get-VerifiedPackage([string]$Package) {
    Invoke-Checked $ps @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $diagnostic,
        '-Profile', 'Baseline', '-StageOnly', '-PackageDir', $Package) | Out-Host
    Get-Content -LiteralPath (Join-Path $Package 'package.json') -Raw | ConvertFrom-Json
}

function Copy-TestPackage([string]$Source, [string]$Destination) {
    $null = New-Item -ItemType Directory -Path $Destination
    foreach ($name in 'package.json', "$service.sys", "$service.inf", "$service.cat") {
        Copy-Item -LiteralPath (Join-Path $Source $name) -Destination $Destination
    }
    Get-VerifiedPackage $Destination
}

function Get-RecoveryState($Journal) {
    $driver = Get-Driver
    $installed = if (Test-Path -LiteralPath $sys) { Get-Hash $sys } else { $null }
    $profile = Get-Profile
    $old = @(Find-PublishedPackage $Journal.baseline.inf)
    $new = @(Find-PublishedPackage $Journal.candidate.inf)
    $conflict = if ($old.Count -gt 1 -or $new.Count -gt 1 -or $new -contains $Journal.originalOem) {
        'Ambiguous Driver Store identity.'
    } elseif ($installed -and $installed -notin @($Journal.baseline.sys, $Journal.candidate.sys)) {
        'The installed SYS does not match either test package.'
    } elseif ($driver -and ($driver.State -notin @('Running', 'Stopped') -or
            $driver.StartMode -ne 'Manual' -or $driver.PathName -ine $sys -or -not $installed)) {
        'Unexpected registered service state or image path.'
    } elseif ($profile.EnableTelemetry -notin @($null, 0, 1) -or
            $profile.EnableMaintenance -notin @($null, 0)) {
        'The filter profile changed outside the test.'
    } elseif ($installed -ieq $Journal.candidate.sys -and $new.Count -eq 0 -and $driver.State -eq 'Running') {
        'The candidate is running without its published package.'
    }
    [pscustomobject]@{
        state = $driver.State
        installedHash = $installed
        profile = $profile
        baselineOem = $old
        candidateOem = $new
        conflict = $conflict
    }
}

function Assert-ActivationBaseline($Baseline) {
    if (-not (Test-Path -LiteralPath $activationPending -PathType Leaf)) {
        throw '-AgainstCurrentCandidate requires an existing activation record.'
    }
    $activation = Get-Content -LiteralPath $activationPending -Raw | ConvertFrom-Json
    if ($activation.schema -ne 1 -or $activation.id -notmatch '^[a-f0-9]{32}$') {
        throw 'Invalid activation record.'
    }
    foreach ($name in 'sys', 'cat', 'inf') {
        if ($activation.candidate.$name -cne $Baseline.$name) {
            throw 'Baseline must match the existing activation candidate.'
        }
    }
    $active = Get-RecoveryState $activation
    if ($active.conflict -or $active.state -ne 'Running' -or $active.candidateOem.Count -ne 1 -or
        $active.installedHash -ine $Baseline.sys) {
        throw 'The prior candidate is not the verified running image.'
    }
    $activation.id
}

function Remove-StoppedCandidate($Journal) {
    $state = Get-RecoveryState $Journal
    if ($state.conflict) { throw $state.conflict }
    if ($state.state -eq 'Running') { throw 'Stop the filter before removing the candidate.' }
    if ($state.candidateOem.Count -eq 1) {
        Invoke-Checked $pnputil @('/delete-driver', $state.candidateOem[0], '/uninstall') | Out-Host
    }
}

function Start-SecondArmBaseline($Journal, [string]$Package) {
    Stop-Filter
    Remove-StoppedCandidate $Journal
    Set-Profile $Journal.profile
    Invoke-Checked $ps @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $diagnostic,
        '-Profile', 'Baseline', '-PackageDir', $Package, '-InstallOnly') | Out-Host
    $state = Get-RecoveryState $Journal
    if ($state.conflict -or $state.state -ne 'Stopped' -or $state.installedHash -ine $Journal.baseline.sys -or
        $state.baselineOem.Count -ne 1 -or $state.candidateOem.Count -ne 0) {
        throw 'Baseline is not verified and stopped for the second arm.'
    }
    Set-Profile ([pscustomobject]@{ EnableTelemetry = 1; EnableMaintenance = $Journal.profile.EnableMaintenance })
    Start-Filter 'Telemetry' $Package $Journal.baseline.sys
}

function Restore-Transaction($Journal) {
    if ($Journal.schema -ne 1 -or $Journal.id -notmatch '^[a-f0-9]{32}$' -or
        $Journal.originalOem -notmatch '^oem[0-9]+\.inf$' -or
        $Journal.profile.EnableTelemetry -notin @($null, 0) -or
        $Journal.profile.EnableMaintenance -notin @($null, 0)) {
        throw 'Invalid transaction record.'
    }
    if ($Journal.activationId) {
        $activation = Get-Content -LiteralPath $activationPending -Raw | ConvertFrom-Json
        if ($activation.schema -ne 1 -or $activation.id -cne $Journal.activationId -or
            $activation.id -notmatch '^[a-f0-9]{32}$') {
            throw 'The prior activation record cannot be verified.'
        }
        foreach ($name in 'sys', 'cat', 'inf') {
            if ($activation.candidate.$name -cne $Journal.baseline.$name) {
                throw 'Recovery baseline differs from the prior activation candidate.'
            }
        }
    }
    $directory = Join-Path $transactionRoot $Journal.id
    $base = Join-Path $directory 'baseline'
    foreach ($side in 'baseline', 'candidate') {
        $manifest = Get-VerifiedPackage (Join-Path $directory $side)
        foreach ($name in 'sys', 'cat', 'inf') {
            if ($manifest.$name -cne $Journal.$side.$name) { throw "Recovery package changed: $side/$name." }
        }
    }
    # A child launched by a terminated test process can finish after the run lock is released.
    if (Get-CimInstance Win32_Process -Filter "Name='pnputil.exe' OR Name='fltmc.exe' OR Name='powershell.exe' OR CommandLine LIKE '%v12_read_benchmark.py%'" |
        Where-Object { $_.ProcessId -ne $PID -and $_.CommandLine -match
            'RB-diag-v12\.ps1|\bpnputil(?:\.exe)?"?\s+/(?:add-driver|delete-driver)|\bfltmc(?:\.exe)?"?\s+(?:unload|load)\s+RAMBlockCacheFlt\b|v12_read_benchmark\.py"?\s+"?run\b' }) {
        throw 'A driver change or benchmark is still in flight. The pending transaction has been retained.'
    }

    $current = Get-RecoveryState $Journal
    if ($current.conflict) { throw $current.conflict }
    Stop-Filter
    Remove-StoppedCandidate $Journal
    Set-Profile $Journal.profile
    Start-Filter 'Baseline' $base $Journal.baseline.sys
    Set-Profile $Journal.profile
    $verified = Get-RecoveryState $Journal
    if ($verified.conflict -or $verified.state -ne 'Running' -or $verified.candidateOem.Count -ne 0 -or
        $verified.baselineOem.Count -ne 1 -or $verified.installedHash -ine $Journal.baseline.sys -or
        $verified.profile.EnableTelemetry -ne $Journal.profile.EnableTelemetry -or
        $verified.profile.EnableMaintenance -ne $Journal.profile.EnableMaintenance) {
        throw 'Baseline restoration could not be verified. The transaction remains pending.'
    }
    [IO.File]::Move($pending, (Join-Path $directory 'restored.json'))
    Write-Host 'Exact baseline image restored and verified.'
}

function Get-ReadTrialArguments([string]$Case, [string]$ExistingFixture) {
    if ($FreshSource) {
        @('run', (Join-Path $resultDir "$Case.bin"), '--fresh-from', $FreshSource)
    } else {
        @('run', $ExistingFixture)
    }
}

function Measure-KnownHit([string]$Case) {
    $json = Invoke-Benchmark $Case @('run', $KnownHitFixture, '--label', $Case,
        '--mode', 'direct', '--block-kib', '64', '--queue-depth', '1', '--passes', '8',
        '--sha256', $KnownHitSha256, '--telemetry', '--admission')
    $json | Set-Content -LiteralPath (Join-Path $resultDir "$Case.json") -Encoding utf8
    $report = $json | ConvertFrom-Json
    Write-Host "$Case observed: $($report.admission_deltas.open_admitted) admitted, $($report.v12_deltas.read_hits) L1 hits."
}

function Measure-Image([string]$Label, [string]$ExpectedHash) {
    Assert-Loaded $ExpectedHash
    if ($ObserveAdmission) {
        if ($KnownHitFixture) {
            # First open the historical fixture directly. A buffered preflight hash could create a data section.
            Measure-KnownHit "$Label-known-hit"
        }
        $case = "$Label-admission"
        $fixture = Join-Path $Fixtures "$Label-4k.bin"
        $json = Invoke-Benchmark $case ((Get-ReadTrialArguments $case $fixture) + @('--label', $case,
            '--mode', 'direct', '--block-kib', '4', '--queue-depth', '3', '--passes', '8',
            '--sha256', $fixtureHash, '--telemetry', '--admission'))
        $json | Set-Content -LiteralPath (Join-Path $resultDir "$case.json") -Encoding utf8
        $report = $json | ConvertFrom-Json
        Write-Host "$case observed: $($report.admission_deltas.open_admitted) admitted, $($report.v12_deltas.read_hits) L1 hits."
        if ($RepeatKnownHit) { Measure-KnownHit "$Label-known-hit-repeat" }
        return
    }
    if ($CheckPartialMiss) {
        $case = "$Label-partial"
        $fixture = Join-Path $Fixtures "$case.bin"
        $json = Invoke-Benchmark $case ((Get-ReadTrialArguments $case $fixture) + @('--label', $case, '--mode', 'direct',
            '--block-bytes', '512', '--queue-depth', '3', '--passes', '2',
            '--sha256', $fixtureHash, '--telemetry', '--admission'))
        $json | Set-Content -LiteralPath (Join-Path $resultDir "$case.json") -Encoding utf8
        $partial = $json | ConvertFrom-Json
        if ($partial.v12_deltas.read_requests -le 0 -or $partial.v12_deltas.read_hits -ne 0) {
            throw "$case needs an admitted read and a cold fixture without partial-read hits."
        }
        if ($Label -eq 'candidate' -and $partial.admission_deltas.read_no_full_block -le 0) {
            throw "$case did not exercise the incomplete-block fill bypass."
        }
        Write-Host "$case verified: $($partial.admission_deltas.read_no_full_block) incomplete-block skips."
    }
    foreach ($kib in 4, 16, 64) {
        $case = "$Label-${kib}k"
        $fixture = Join-Path $Fixtures "$case.bin"
        $json = Invoke-Benchmark $case ((Get-ReadTrialArguments $case $fixture) + @('--label', $case, '--mode', 'direct',
            '--block-kib', $kib.ToString(), '--queue-depth', '3', '--passes', '8',
            '--sha256', $fixtureHash, '--require-hit', '--admission', '--poolmon', $PoolMon))
        $json | Set-Content -LiteralPath (Join-Path $resultDir "$case.json") -Encoding utf8
        $report = $json | ConvertFrom-Json
        if ($Label -eq 'candidate') {
            $tag = @{4='RBs4'; 16='RBsM'; 64='RBsL'}[$kib]
            $first = $report.pool_samples[0].tags.PSObject.Properties[$tag]
            $before = if ($first) { [long]$first.Value.allocations } else { 0 }
            $activity = foreach ($sample in $report.pool_samples | Where-Object phase -eq after_pass) {
                $entry = $sample.tags.PSObject.Properties[$tag]
                if ($entry -and [long]$entry.Value.allocations -gt $before) { $entry.Value }
            }
            if (-not $activity) { throw "$case has no PoolMon allocation evidence for $tag." }
        }
        Write-Host "$case verified: $($report.v12_deltas.read_hits) L1 hits."
    }

    $fixture = Join-Path $Fixtures "$Label-4k.bin"
    $argsForMode = @('--mode', 'direct', '--block-kib', '4',
        '--passes', '8', '--sha256', $fixtureHash, '--telemetry')
    if ($CheckConcurrentReads) {
        $case = "$Label-concurrent"
        $json = Invoke-Benchmark $case ((Get-ReadTrialArguments $case $fixture) + $argsForMode +
            @('--label', $case, '--workers', '4', '--queue-depth', '4', '--require-hit'))
        $json | Set-Content -LiteralPath (Join-Path $resultDir "$case.json") -Encoding utf8
        $report = $json | ConvertFrom-Json
        $requests = ($report.bytes / $report.block_bytes) * $report.passes * $report.workers
        if ($report.v12_deltas.read_requests -ne $requests -or
            $report.v12_deltas.read_hits -gt $requests -or
            $report.v12_deltas.read_hit_bytes -ne ($report.v12_deltas.read_hits * $report.block_bytes)) {
            throw "$case has inconsistent counters for the shared handle."
        }
    }

    if ($CheckBypassIo) {
        foreach ($mode in 'query', 'enable', 'reopen') {
            $case = "$Label-bypass-$mode"
            $modeArgs = if ($mode -eq 'reopen') { @('--require-hit') } else { @('--bypass-io', $mode) }
            if ($mode -eq 'query') { $modeArgs += '--require-hit' }
            $openArgs = if ($FreshSource -and $mode -eq 'reopen') {
                @('run', (Join-Path $resultDir "$Label-bypass-enable.bin"))
            } else {
                Get-ReadTrialArguments $case $fixture
            }
            $json = Invoke-Benchmark $case ($openArgs + $argsForMode + @('--label', $case) + $modeArgs)
            $json | Set-Content -LiteralPath (Join-Path $resultDir "$case.json") -Encoding utf8
            $report = $json | ConvertFrom-Json
            if ($mode -eq 'enable' -and
                ($report.v12_deltas.read_requests -ne 0 -or $report.v12_deltas.read_hits -ne 0 -or
                 $report.v12_deltas.read_hit_bytes -ne 0)) {
                throw "$case still entered the L1 path after BypassIO enabled."
            }
        }
    }
    if ($CheckMetadataQueries) {
        foreach ($kind in 'compression', 'allocated-ranges') {
            $case = "$Label-metadata-$kind"
            $json = Invoke-Benchmark $case ((Get-ReadTrialArguments $case $fixture) + $argsForMode + @('--label', $case,
                '--metadata-query', $kind, '--metadata-query-after', '3'))
            $json | Set-Content -LiteralPath (Join-Path $resultDir "$case.json") -Encoding utf8
            $report = $json | ConvertFrom-Json
            $before = $report.v12_before_query_deltas
            $after = $report.v12_after_query_deltas
            $expectedHits = $Label -eq 'candidate'
            if ($report.metadata_query.kind -ne $kind -or $before.read_hits -le 0 -or
                -not $after -or $expectedHits -ne ($after.read_hits -gt 0)) {
                throw "$case did not prove the expected L1 behavior across the metadata query."
            }
            Write-Host "$case verified: $($before.read_hits) hits before, $($after.read_hits) hits after."
        }
    }
}

$vm = Get-CimInstance Win32_ComputerSystem
if ($vm.Manufacturer -notmatch '^VMware' -or -not [Environment]::Is64BitProcess) {
    throw 'This lab comparison requires a 64-bit shell in the VMware guest.'
}

if ($RecoveryStatus) {
    if (Test-Path -LiteralPath $comparisonPending) { $pending = $comparisonPending }
    if (Test-Path -LiteralPath $pending) {
        $journal = Get-Content -LiteralPath $pending -Raw | ConvertFrom-Json
        [pscustomobject]@{ pending = $true; journalId = $journal.id; activationId = $journal.activationId
            observation = Get-RecoveryState $journal } |
            ConvertTo-Json -Depth 5
    } else {
        [pscustomobject]@{ pending = $false } | ConvertTo-Json
    }
    return
}
if ($Recover) {
    Assert-Elevated
    $lock = Open-TransactionLock
    try {
        if (Test-Path -LiteralPath $comparisonPending) { $pending = $comparisonPending }
        if (Test-Path -LiteralPath $pending) {
            Restore-Transaction (Get-Content -LiteralPath $pending -Raw | ConvertFrom-Json)
        } else {
            Write-Host 'No pending V12 A/B transaction.'
        }
    } finally {
        $lock.Dispose()
    }
    return
}

if (Test-Path -LiteralPath $comparisonPending) { throw 'A prior comparison requires -Recover first.' }
if ($AgainstCurrentCandidate) {
    if ($SwitchCandidate) { throw '-AgainstCurrentCandidate is only for a temporary comparison.' }
    $pending = $comparisonPending
}
if (Test-Path -LiteralPath $pending) { throw 'A previous V12 A/B transaction requires -Recover.' }
if ($SwitchCandidate -and -not $Run) { throw '-SwitchCandidate requires -Run.' }
if ($ObserveAdmission -and ($SwitchCandidate -or $CheckPartialMiss -or $CheckConcurrentReads -or
        $CheckBypassIo -or $CheckMetadataQueries)) {
    throw '-ObserveAdmission runs its own workload and cannot be combined with other workload switches.'
}
if ($CandidateFirst -and -not $ObserveAdmission) {
    throw '-CandidateFirst requires -ObserveAdmission.'
}
if ($KnownHitFixture -or $KnownHitSha256 -or $RepeatKnownHit) {
    if (-not $ObserveAdmission -or -not $KnownHitFixture -or -not $KnownHitSha256) {
        throw 'Specify both -KnownHitFixture and -KnownHitSha256 with -ObserveAdmission.'
    }
    $controlFile = Get-Item -LiteralPath $KnownHitFixture
    if ($controlFile.PSIsContainer -or $controlFile.Length -ne 524288) {
        throw 'Expected the historical known-hit fixture to be a 512 KiB file.'
    }
    $KnownHitFixture = $controlFile.FullName
}
$BaselinePackage = (Resolve-Path -LiteralPath $BaselinePackage).Path
$CandidatePackage = (Resolve-Path -LiteralPath $CandidatePackage).Path
$Fixtures = (Resolve-Path -LiteralPath $Fixtures).Path
$null = Get-Item -LiteralPath $Python, $PoolMon
$baseline = Get-VerifiedPackage $BaselinePackage
$candidate = Get-VerifiedPackage $CandidatePackage
$activationId = if ($AgainstCurrentCandidate) { Assert-ActivationBaseline $baseline }
if ($baseline.sys -eq $candidate.sys -or $baseline.inf -eq $candidate.inf) {
    throw 'Baseline and candidate require distinct driver and INF images.'
}
Assert-Loaded $baseline.sys
$oldNames = @(Find-PublishedPackage $baseline.inf)
if ($oldNames.Count -ne 1 -or @(Find-PublishedPackage $candidate.inf).Count) {
    throw 'Expected exactly one installed baseline package and an unstaged candidate.'
}

$settings = Get-ItemProperty -LiteralPath $serviceKey
$profile = Get-Profile
if ($settings.Start -ne 3 -or $settings.Type -ne 2 -or $profile.EnableTelemetry -notin @($null, 0) -or
    $profile.EnableMaintenance -notin @($null, 0)) {
    throw 'The current filter must use the manual Baseline profile.'
}
$fixtureHash = (Get-Content -LiteralPath (Join-Path $Fixtures 'fixture.sha256') -Raw).Trim()
if ($fixtureHash -notmatch '^[a-fA-F0-9]{64}$') { throw 'Invalid fixture digest.' }
if ($FreshSource) {
    $FreshSource = (Resolve-Path -LiteralPath $FreshSource).Path
    if ($KnownHitFixture -and $FreshSource -ieq $KnownHitFixture) {
        throw 'Use a separate fresh reference to keep the known-hit fixture out of buffered preflight reads.'
    }
    if ((Get-Item -LiteralPath $FreshSource).Length -ne 524288 -or (Get-Hash $FreshSource) -ine $fixtureHash) {
        throw 'The 512 KiB reference does not match fixture.sha256.'
    }
} else {
    $fixtureSizes = if ($ObserveAdmission) { @(4) } else { @(4, 16, 64) }
    foreach ($label in 'baseline', 'candidate') {
        foreach ($kib in $fixtureSizes) {
            if ((Get-Item -LiteralPath (Join-Path $Fixtures "$label-${kib}k.bin")).Length -ne 524288) {
                throw 'Expected a separate 512 KiB fixture for each trial.'
            }
        }
        if ($CheckPartialMiss -and
            (Get-Item -LiteralPath (Join-Path $Fixtures "$label-partial.bin")).Length -ne 524288) {
            throw 'Expected a separate 512 KiB fixture for each partial-miss trial.'
        }
    }
}
Write-Host "Preflight passed. Baseline package: $($oldNames[0]). Candidate is absent from Driver Store."
if (-not $Run) { return }

Assert-Elevated
$lock = Open-TransactionLock
$journal = $null
$published = $false
$transcript = $false
$leaveCandidateLoaded = $false
try {
    if ((Test-Path -LiteralPath $pending) -or (Test-Path -LiteralPath $comparisonPending)) {
        throw 'A previous V12 A/B transaction requires -Recover.'
    }
    if ($AgainstCurrentCandidate -and (Assert-ActivationBaseline $baseline) -ne $activationId) {
        throw 'The prior activation changed since preflight.'
    }
    $id = [guid]::NewGuid().ToString('N')
    $directory = Join-Path $transactionRoot $id
    $null = New-Item -ItemType Directory -Path $directory
    $base = Join-Path $directory 'baseline'
    $test = Join-Path $directory 'candidate'
    $journal = [pscustomobject]@{
        schema = 1
        id = $id
        activationId = $activationId
        originalOem = $oldNames[0]
        profile = $profile
        baseline = Copy-TestPackage $BaselinePackage $base
        candidate = Copy-TestPackage $CandidatePackage $test
    }
    foreach ($name in 'sys', 'cat', 'inf') {
        if ($journal.baseline.$name -cne $baseline.$name -or $journal.candidate.$name -cne $candidate.$name) {
            throw 'A source package changed since preflight.'
        }
    }
    $current = Get-RecoveryState $journal
    if ($current.conflict -or $current.state -ne 'Running' -or $current.installedHash -ine $baseline.sys -or
        $current.baselineOem.Count -ne 1 -or $current.baselineOem[0] -ine $journal.originalOem -or
        $current.candidateOem.Count -ne 0 -or $current.profile.EnableTelemetry -ne $profile.EnableTelemetry -or
        $current.profile.EnableMaintenance -ne $profile.EnableMaintenance) {
        throw 'The original baseline state changed since preflight.'
    }
    $resultDir = Join-Path $Fixtures ("run-" + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
    $null = New-Item -ItemType Directory -Path $resultDir
    Start-Transcript -Path (Join-Path $resultDir 'run.log') | Out-Null
    $transcript = $true
    Publish-Transaction $journal
    $published = $true
    Stop-Filter
    if ($SwitchCandidate) {
        Start-Filter 'Baseline' $test $candidate.sys
        $active = Get-RecoveryState $journal
        if ($active.conflict -or $active.state -ne 'Running' -or $active.installedHash -ine $candidate.sys -or
            $active.candidateOem.Count -ne 1 -or $active.profile.EnableTelemetry -ne $profile.EnableTelemetry -or
            $active.profile.EnableMaintenance -ne $profile.EnableMaintenance) {
            throw 'The running candidate could not be verified.'
        }
        $active | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $resultDir 'switch-complete.json') -Encoding UTF8
        $leaveCandidateLoaded = $true
        Write-Host "Candidate verified and left running. Baseline can be restored using -Recover. Results: $resultDir"
        return
    }
    New-ItemProperty -LiteralPath $serviceKey -Name EnableTelemetry -PropertyType DWord -Value 1 -Force | Out-Null
    if ($CandidateFirst) {
        Write-Host 'Measurement order: candidate, baseline.'
        Start-Filter 'Telemetry' $test $candidate.sys
        Measure-Image 'candidate' $candidate.sys
        Start-SecondArmBaseline $journal $base
        Measure-Image 'baseline' $baseline.sys
    } else {
        Write-Host 'Measurement order: baseline, candidate.'
        Start-Filter 'Telemetry' $base $baseline.sys
        Measure-Image 'baseline' $baseline.sys
        Stop-Filter
        Start-Filter 'Telemetry' $test $candidate.sys
        Measure-Image 'candidate' $candidate.sys
    }
    if ($ObserveAdmission) {
        Write-Host "Admission reports: $resultDir"
        return
    }
    $cases = @('4k', '16k', '64k')
    if ($CheckConcurrentReads) { $cases += 'concurrent' }
    if ($CheckBypassIo) { $cases += 'bypass-query', 'bypass-enable', 'bypass-reopen' }
    foreach ($case in $cases) {
        Invoke-Benchmark "compare-$case" @('compare',
            (Join-Path $resultDir "baseline-$case.json"),
            (Join-Path $resultDir "candidate-$case.json")) |
            Set-Content -LiteralPath (Join-Path $resultDir "compare-$case.json") -Encoding utf8
    }
} finally {
    try {
        if ($published -and -not $leaveCandidateLoaded) { Restore-Transaction $journal }
    } finally {
        try {
            if ($transcript) { Stop-Transcript | Out-Null }
        } finally {
            $lock.Dispose()
        }
    }
}
