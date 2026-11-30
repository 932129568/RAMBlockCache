#Requires -Version 5.1
<#
.SYNOPSIS
    RAMBlockCache V11.0 Cross-Machine Zero-Friction One-Click Installer
.DESCRIPTION
    Supports both:
      1. Clean Target Machine Deployment (prebuilt bin\ + shaders\ + web\ + optional driver\)
      2. Developer Build & Override Deployment (-BuildFromSource or when run inside source repo)
    Automatically checks & bootstraps Edge WebView2 Runtime and VC++ 2015-2022 Redistributable,
    initializes safe BootLoopGuard registry baseline, installs binaries/services/shortcuts,
    and verifies http://127.0.0.1:5199/api/health before finishing.
#>
[CmdletBinding()]
param(
    [string]$InstallDir = "$env:ProgramFiles\RAMBlockCache",
    [switch]$BuildFromSource,
    [switch]$SkipDriver,
    [switch]$NoLaunch,
    [switch]$Silent
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$ScriptDir   = Split-Path -Parent $MyInvocation.MyCommand.Path
$PackageRoot = (Resolve-Path (Join-Path $ScriptDir "..")).Path
$LogDir      = Join-Path $env:ProgramData "RAMBlockCache\logs"
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$LogFile     = Join-Path $LogDir ("install_{0}.log" -f (Get-Date -Format "yyyyMMdd_HHmmss"))

function Write-Log {
    param([string]$Level, [string]$Message)
    $line = "[{0}] [{1}] {2}" -f (Get-Date -Format "yyyy-MM-dd HH:mm:ss"), $Level, $Message
    Add-Content -LiteralPath $LogFile -Value $line -Encoding UTF8
    switch ($Level) {
        "ERROR" { Write-Host $line -ForegroundColor Red }
        "WARN"  { Write-Host $line -ForegroundColor Yellow }
        "OK"    { Write-Host $line -ForegroundColor Green }
        default { Write-Host $line }
    }
}

function Test-IsAdmin {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    $p  = New-Object Security.Principal.WindowsPrincipal($id)
    return $p.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Verify-PackageManifest {
    param([string]$Root)
    $manifestPath = Join-Path $Root "SHA256SUMS.txt"
    if (-not (Test-Path -LiteralPath $manifestPath)) {
        Write-Log "WARN" "SHA256SUMS.txt not found at $Root; skipping manifest hash check."
        return
    }
    Write-Log "INFO" "Verifying SHA256SUMS.txt integrity..."
    $lines = Get-Content -LiteralPath $manifestPath -Encoding UTF8
    $checked = 0
    foreach ($line in $lines) {
        $trim = $line.Trim()
        if ([string]::IsNullOrWhiteSpace($trim) -or $trim.StartsWith("#")) { continue }
        if ($trim -match '^([0-9a-fA-F]{64})\s+(.+)$') {
            $expected = $Matches[1].ToLowerInvariant()
            $relPath  = $Matches[2].Trim()
            $fullPath = Join-Path $Root ($relPath -replace '/', '\')
            if (-not (Test-Path -LiteralPath $fullPath)) {
                throw "Missing package file listed in SHA256SUMS.txt: $relPath"
            }
            $actual = (Get-FileHash -LiteralPath $fullPath -Algorithm SHA256).Hash.ToLowerInvariant()
            if ($actual -ne $expected) {
                throw "SHA-256 mismatch for $relPath (expected $expected, got $actual)"
            }
            $checked++
        }
    }
    Write-Log "OK" "Verified $checked files against SHA256SUMS.txt."
}

function Test-WebView2Installed {
    $guids = @("{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}")
    $roots = @(
        "HKLM:\SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients",
        "HKLM:\SOFTWARE\Microsoft\EdgeUpdate\Clients",
        "HKCU:\SOFTWARE\Microsoft\EdgeUpdate\Clients"
    )
    foreach ($r in $roots) {
        foreach ($g in $guids) {
            $k = Join-Path $r $g
            if (Test-Path -LiteralPath $k) {
                $pv = (Get-ItemProperty -LiteralPath $k -ErrorAction SilentlyContinue).pv
                if (-not [string]::IsNullOrWhiteSpace($pv) -and $pv -ne "0.0.0.0") {
                    return $pv
                }
            }
        }
    }
    return $null
}

function Ensure-WebView2Runtime {
    $ver = Test-WebView2Installed
    if ($ver) {
        Write-Log "OK" "Microsoft Edge WebView2 Runtime already installed (v$ver)."
        return
    }
    Write-Log "WARN" "Microsoft Edge WebView2 Runtime not detected. Bootstrapping..."
    $offlineSetup = Join-Path $ScriptDir "redist\MicrosoftEdgeWebview2Setup.exe"
    $installerToRun = $null

    if (Test-Path -LiteralPath $offlineSetup) {
        Write-Log "INFO" "Using bundled offline WebView2 installer: $offlineSetup"
        $installerToRun = $offlineSetup
    } else {
        $tempSetup = Join-Path $env:TEMP "MicrosoftEdgeWebview2Setup.exe"
        Write-Log "INFO" "Downloading Evergreen WebView2 Bootstrapper..."
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri "https://go.microsoft.com/fwlink/p/?LinkId=2124703" -OutFile $tempSetup -UseBasicParsing
        $installerToRun = $tempSetup
    }

    $proc = Start-Process -FilePath $installerToRun -ArgumentList "/silent /install" -Wait -PassThru
    if ($proc.ExitCode -ne 0 -and -not (Test-WebView2Installed)) {
        throw "Failed to install Edge WebView2 Runtime (exit code: $($proc.ExitCode))."
    }
    Write-Log "OK" "Microsoft Edge WebView2 Runtime installed successfully."
}

function Ensure-VcRedistX64 {
    if ([Environment]::Is64BitOperatingSystem -and (Test-Path -LiteralPath "$env:SystemRoot\System32\vcruntime140_1.dll")) {
        Write-Log "OK" "Visual C++ 2015-2022 Runtime (vcruntime140_1.dll) already present."
        return
    }
    Write-Log "WARN" "Visual C++ 2015-2022 Redistributable not detected. Installing..."
    $offlineVc = Join-Path $ScriptDir "redist\vc_redist.x64.exe"
    $vcInstaller = $null
    if (Test-Path -LiteralPath $offlineVc) {
        Write-Log "INFO" "Using bundled offline VC++ Redistributable: $offlineVc"
        $vcInstaller = $offlineVc
    } else {
        $tempVc = Join-Path $env:TEMP "vc_redist.x64.exe"
        Write-Log "INFO" "Downloading official vc_redist.x64.exe..."
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri "https://aka.ms/vs/17/release/vc_redist.x64.exe" -OutFile $tempVc -UseBasicParsing
        $vcInstaller = $tempVc
    }
    $proc = Start-Process -FilePath $vcInstaller -ArgumentList "/install /quiet /norestart" -Wait -PassThru
    if ($proc.ExitCode -notin @(0, 1638, 3010)) {
        throw "VC++ Redistributable installation failed with exit code $($proc.ExitCode)."
    }
    Write-Log "OK" "Visual C++ Redistributable installed (exit code $($proc.ExitCode))."
}

function Stop-ExistingProcesses {
    Write-Log "INFO" "Stopping any running RAMBlockCache processes/services for clean upgrade..."
    $svc = Get-Service -Name "RBCBridgeDaemon" -ErrorAction SilentlyContinue
    if ($svc -and $svc.Status -ne "Stopped") {
        Stop-Service -Name "RBCBridgeDaemon" -Force -ErrorAction SilentlyContinue
    }
    foreach ($procName in @("RAMBlockCacheHost", "rbc-bridge-daemon", "RAMBlockCache.Controller")) {
        Get-Process -Name $procName -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    }
    Start-Sleep -Milliseconds 400
}

function Build-BinariesFromSource {
    param([string]$Root, [string]$OutBinDir)
    Write-Log "INFO" "Building native binaries from V11.0 source tree..."
    New-Item -ItemType Directory -Force -Path $OutBinDir | Out-Null

    $migrateScript = Join-Path $Root "tools\v11\apply_v11_migration.ps1"
    if (Test-Path -LiteralPath $migrateScript) {
        & $migrateScript -RepoRoot $Root
    }

    $cargoToml = Join-Path $Root "src\bridge-daemon\Cargo.toml"
    $cargoCmd = Get-Command cargo.exe -ErrorAction SilentlyContinue
    if (-not $cargoCmd -and (Test-Path "$env:USERPROFILE\.cargo\bin\cargo.exe")) {
        $cargoCmd = "$env:USERPROFILE\.cargo\bin\cargo.exe"
    }
    if (-not $cargoCmd) {
        throw "cargo.exe not found. Either install Rust toolchain or use a prebuilt offline package containing bin\rbc-bridge-daemon.exe."
    }
    Write-Log "INFO" "Compiling rbc-bridge-daemon (cargo build --release)..."
    & $cargoCmd build --release --manifest-path $cargoToml
    if ($LASTEXITCODE -ne 0) { throw "Cargo build failed for rbc-bridge-daemon." }
    Copy-Item -LiteralPath (Join-Path $Root "src\bridge-daemon\target\release\rbc-bridge-daemon.exe") `
              -Destination (Join-Path $OutBinDir "rbc-bridge-daemon.exe") -Force

    $cmakeCmd = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if (-not $cmakeCmd) {
        $vsWhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
        if (Test-Path -LiteralPath $vsWhere) {
            $vsPath = & $vsWhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath
            if ($vsPath) {
                $candidateCmake = Join-Path $vsPath "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
                if (Test-Path -LiteralPath $candidateCmake) { $cmakeCmd = $candidateCmake }
            }
        }
    }
    if (-not $cmakeCmd) {
        throw "cmake.exe not found. Either install Visual Studio CMake tools or use a prebuilt offline package containing bin\RAMBlockCacheHost.exe."
    }

    $hostSrcDir   = Join-Path $Root "src\host-native"
    $hostBuildDir = Join-Path $hostSrcDir "build-release"
    Write-Log "INFO" "Configuring & compiling RAMBlockCacheHost (CMake Release)..."
    & $cmakeCmd -S $hostSrcDir -B $hostBuildDir -A x64
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed for RAMBlockCacheHost." }
    & $cmakeCmd --build $hostBuildDir --config Release
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed for RAMBlockCacheHost." }

    $builtExe = Join-Path $hostBuildDir "Release\RAMBlockCacheHost.exe"
    if (-not (Test-Path -LiteralPath $builtExe)) {
        $builtExe = Join-Path $hostBuildDir "RAMBlockCacheHost.exe"
    }
    Copy-Item -LiteralPath $builtExe -Destination (Join-Path $OutBinDir "RAMBlockCacheHost.exe") -Force

    $builtShaders = Join-Path $hostBuildDir "shaders"
    if (Test-Path -LiteralPath $builtShaders) {
        Copy-Item -LiteralPath $builtShaders -Destination (Join-Path $OutBinDir "shaders") -Recurse -Force
    }
    Copy-Item -LiteralPath (Join-Path $hostSrcDir "shaders") -Destination (Join-Path $OutBinDir "shaders_src") -Recurse -Force
    Write-Log "OK" "Compiled Release binaries and shaders into $OutBinDir."
}

function Initialize-BootGuardSafeBaseline {
    $paramKey = "HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters"
    New-Item -Path $paramKey -Force | Out-Null
    if ($null -eq (Get-ItemProperty -Path $paramKey -Name "HasConfiguredVolumes" -ErrorAction SilentlyContinue)) {
        New-ItemProperty -Path $paramKey -Name "HasConfiguredVolumes" -PropertyType DWord -Value 0 -Force | Out-Null
    }
    New-ItemProperty -Path $paramKey -Name "BootFailCount" -PropertyType DWord -Value 0 -Force | Out-Null
    New-ItemProperty -Path $paramKey -Name "BootGuardVersion" -PropertyType DWord -Value 11 -Force | Out-Null
    Write-Log "OK" "Initialized A4 BootLoopGuard safe registry baseline (HasConfiguredVolumes=0, BootFailCount=0)."
}

function Install-KernelDriverIfPresent {
    param([string]$Root, [string]$TargetDir)
    $driverSrc = Join-Path $Root "driver"
    if (-not (Test-Path -LiteralPath $driverSrc)) {
        Write-Log "INFO" "No driver\ payload present in package; running in user-mode / standby ready mode."
        return
    }
    $infFile = Get-ChildItem -LiteralPath $driverSrc -Filter "*.inf" | Select-Object -First 1
    $sysFile = Get-ChildItem -LiteralPath $driverSrc -Filter "*.sys" | Select-Object -First 1
    if (-not $infFile -or -not $sysFile) {
        Write-Log "WARN" "driver\ folder found without both .inf and .sys; skipping kernel driver install."
        return
    }

    $driverDest = Join-Path $TargetDir "driver"
    New-Item -ItemType Directory -Force -Path $driverDest | Out-Null
    Copy-Item -LiteralPath "$driverSrc\*" -Destination $driverDest -Recurse -Force

    $sig = Get-AuthenticodeSignature -LiteralPath $sysFile.FullName
    Write-Log "INFO" "Driver signature status: $($sig.Status)"
    if ($sig.Status -ne "Valid") {
        $bcd = & bcdedit.exe /enum "{current}" 2>&1 | Out-String
        if ($bcd -notmatch "testsigning\s+Yes") {
            Write-Log "WARN" "Driver is test-signed/unsigned and TestSigning is OFF. Enabling TestSigning for next reboot..."
            & bcdedit.exe /set testsigning on | Out-Null
        }
    }

    $destInf = Join-Path $driverDest $infFile.Name
    Write-Log "INFO" "Installing kernel driver package via pnputil: $destInf"
    $pnpOut = & pnputil.exe /add-driver "$destInf" /install 2>&1 | Out-String
    Write-Log "INFO" ($pnpOut.Trim())
    if ($LASTEXITCODE -notin @(0, 259, 3010)) {
        throw "pnputil driver installation failed (exit code $LASTEXITCODE): $pnpOut"
    }
    & sc.exe failure RAMBlockCache reset= 86400 actions= restart/5000/restart/10000/none | Out-Null
    Write-Log "OK" "Kernel driver installed and failure recovery configured."
}

function Create-ShortcutsAndUninstaller {
    param([string]$TargetDir)
    $wsh = New-Object -ComObject WScript.Shell
    $startMenuDir = Join-Path $env:ProgramData "Microsoft\Windows\Start Menu\Programs\RAMBlockCache"
    New-Item -ItemType Directory -Force -Path $startMenuDir | Out-Null

    $hostExe = Join-Path $TargetDir "RAMBlockCacheHost.exe"
    foreach ($lnkPath in @(
        (Join-Path $startMenuDir "RAMBlockCache V11.0.lnk"),
        (Join-Path ([Environment]::GetFolderPath("CommonDesktopDirectory")) "RAMBlockCache V11.0.lnk")
    )) {
        $sc = $wsh.CreateShortcut($lnkPath)
        $sc.TargetPath = $hostExe
        $sc.WorkingDirectory = $TargetDir
        $sc.Description = "RAMBlockCache V11.0 Native Liquid Glass Control Console"
        $sc.Save()
    }

    $uninstallCmd = Join-Path $TargetDir "OneClick_Uninstall.cmd"
    $uninstallPs1 = Join-Path $TargetDir "Uninstall-RAMBlockCache.ps1"
    if (Test-Path -LiteralPath (Join-Path $ScriptDir "OneClick_Uninstall.cmd")) {
        Copy-Item -LiteralPath (Join-Path $ScriptDir "OneClick_Uninstall.cmd") -Destination $uninstallCmd -Force
    }
    if (Test-Path -LiteralPath (Join-Path $ScriptDir "Uninstall-RAMBlockCache.ps1")) {
        Copy-Item -LiteralPath (Join-Path $ScriptDir "Uninstall-RAMBlockCache.ps1") -Destination $uninstallPs1 -Force
    }

    $uninstKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\RAMBlockCache"
    New-Item -Path $uninstKey -Force | Out-Null
    New-ItemProperty -Path $uninstKey -Name "DisplayName" -Value "RAMBlockCache V11.0" -Force | Out-Null
    New-ItemProperty -Path $uninstKey -Name "DisplayVersion" -Value "11.0.0" -Force | Out-Null
    New-ItemProperty -Path $uninstKey -Name "Publisher" -Value "RAMBlockCache Project" -Force | Out-Null
    New-ItemProperty -Path $uninstKey -Name "InstallLocation" -Value $TargetDir -Force | Out-Null
    New-ItemProperty -Path $uninstKey -Name "UninstallString" -Value "`"$uninstallCmd`"" -Force | Out-Null
    New-ItemProperty -Path $uninstKey -Name "NoModify" -PropertyType DWord -Value 1 -Force | Out-Null
    New-ItemProperty -Path $uninstKey -Name "NoRepair" -PropertyType DWord -Value 1 -Force | Out-Null
    Write-Log "OK" "Created Start Menu / Desktop shortcuts and Windows Uninstaller registration."
}

Write-Log "INFO" "Starting RAMBlockCache V11.0 installation (PackageRoot=$PackageRoot, InstallDir=$InstallDir)"

if (-not (Test-IsAdmin)) {
    throw "Administrator privileges are required. Please run setup\OneClick_Install.cmd."
}

$os = Get-CimInstance Win32_OperatingSystem
$buildNum = [int]$os.BuildNumber
Write-Log "INFO" "Detected OS: $($os.Caption) (Build $buildNum, Arch=$($env:PROCESSOR_ARCHITECTURE))"
if ($buildNum -lt 19045) {
    throw "Unsupported Windows build $buildNum. RAMBlockCache V11.0 requires Windows 10 22H2 (Build 19045) or Windows 11."
}

Verify-PackageManifest -Root $PackageRoot
Ensure-WebView2Runtime
Ensure-VcRedistX64
Stop-ExistingProcesses

$binStaging = Join-Path $PackageRoot "bin"
$hasPrebuilt = (Test-Path -LiteralPath (Join-Path $binStaging "RAMBlockCacheHost.exe")) -and
               (Test-Path -LiteralPath (Join-Path $binStaging "rbc-bridge-daemon.exe"))

if ($BuildFromSource -or -not $hasPrebuilt) {
    $binStaging = Join-Path $env:TEMP ("rbc_v11_stage_{0}" -f (Get-Date -Format "yyyyMMdd_HHmmss"))
    Build-BinariesFromSource -Root $PackageRoot -OutBinDir $binStaging
} else {
    Write-Log "INFO" "Prebuilt binaries detected in $binStaging; proceeding with fast zero-compiler deployment."
}

New-Item -ItemType Directory -Force -Path $InstallDir | Out-Null
Copy-Item -LiteralPath "$binStaging\*" -Destination $InstallDir -Recurse -Force

$webPayload = Join-Path $PackageRoot "web"
if (-not (Test-Path -LiteralPath $webPayload)) {
    $webPayload = Join-Path $PackageRoot "src\ui\web\dist"
}
if (Test-Path -LiteralPath $webPayload) {
    $webDest = Join-Path $InstallDir "web"
    New-Item -ItemType Directory -Force -Path $webDest | Out-Null
    Copy-Item -LiteralPath "$webPayload\*" -Destination $webDest -Recurse -Force
    Write-Log "OK" "Deployed Web UI assets to $webDest."
}

Initialize-BootGuardSafeBaseline
if (-not $SkipDriver) {
    Install-KernelDriverIfPresent -Root $PackageRoot -TargetDir $InstallDir
}
Create-ShortcutsAndUninstaller -TargetDir $InstallDir

$runKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run"
New-ItemProperty -Path $runKey -Name "RAMBlockCacheHost" -Value "`"$(Join-Path $InstallDir 'RAMBlockCacheHost.exe')`"" -Force | Out-Null

$daemonExe = Join-Path $InstallDir "rbc-bridge-daemon.exe"
$hostExe   = Join-Path $InstallDir "RAMBlockCacheHost.exe"
Write-Log "INFO" "Starting native Rust control daemon: $daemonExe"
Start-Process -FilePath $daemonExe -WorkingDirectory $InstallDir -WindowStyle Hidden

$healthy = $false
for ($attempt = 1; $attempt -le 20; $attempt++) {
    Start-Sleep -Milliseconds 250
    try {
        $resp = Invoke-WebRequest -Uri "http://127.0.0.1:5199/api/health" -TimeoutSec 2 -UseBasicParsing
        if ($resp.StatusCode -eq 200) {
            Write-Log "OK" "Bridge daemon health check PASSED: $($resp.Content)"
            $healthy = $true
            break
        }
    } catch {
    }
}
if (-not $healthy) {
    throw "Bridge daemon failed to respond on http://127.0.0.1:5199/api/health within 5 seconds."
}

if (-not $NoLaunch) {
    Write-Log "INFO" "Launching RAMBlockCacheHost.exe..."
    Start-Process -FilePath $hostExe -WorkingDirectory $InstallDir
}

Write-Log "OK" "RAMBlockCache V11.0 installation finished cleanly. Log saved to $LogFile"
