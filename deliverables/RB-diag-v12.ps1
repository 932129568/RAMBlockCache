# [FIX 2026-12-11] Build, package and verify the same image before loading V12.
[CmdletBinding()]
param(
    [ValidateSet('Baseline', 'Telemetry', 'Maintenance')]
    [string]$Profile = 'Baseline',
    [string]$PackageDir,
    [switch]$StageOnly,
    [switch]$InstallOnly
)

$ErrorActionPreference = 'Stop'

if ($PackageDir) {
    $PackageDir = (Get-Item -LiteralPath $PackageDir).FullName
}
if ($InstallOnly -and (-not $PackageDir -or $StageOnly -or $Profile -ne 'Baseline')) {
    throw '-InstallOnly requires an existing signed Baseline package and cannot be combined with -StageOnly.'
}

$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
$checkExistingPackage = $StageOnly -and $PackageDir
if (-not $checkExistingPackage -and
    -not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    $arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Profile $Profile"
    if ($StageOnly) { $arguments += ' -StageOnly' }
    if ($InstallOnly) { $arguments += ' -InstallOnly' }
    if ($PackageDir) { $arguments += " -PackageDir `"$PackageDir`"" }
    try {
        $windowsPowerShell = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
        $process = Start-Process -FilePath $windowsPowerShell -Verb RunAs `
            -ArgumentList $arguments -WindowStyle Hidden -Wait -PassThru
        exit $process.ExitCode
    } catch {
        Write-Error $_ -ErrorAction Continue
        exit 1
    }
}

$service = 'RAMBlockCacheFlt'
$serviceKey = "HKLM:\SYSTEM\CurrentControlSet\Services\$service"
$v11ServiceKey = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache'
$volumeClassKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{71A27CDD-812A-11D0-BEC7-08002BE2092F}'
$sysName = "$service.sys"
$infName = "$service.inf"
$catName = "$service.cat"
$altitude = '370030'
$thumbprint = 'DF1A0ADA2F2CD6E5778EA937C079CB0A035BA431'
$repo = Split-Path -Parent $PSScriptRoot
$source = Join-Path $repo 'src\minifilter'
$build = Join-Path $repo 'build\build.ps1'
$buildOutput = Join-Path $source "x64\Release\$sysName"
$pwsh = Join-Path $env:ProgramFiles 'PowerShell\7\pwsh.exe'
$wdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits\10\bin\10.0.26100.0'
$signTool = Join-Path $wdk 'x64\signtool.exe'
$inf2Cat = Join-Path $wdk 'x86\Inf2Cat.exe'
$system32 = Join-Path $env:SystemRoot 'System32'
$fltmc = Join-Path $system32 'fltmc.exe'
$pnpUtil = Join-Path $system32 'pnputil.exe'
$destination = Join-Path $system32 "drivers\$sysName"

function Invoke-Checked([string]$Exe, [string[]]$Arguments) {
    & $Exe @Arguments | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "$(Split-Path -Leaf $Exe) $($Arguments -join ' ') returned $LASTEXITCODE."
    }
}

function Get-DriverState([string]$Name) {
    Get-CimInstance -ClassName Win32_SystemDriver -Filter "Name='$Name'"
}

function Assert-ProfileOptions {
    $expected = @{
        EnableTelemetry = [int]($Profile -eq 'Telemetry')
        EnableMaintenance = [int]($Profile -eq 'Maintenance')
    }
    $key = if (Test-Path -LiteralPath $serviceKey) { Get-Item -LiteralPath $serviceKey }
    try {
        foreach ($name in $expected.Keys) {
            $value = 0
            if ($key -and $key.GetValueNames() -contains $name) {
                if ($key.GetValueKind($name) -ne [Microsoft.Win32.RegistryValueKind]::DWord) {
                    throw "Service setting $name has the wrong type. Expected DWORD."
                }
                $value = $key.GetValue($name)
            }
            if ($value -ne $expected[$name]) {
                throw "Profile $Profile requires $name = $($expected[$name]), found $value."
            }
        }
    } finally {
        if ($key) { $key.Dispose() }
    }
}

function Assert-ReadyToInstall {
    $volumeClass = Get-ItemProperty -LiteralPath $volumeClassKey
    if ((Test-Path -LiteralPath $v11ServiceKey) -or
        ($volumeClass.UpperFilters -contains 'RAMBlockCache') -or
        (Get-DriverState 'RAMBlockCache')) {
        throw 'V11 is still registered. Uninstall V11 and reboot the test VM before running V12.'
    }

    $driver = Get-DriverState $service
    if ($driver -and $driver.State -ne 'Stopped') {
        throw "V12 service state is $($driver.State). Start from a clean VM snapshot or unload V12 before retrying."
    }
    $filters = & $fltmc filters
    if ($LASTEXITCODE -ne 0) { throw "fltmc filters returned $LASTEXITCODE." }
    if ($filters -match "^\s*$service\s") {
        throw 'V12 is already registered with Filter Manager. Unload the current image before retrying.'
    }
    Assert-ProfileOptions
}

function Get-Sha256([string]$Path) {
    (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
}

function Assert-DeployedImage([string]$ExpectedHash) {
    $settings = Get-ItemProperty -LiteralPath $serviceKey
    $registeredPath = [Environment]::ExpandEnvironmentVariables($settings.ImagePath.Trim('"'))
    if ($registeredPath.StartsWith('\SystemRoot\', [StringComparison]::OrdinalIgnoreCase)) {
        $registeredPath = Join-Path $env:SystemRoot $registeredPath.Substring('\SystemRoot\'.Length)
    } elseif ($registeredPath.StartsWith('System32\', [StringComparison]::OrdinalIgnoreCase)) {
        $registeredPath = Join-Path $env:SystemRoot $registeredPath
    } elseif ($registeredPath.StartsWith('\??\', [StringComparison]::Ordinal)) {
        $registeredPath = $registeredPath.Substring(4)
    }
    if ($registeredPath -ine $destination -or $settings.Start -ne 3 -or $settings.Type -ne 2 -or
        $settings.Group -ne 'FSFilter Activity Monitor' -or $settings.DependOnService -notcontains 'FltMgr') {
        throw "Unexpected service registration. ImagePath=$($settings.ImagePath) Start=$($settings.Start) Type=$($settings.Type) Group=$($settings.Group)."
    }

    $deployedHash = Get-Sha256 $destination
    Write-Host "Deployed SYS SHA256 = $deployedHash"
    if ($deployedHash -ne $ExpectedHash) {
        throw 'Windows selected a different SYS. Restore a clean VM snapshot and retry with this package.'
    }
}

if (-not [Environment]::Is64BitProcess) {
    Write-Error 'Use a 64-bit PowerShell host for this x64 diagnostic.' -ErrorAction Continue
    exit 1
}

$stage = Join-Path $env:TEMP ("RAMBlockCache-V12-${Profile}-" + [Guid]::NewGuid().ToString('N'))
$transcribing = $false
$result = 1
try {
    New-Item -Path $stage -ItemType Directory | Out-Null
    Start-Transcript -Path (Join-Path $stage 'diagnostic.log') | Out-Null
    $transcribing = $true
    Write-Host "V12 profile: $Profile. L1 reads, direct writes, no L2."
    Write-Host "Diagnostic log directory: $stage"

    if (-not (Test-Path -LiteralPath $signTool -PathType Leaf)) { throw "Required tool missing: $signTool" }
    if (-not $StageOnly) { Assert-ReadyToInstall }

    $package = $stage
    if ($PackageDir) { $package = $PackageDir }
    $sys = Join-Path $package $sysName
    $inf = Join-Path $package $infName
    $cat = Join-Path $package $catName
    $manifest = Join-Path $package 'package.json'

    if (-not $PackageDir) {
        foreach ($path in $pwsh, $build, $inf2Cat) {
            if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Required tool missing: $path" }
        }

        # Require fresh output even if a previous build's SYS is still present.
        $buildStarted = [DateTime]::UtcNow
        Invoke-Checked $pwsh @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $build, '-Target', 'minifilter')
        $built = Get-Item -LiteralPath $buildOutput
        if ($built.Length -eq 0 -or $built.LastWriteTimeUtc -lt $buildStarted) {
            throw "Build did not create a fresh SYS at $buildOutput."
        }

        Copy-Item -LiteralPath $buildOutput -Destination $sys
        Copy-Item -LiteralPath (Join-Path $source $infName) -Destination $inf
        Write-Host "Fresh unsigned SYS SHA256 = $(Get-Sha256 $sys)"

        $signOptions = @('sign', '/fd', 'sha256', '/sha1', $thumbprint, '/s', 'My', '/sm')
        Invoke-Checked $signTool ($signOptions + $sys)
        # WDK 26100 targets for Windows 10 22H2 and Windows 11 through 24H2.
        Invoke-Checked $inf2Cat @("/driver:$package", '/os:10_VB_X64,10_CO_X64,10_NI_X64,10_GE_X64')
        Invoke-Checked $signTool ($signOptions + $cat)
    }

    $hashes = [ordered]@{
        format = 'RAMBlockCache-V12-L1'
        sys = Get-Sha256 $sys
        cat = Get-Sha256 $cat
        inf = Get-Sha256 $inf
    }
    if ($PackageDir) {
        $recorded = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
        foreach ($key in $hashes.Keys) {
            if ($recorded.$key -cne $hashes[$key]) { throw "Staged package does not match its manifest: $key." }
        }
    }
    foreach ($file in $sys, $cat) {
        Invoke-Checked $signTool @('verify', '/pa', '/v', $file)
    }
    Invoke-Checked $signTool @('verify', '/pa', '/v', '/c', $cat, $inf)
    Invoke-Checked $signTool @('verify', '/pa', '/v', '/c', $cat, $sys)

    if (-not $PackageDir) {
        $hashes | ConvertTo-Json | Set-Content -LiteralPath $manifest -Encoding ASCII
    }
    $expectedHash = $hashes.sys
    Write-Host "Verified package: $package"
    Write-Host "Staged signed SYS SHA256 = $expectedHash"
    Write-Host "Staged signed CAT SHA256 = $($hashes.cat)"
    Write-Host "Staged INF SHA256 = $($hashes.inf)"

    if ($StageOnly) {
        Write-Host 'PASS: signed package verified.'
    } else {
        Assert-ReadyToInstall
        if ((Test-Path -LiteralPath $serviceKey) -and (Test-Path -LiteralPath $destination) -and
            (Get-Sha256 $destination) -eq $expectedHash) {
            Assert-DeployedImage $expectedHash
            Write-Host 'The verified package image is already installed.'
        } else {
            Invoke-Checked $pnpUtil @('/add-driver', $inf, '/install')
            Assert-ReadyToInstall
            Assert-DeployedImage $expectedHash
        }
        if ($InstallOnly) {
            Write-Host 'PASS: matching V12 image is installed and stopped.'
        } else {
            Write-Host "Loading verified V12 image $expectedHash with profile $Profile"
            Invoke-Checked $fltmc @('load', $service)

            $driver = Get-DriverState $service
            if (-not $driver -or $driver.State -ne 'Running') { throw 'V12 service did not reach Running.' }
            Assert-DeployedImage $expectedHash
            Assert-ProfileOptions

            $instances = & $fltmc instances -f $service
            if ($LASTEXITCODE -ne 0) { throw "fltmc instances returned $LASTEXITCODE." }
            $instances | ForEach-Object { Write-Host $_ }
            # The per-filter table starts with an optional volume name, followed by altitude.
            if (-not ($instances -match "^\s*(?:\S+\s+)?$altitude\s+\S")) {
                throw "V12 has no attached instance at altitude $altitude."
            }
            Write-Host "PASS: matching V12 image is running with a $Profile instance attached."
        }
    }
    $result = 0
} catch {
    Write-Error "Diagnostic stopped: $_" -ErrorAction Continue
} finally {
    if ($transcribing) { Stop-Transcript | Out-Null }
    Write-Host "Diagnostic log directory: $stage"
}
exit $result
