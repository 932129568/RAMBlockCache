#Requires -Version 5.1
<#
.SYNOPSIS
    RAMBlockCache V11.0 Cross-Machine Zero-Friction One-Click Installer
.DESCRIPTION
    Designed to succeed on a completely clean/bare Windows 10 22H2 / Windows 11 machine:
      1. Verifies Admin, OS Build (>=19045), and SHA256SUMS.txt integrity (if present).
      2. Checks Secure Boot state before installing test-signed kernel driver.
      3. Imports bundled RAMBoostFS-Root.cer into LocalMachine\Root and TrustedPublisher.
      4. Bootstraps Edge WebView2 Runtime & VC++ 2015-2022 x64 Redistributable (offline redist\ first, online fallback).
      5. Deploys bin\ (Host + Rust daemon + CLI), shaders\, web\, driver\, and offline_rollback.cmd.
      6. Registers RAMBlockCacheBridge scheduled task (SYSTEM) + BootLoopGuard safe baseline.
      7. Starts rbc-bridge-daemon.exe and verifies http://127.0.0.1:5199/api/health.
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
if (-not (Test-Path -LiteralPath (Join-Path $PackageRoot "bin")) -and (Test-Path -LiteralPath (Join-Path $ScriptDir "bin"))) {
    $PackageRoot = $ScriptDir
}
$LogDir      = Join-Path $env:ProgramData "RAMBlockCache\logs"
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$LogFile     = Join-Path $LogDir ("install_{0}.log" -f (Get-Date -Format "yyyyMMdd_HHmmss"))
$script:NeedsReboot = $false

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

function Test-SecureBootEnabled {
    try {
        if (Get-Command Confirm-SecureBootUEFI -ErrorAction SilentlyContinue) {
            return [bool](Confirm-SecureBootUEFI)
        }
    } catch { }
    try {
        $sb = (Get-ItemProperty -Path "HKLM:\SYSTEM\CurrentControlSet\Control\SecureBoot\State" -Name "UEFISecureBootEnabled" -ErrorAction SilentlyContinue).UEFISecureBootEnabled
        return ($sb -eq 1)
    } catch { }
    return $false
}

function Import-RootCertIfPresent {
    param([string]$Root)
    $cerCandidates = @(
        (Join-Path $Root "certs\RAMBoostFS-Root.cer"),
        (Join-Path $ScriptDir "..\certs\RAMBoostFS-Root.cer")
    )
    $cer = $cerCandidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $cer) {
        Write-Log "INFO" "No RAMBoostFS-Root.cer bundled; skipping certificate import."
        return
    }
    $certObj = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2($cer)
    $thumb = $certObj.Thumbprint
    Write-Log "INFO" "Ensuring root certificate ($thumb) in LocalMachine\Root & TrustedPublisher: $cer"
    foreach ($store in @("Cert:\LocalMachine\Root", "Cert:\LocalMachine\TrustedPublisher")) {
        if (Test-Path -LiteralPath (Join-Path $store $thumb)) {
            Write-Log "INFO" "Certificate already present in $store."
            continue
        }
        try {
            Import-Certificate -FilePath $cer -CertStoreLocation $store | Out-Null
        } catch {
            $storeName = Split-Path -Leaf $store
            & certutil.exe -addstore -f $storeName "$cer" | Out-Null
            if ($LASTEXITCODE -ne 0) {
                throw "Failed to import certificate into $storeName (certutil exit $LASTEXITCODE)."
            }
        }
    }
    Write-Log "OK" "RAMBoostFS-Root.cer imported into Trusted Root & Trusted Publisher."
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
            if ($relPath.Contains("..") -or [System.IO.Path]::IsPathRooted($relPath)) {
                throw "Unsafe manifest path rejected: $relPath"
            }
            $fullPath = Join-Path $Root ($relPath -replace '/', '\')
            if (-not (Test-Path -LiteralPath $fullPath)) {
                throw "Missing package file listed in SHA256SUMS.txt: $relPath"
            }
            # [FIX 2026-12-05] Get-FileHash lives in Microsoft.PowerShell.Utility. When
            # this script is started by powershell.exe (5.1) launched FROM a pwsh 7
            # session, the inherited PSModulePath makes 5.1 load the PS7 Utility module
            # (binary/syntax incompatible) and Get-FileHash disappears entirely:
            #   "无法将 Get-FileHash 项识别为 cmdlet ... CommandNotFoundException"
            # Use the .NET API so the integrity check works on any host, whether or
            # not a usable module path was inherited.
            $actual = $null
            $sha256 = [System.Security.Cryptography.SHA256]::Create()
            try {
                $fs = [System.IO.File]::OpenRead($fullPath)
                try {
                    $actual = ([BitConverter]::ToString($sha256.ComputeHash($fs)) -replace '-', '').ToLowerInvariant()
                } finally { $fs.Dispose() }
            } finally { $sha256.Dispose() }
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
    if (-not (Test-Path -LiteralPath $offlineSetup)) {
        $offlineSetup = Join-Path $PackageRoot "setup\redist\MicrosoftEdgeWebview2Setup.exe"
    }
    $installerToRun = $null

    if (Test-Path -LiteralPath $offlineSetup) {
        Write-Log "INFO" "Using bundled offline WebView2 installer: $offlineSetup"
        $installerToRun = $offlineSetup
    } else {
        $tempSetup = Join-Path $env:TEMP "MicrosoftEdgeWebview2Setup.exe"
        Write-Log "INFO" "Downloading Evergreen WebView2 Bootstrapper (timeout 30s)..."
        try {
            [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
            Invoke-WebRequest -Uri "https://go.microsoft.com/fwlink/p/?LinkId=2124703" -OutFile $tempSetup -UseBasicParsing -TimeoutSec 30
            $installerToRun = $tempSetup
        } catch {
            throw "WebView2 Runtime is missing and offline redist\MicrosoftEdgeWebview2Setup.exe was not bundled (online download failed: $($_.Exception.Message))."
        }
    }

    try {
        $proc = Start-Process -FilePath $installerToRun -ArgumentList "/silent /install" -Wait -PassThru
        if ($proc.ExitCode -notin @(0, -2147219198) -and -not (Test-WebView2Installed)) {
            throw "Failed to install Edge WebView2 Runtime (exit code: $($proc.ExitCode))."
        }
    } finally {
        if ($installerToRun -and $installerToRun.StartsWith($env:TEMP, [System.StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $installerToRun -Force -ErrorAction SilentlyContinue
        }
    }
    Write-Log "OK" "Microsoft Edge WebView2 Runtime installed successfully."
}

function Ensure-VcRedistX64 {
    if ([Environment]::Is64BitOperatingSystem -and
        (Test-Path -LiteralPath "$env:SystemRoot\System32\vcruntime140.dll") -and
        (Test-Path -LiteralPath "$env:SystemRoot\System32\vcruntime140_1.dll") -and
        (Test-Path -LiteralPath "$env:SystemRoot\System32\msvcp140.dll")) {
        Write-Log "OK" "Visual C++ 2015-2022 Runtime (vcruntime140_1.dll) already present."
        return
    }
    Write-Log "WARN" "Visual C++ 2015-2022 Redistributable not detected. Installing..."
    $offlineVc = Join-Path $ScriptDir "redist\vc_redist.x64.exe"
    if (-not (Test-Path -LiteralPath $offlineVc)) {
        $offlineVc = Join-Path $PackageRoot "setup\redist\vc_redist.x64.exe"
    }
    $vcInstaller = $null
    if (Test-Path -LiteralPath $offlineVc) {
        Write-Log "INFO" "Using bundled offline VC++ Redistributable: $offlineVc"
        $vcInstaller = $offlineVc
    } else {
        $tempVc = Join-Path $env:TEMP "vc_redist.x64.exe"
        Write-Log "INFO" "Downloading official vc_redist.x64.exe (timeout 30s)..."
        try {
            [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
            Invoke-WebRequest -Uri "https://aka.ms/vs/17/release/vc_redist.x64.exe" -OutFile $tempVc -UseBasicParsing -TimeoutSec 30
            $vcInstaller = $tempVc
        } catch {
            throw "VC++ Redistributable is missing and offline redist\vc_redist.x64.exe was not bundled (online download failed: $($_.Exception.Message))."
        }
    }
    try {
        $proc = Start-Process -FilePath $vcInstaller -ArgumentList "/install /quiet /norestart" -Wait -PassThru
        if ($proc.ExitCode -notin @(0, 1638, 3010)) {
            throw "VC++ Redistributable installation failed with exit code $($proc.ExitCode)."
        }
    } finally {
        if ($vcInstaller -and $vcInstaller.StartsWith($env:TEMP, [System.StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $vcInstaller -Force -ErrorAction SilentlyContinue
        }
    }
    if ($proc.ExitCode -eq 3010) { $script:NeedsReboot = $true }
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

    $buildPs1 = Join-Path $Root "build\build.ps1"
    if (Test-Path -LiteralPath $buildPs1) {
        $psExe = (Get-Command pwsh.exe -ErrorAction SilentlyContinue)
        if (-not $psExe) { $psExe = "powershell.exe" }
        & $psExe -NoProfile -ExecutionPolicy Bypass -File $buildPs1 -Target bridge-daemon
        if ($LASTEXITCODE -ne 0) { throw "build.ps1 -Target bridge-daemon failed." }
        & $psExe -NoProfile -ExecutionPolicy Bypass -File $buildPs1 -Target host-native-v11
        if ($LASTEXITCODE -ne 0) { throw "build.ps1 -Target host-native-v11 failed." }

        Copy-Item -LiteralPath (Join-Path $Root "src\bridge-daemon\target\release\rbc-bridge-daemon.exe") `
                  -Destination (Join-Path $OutBinDir "rbc-bridge-daemon.exe") -Force
        Copy-Item -LiteralPath (Join-Path $Root "src\host-native\build\RAMBlockCacheHost.exe") `
                  -Destination (Join-Path $OutBinDir "RAMBlockCacheHost.exe") -Force
        $builtShaders = Join-Path $Root "src\host-native\build\shaders"
        if (Test-Path -LiteralPath $builtShaders) {
            Copy-Item -LiteralPath $builtShaders -Destination (Join-Path $OutBinDir "shaders") -Recurse -Force
        }
        Copy-Item -LiteralPath (Join-Path $Root "src\host-native\shaders") -Destination (Join-Path $OutBinDir "shaders_src") -Recurse -Force
        foreach ($cli in @("src\ctl\ramboostctl.exe", "src\ctl\rbfeatctl.exe", "src\setup\ramboostsetup.exe")) {
            $fullCli = Join-Path $Root $cli
            if (Test-Path -LiteralPath $fullCli) {
                Copy-Item -LiteralPath $fullCli -Destination $OutBinDir -Force
            }
        }
        Write-Log "OK" "Compiled Release binaries and shaders via build.ps1 into $OutBinDir."
        return
    }

    throw "Neither prebuilt bin\ nor build\build.ps1 found at $Root."
}

function Initialize-BootGuardSafeBaseline {
    $paramKey = "HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters"
    New-Item -Path $paramKey -Force | Out-Null
    if ($null -eq (Get-ItemProperty -Path $paramKey -Name "HasConfiguredVolumes" -ErrorAction SilentlyContinue)) {
        New-ItemProperty -Path $paramKey -Name "HasConfiguredVolumes" -PropertyType DWord -Value 0 -Force | Out-Null
    }
    # [FIX 2026-12-05] 原实现只写 3 个孤立值（HasConfiguredVolumes / BootFailCount /
    # BootGuardVersion），把 FilterArmed / DeploySeq / DeployAck 留成「键缺失 = 0」。
    # 后果是真机事故（2026-12-05 13:51 重启后驱动直接脱离 IO 路径）：
    #   · boot_guard.ps1「未武装」分支的健康判据是
    #         $seq -gt 0 -and $seq -eq $ack
    #     seq=0 让它把这次部署判成「真半装（B-2）」，于是
    #         Set-ItemProperty UpperFilters  (摘掉 RAMBlockCache)
    #         Set-ItemProperty FilterArmed = 0
    #     ⇒ 下一次引导 PnP 不再对卷类调用 RbAddDevice ⇒ volumes:0 / ReadReq:0 /
    #       EffectiveCacheMB:0，缓存彻底不工作，且用户看不到任何报错。
    #   · 驱动侧 rbdriver.c RbBootFailLoad 的宽限判据是
    #         depSeq != 0 && depSeq != depAck
    #     depSeq=0 不进 grace；healthy/ticket 又都是 0 ⇒ 落到 else，BootFailCount += 1
    #     ⇒ boot_guard 见 BootFailCount>=1 继续 disarm，形成自我维持的失败循环，
    #       三次引导后进 SafeMode + self-disable。
    # 正确基线必须与 deploy.ps1 的武装态同型且自洽：
    #   FilterArmed=1（明确宣告「本机参与筛选」）
    #   DeploySeq = 上次值 + 1，DeployAck = 0（一次宽限：驱动不加 fails 且回写 ack）
    #   BootFailCount=0 / LastBootHealthy=0 / BootReachedUser=0（宽限窗口的诚实起点）
    # 这样一次引导即收敛：guard 见 BootFailCount=0 立即置票退出，驱动走 grace。
    $prevSeq = 0
    $curSeq = Get-ItemProperty -Path $paramKey -Name "DeploySeq" -ErrorAction SilentlyContinue
    if ($null -ne $curSeq -and $null -ne $curSeq.DeploySeq) {
        $prevSeq = [int]$curSeq.DeploySeq
    }
    New-ItemProperty -Path $paramKey -Name "FilterArmed"     -PropertyType DWord -Value 1 -Force | Out-Null
    New-ItemProperty -Path $paramKey -Name "DeploySeq"       -PropertyType DWord -Value ($prevSeq + 1) -Force | Out-Null
    New-ItemProperty -Path $paramKey -Name "DeployAck"       -PropertyType DWord -Value 0 -Force | Out-Null
    New-ItemProperty -Path $paramKey -Name "BootFailCount"   -PropertyType DWord -Value 0 -Force | Out-Null
    New-ItemProperty -Path $paramKey -Name "LastBootHealthy" -PropertyType DWord -Value 0 -Force | Out-Null
    New-ItemProperty -Path $paramKey -Name "BootReachedUser" -PropertyType DWord -Value 0 -Force | Out-Null
    New-ItemProperty -Path $paramKey -Name "BootGuardVersion" -PropertyType DWord -Value 11 -Force | Out-Null
    foreach ($defKv in @(
        @{ Name = "Enabled";           Value = 1 },
        @{ Name = "ReadCacheEnabled";  Value = 1 },
        @{ Name = "WriteCacheEnabled"; Value = 1 },
        @{ Name = "AutoMemory";        Value = 1 },
        @{ Name = "CacheSizeMB";       Value = 2048 },
        @{ Name = "CachePagingIo";     Value = 2 }
    )) {
        if ($null -eq (Get-ItemProperty -Path $paramKey -Name $defKv.Name -ErrorAction SilentlyContinue)) {
            New-ItemProperty -Path $paramKey -Name $defKv.Name -PropertyType DWord -Value $defKv.Value -Force | Out-Null
        }
    }
    Write-Log "OK" ("Initialized A4 BootLoopGuard baseline: HasConfiguredVolumes=0, BootFailCount=0, " +
                    "FilterArmed=1, DeploySeq={0}, DeployAck=0 (grace). " -f ($prevSeq + 1) +
                    "An all-zero FilterArmed/DeploySeq/DeployAck would be read as a half-install " +
                    "and boot_guard.ps1 would strip UpperFilters.")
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

    Import-RootCertIfPresent -Root $Root

    $sig = Get-AuthenticodeSignature -LiteralPath $sysFile.FullName
    $isSelfSigned = $sig.SignerCertificate -and ($sig.SignerCertificate.Subject -eq $sig.SignerCertificate.Issuer)
    Write-Log "INFO" "Driver signature status: $($sig.Status) (selfSigned=$isSelfSigned)"
    if ($sig.Status -ne "Valid" -or $isSelfSigned) {
        if (Test-SecureBootEnabled) {
            throw "Secure Boot is ENABLED on this machine. Test-signed kernel driver ($($sysFile.Name)) cannot load until Secure Boot is disabled in BIOS/UEFI."
        }
        $bcd = & bcdedit.exe /enum "{current}" 2>&1 | Out-String
        if ($bcd -notmatch "testsigning\s+Yes") {
            Write-Log "WARN" "TestSigning is OFF. Enabling TestSigning for next reboot..."
            & bcdedit.exe /set testsigning on | Out-Null
            if ($LASTEXITCODE -ne 0) {
                throw "Failed to enable testsigning (bcdedit exit $LASTEXITCODE). Ensure Secure Boot is disabled in BIOS/UEFI."
            }
            $script:NeedsReboot = $true
        }
    }

    $driverDest = Join-Path $TargetDir "driver"
    New-Item -ItemType Directory -Force -Path $driverDest | Out-Null
    $staleFiles = Get-ChildItem -LiteralPath $driverDest -Include *.inf,*.sys,*.cat,ramboostsetup.exe -File -ErrorAction SilentlyContinue
    foreach ($sf in $staleFiles) {
        try {
            Remove-Item -LiteralPath $sf.FullName -Force -ErrorAction Stop
        } catch {
            throw "Cannot remove stale driver file $($sf.FullName) (file may be locked by a running process): $($_.Exception.Message)"
        }
    }
    # [FIX 2026-12-05] -LiteralPath 不支持通配符：原来写
    #     Copy-Item -LiteralPath "$driverSrc\*" -Destination $driverDest -Recurse -Force
    # 这里 "*" 被当作字面文件名，复制静默失败（一个文件都没拷）。实测：
    #   -LiteralPath "src\*" -> copied=False（零文件）
    #   -Path          "src\*" -> copied=True
    # 后果链（客户机 2026-12-05 14:22 实测，Windows 11 家庭中文版 Build 26300）：
    #   复制失败 => $destInf 仍指向上次安装残留的**旧版完整 INF**（含 [Manufacturer]）
    #   => $isPnpInf 判成 true => 走 pnputil => 旧 INF 引用的文件已不存在
    #   => "无法添加驱动程序包: 指定的驱动程序包缺失或无效" => 整个安装失败。
    # 必须用 -Path（支持通配符），且复制后按哈希校验目标与源一致，否则后续所有
    # 判断都建立在旧文件上（fail-closed，不静默继续）。
    Copy-Item -Path (Join-Path $driverSrc '*') -Destination $driverDest -Recurse -Force

    $destInf = Join-Path $driverDest $infFile.Name
    if (-not (Test-Path -LiteralPath $destInf)) {
        throw "driver\ INF copy failed: $destInf missing after copy from $($infFile.FullName)."
    }
    # [FIX 2026-12-05] 用 .NET 算哈希（不依赖 PowerShell 模块，避免 PS7 会话下
    # Get-FileHash 不可用的老坑），确认落地的 INF 就是包里那份。
    function Get-Sha256Hex([string]$Path) {
        $sha = [System.Security.Cryptography.SHA256]::Create()
        try {
            $fs = [System.IO.File]::OpenRead($Path)
            try { return ([BitConverter]::ToString($sha.ComputeHash($fs)) -replace '-', '').ToLowerInvariant() }
            finally { $fs.Dispose() }
        } finally { $sha.Dispose() }
    }
    $srcInfSha = Get-Sha256Hex $infFile.FullName
    $dstInfSha = Get-Sha256Hex $destInf
    if ($srcInfSha -ne $dstInfSha) {
        throw ("driver\ INF copy mismatch: target $destInf ($dstInfSha) != source $($infFile.FullName) ($srcInfSha). " +
               "A stale INF from a previous install is still in place; delete $driverDest and retry.")
    }
    $destSys = Join-Path $driverDest $sysFile.Name
    if (-not (Test-Path -LiteralPath $destSys) -or (Get-Sha256Hex $sysFile.FullName) -ne (Get-Sha256Hex $destSys)) {
        throw "driver\ SYS copy mismatch or missing: $destSys does not match source $($sysFile.FullName)."
    }
    # 判据读**源** INF（包内那份），绝不读目标目录（可能被旧文件污染）。
    $infText = Get-Content -LiteralPath $infFile.FullName -Raw -ErrorAction SilentlyContinue
    if ($null -eq $infText) { throw "Cannot read source INF: $($infFile.FullName)" }
    $isPnpInf = ($infText -match '(?im)^\s*\[Manufacturer\]') -or ($infText -match '(?im)^\s*\[DefaultInstall')
    Write-Log "INFO" ("driver INF: $($infFile.Name) sha=$($srcInfSha.Substring(0,16)) isPnpInf=$isPnpInf (source-based)")
    if ($isPnpInf) {
        Write-Log "INFO" "Installing kernel driver package via pnputil: $destInf"
        $pnpOut = & pnputil.exe /add-driver "$destInf" /install 2>&1 | Out-String
        Write-Log "INFO" ($pnpOut.Trim())
        if ($LASTEXITCODE -notin @(0, 259, 3010)) {
            throw "pnputil driver installation failed (exit code $LASTEXITCODE): $pnpOut"
        }
        if ($LASTEXITCODE -eq 3010) { $script:NeedsReboot = $true }
    } else {
        Write-Log "INFO" "INF ($($infFile.Name)) is metadata-only (non-PnP class filter); deploying via native driver service installer..."
        $setupExe = @(
            (Join-Path $driverDest "ramboostsetup.exe"),
            (Join-Path $TargetDir "ramboostsetup.exe")
        ) | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1

        $installedByExe = $false
        if ($setupExe) {
            Write-Log "INFO" "Running native kernel setup engine: $setupExe /S"
            $pSetup = Start-Process -FilePath $setupExe -ArgumentList "/S" -Wait -PassThru -WindowStyle Hidden
            if ($pSetup.ExitCode -eq 0) {
                $installedByExe = $true
                $script:NeedsReboot = $true
                Write-Log "OK" "ramboostsetup.exe completed kernel driver registration."
            } else {
                Write-Log "WARN" "ramboostsetup.exe exited with $($pSetup.ExitCode); falling back to PowerShell native driver registration."
            }
        }

        if (-not $installedByExe) {
            $sysDest = Join-Path $env:SystemRoot "System32\drivers\RAMBlockCache.sys"
            $copiedLive = $false
            for ($t = 1; $t -le 5; $t++) {
                try {
                    Copy-Item -LiteralPath (Join-Path $driverDest $sysFile.Name) -Destination $sysDest -Force
                    $copiedLive = $true
                    break
                } catch {
                    Start-Sleep -Milliseconds 300
                }
            }
            if (-not $copiedLive) {
                $sysStage = "$sysDest.new"
                Copy-Item -LiteralPath (Join-Path $driverDest $sysFile.Name) -Destination $sysStage -Force
                $smKey = "HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager"
                $curPend = (Get-ItemProperty -Path $smKey -Name "PendingFileRenameOperations" -ErrorAction SilentlyContinue).PendingFileRenameOperations
                $newPend = @()
                if ($curPend) { $newPend += $curPend }
                $newPend += "\??\$sysStage"
                $newPend += "!\??\$sysDest"
                Set-ItemProperty -Path $smKey -Name "PendingFileRenameOperations" -Value ([string[]]$newPend) -Type MultiString
                Write-Log "WARN" "Driver image is currently in use; queued replacement on next reboot."
            }

            $svcExists = Get-Service -Name "RAMBlockCache" -ErrorAction SilentlyContinue
            if (-not $svcExists) {
                $scOut = & sc.exe create RAMBlockCache binPath= "System32\drivers\RAMBlockCache.sys" type= kernel start= demand error= normal 2>&1 | Out-String
                if ($LASTEXITCODE -ne 0) {
                    throw "sc.exe create RAMBlockCache failed (exit $LASTEXITCODE): $scOut"
                }
            }

            $ufKey = "HKLM:\SYSTEM\CurrentControlSet\Control\Class\{71a27cdd-812a-11d0-bec7-08002be2092f}"
            $curUf = (Get-ItemProperty -Path $ufKey -Name "UpperFilters" -ErrorAction SilentlyContinue).UpperFilters
            if ($null -eq $curUf) {
                New-ItemProperty -Path $ufKey -Name "UpperFilters" -PropertyType MultiString -Value @("RAMBlockCache") -Force | Out-Null
            } elseif ($curUf -notcontains "RAMBlockCache") {
                $nextUf = @($curUf | Where-Object { -not [string]::IsNullOrWhiteSpace($_) }) + @("RAMBlockCache")
                Set-ItemProperty -Path $ufKey -Name "UpperFilters" -Value ([string[]]$nextUf) -Type MultiString
            }

            $guardDst = Join-Path $env:ProgramData "RAMBoost"
            New-Item -ItemType Directory -Force -Path $guardDst | Out-Null
            foreach ($gs in @("boot_guard.ps1", "logon_disarm.ps1", "offline_rollback.cmd")) {
                $gsSrc = Join-Path $Root "scripts\$gs"
                if (-not (Test-Path -LiteralPath $gsSrc)) { $gsSrc = Join-Path $Root "src\scripts\$gs" }
                if (Test-Path -LiteralPath $gsSrc) {
                    Copy-Item -LiteralPath $gsSrc -Destination (Join-Path $guardDst $gs) -Force
                }
            }
            $psFull = Join-Path $env:SystemRoot "System32\WindowsPowerShell\v1.0\powershell.exe"
            foreach ($gt in @(
                @{ Name = "RAMBoostBootGuard";   Trig = "Startup"; Script = (Join-Path $guardDst "boot_guard.ps1") },
                @{ Name = "RAMBoostLogonDisarm"; Trig = "Logon";   Script = (Join-Path $guardDst "logon_disarm.ps1") }
            )) {
                if (Test-Path -LiteralPath $gt.Script) {
                    try {
                        $act = New-ScheduledTaskAction -Execute $psFull -Argument "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$($gt.Script)`""
                        $trg = if ($gt.Trig -eq "Startup") { New-ScheduledTaskTrigger -AtStartup } else { New-ScheduledTaskTrigger -AtLogOn }
                        $pri = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest
                        Register-ScheduledTask -TaskName $gt.Name -Action $act -Trigger $trg -Principal $pri -Force | Out-Null
                    } catch {
                        Write-Log "WARN" "ScheduledTask $($gt.Name) fallback skipped: $($_.Exception.Message)"
                    }
                }
            }

            $paramKey = "HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters"
            $testSignedVal = if ($sig.SignerCertificate -and ($sig.SignerCertificate.Subject -eq $sig.SignerCertificate.Issuer)) { 1 } else { 0 }
            New-ItemProperty -Path $paramKey -Name "TestSigned" -PropertyType DWord -Value $testSignedVal -Force | Out-Null
            if ($sig.SignerCertificate -and $sig.SignerCertificate.Subject) {
                New-ItemProperty -Path $paramKey -Name "Signer" -PropertyType String -Value $sig.SignerCertificate.Subject -Force | Out-Null
            }
            $script:NeedsReboot = $true
        }
    }
    & sc.exe failure RAMBlockCache reset= 86400 actions= restart/5000/restart/10000/none | Out-Null
    Write-Log "OK" "Kernel driver installed and failure recovery configured."
}

function Register-BridgeDaemonTask {
    param([string]$TargetDir)
    $daemonExe = Join-Path $TargetDir "rbc-bridge-daemon.exe"
    $webDir    = Join-Path $TargetDir "web"
    try {
        $action = New-ScheduledTaskAction -Execute $daemonExe -WorkingDirectory $TargetDir
        # [FIX 2026-12-05] 原来只有 -AtStartup + RestartOnFailure(RestartCount=3)。
        # 实测失效：daemon 被 taskkill / 关窗口后，任务进程结束，而 RestartOnFailure
        # 只在"任务启动失败"时重触发，覆盖不到"任务已结束"的常驻进程退出
        # （2026-12-05 15:00 daemon 退出后 10+ 分钟无人拉起，5199 无监听，界面打不开）。
        # 改为：AtStartup + 每 5 分钟周期触发 + IgnoreNew（已在跑则不重复起）+ 不限执行时长。
        # IgnoreNew 依赖 daemon 自身的单实例保护（端口占用即退出），因此不会堆积实例。
        $trigger = @(
            (New-ScheduledTaskTrigger -AtStartup),
            (New-ScheduledTaskTrigger -Once -At (Get-Date) -RepetitionInterval (New-TimeSpan -Minutes 5) -RepetitionDuration (New-TimeSpan -Days 3650))
        )
        $principal = New-ScheduledTaskPrincipal -UserId "SYSTEM" -LogonType ServiceAccount -RunLevel Highest
        $settings = New-ScheduledTaskSettingsSet -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries `
            -RestartCount 3 -RestartInterval (New-TimeSpan -Minutes 1) `
            -MultipleInstances IgnoreNew -ExecutionTimeLimit ([TimeSpan]::Zero)
        Register-ScheduledTask -TaskName "RAMBlockCacheBridge" -Action $action -Trigger $trigger -Principal $principal -Settings $settings -Force | Out-Null
        [Environment]::SetEnvironmentVariable("RBC_WEB_ROOT", $webDir, "Machine")
        Write-Log "OK" "Registered SYSTEM startup task RAMBlockCacheBridge (AtStartup + 5min watchdog, IgnoreNew, no time limit)."
    } catch {
        Write-Log "WARN" "Register-ScheduledTask failed ($($_.Exception.Message)); trying Schedule.Service COM..."
        try {
            $svc = New-Object -ComObject Schedule.Service
            $svc.Connect()
            $td = $svc.NewTask(0)
            $td.Principal.UserId = "NT AUTHORITY\SYSTEM"
            $td.Principal.LogonType = 5
            $td.Principal.RunLevel = 1
            $td.Settings.Enabled = $true
            $td.Settings.AllowDemandStart = $true
            $td.Settings.DisallowStartIfOnBatteries = $false
            $td.Settings.StopIfGoingOnBatteries = $false
            $td.Settings.MultipleInstances = 2
            $td.Settings.ExecutionTimeLimit = "PT0S"
            $trg = $td.Triggers.Create(8)
            $trg.Enabled = $true
            $trg2 = $td.Triggers.Create(1)
            $trg2.StartBoundary = (Get-Date).ToString("yyyy-MM-ddTHH:mm:ss")
            $trg2.Repetition.Interval = "PT5M"
            $trg2.Repetition.Duration = "P3650D"
            $trg2.Enabled = $true
            $act = $td.Actions.Create(0)
            $act.Path = $daemonExe
            $act.WorkingDirectory = $TargetDir
            $svc.GetFolder("\").RegisterTaskDefinition("RAMBlockCacheBridge", $td, 6, $null, $null, 5) | Out-Null
            [Environment]::SetEnvironmentVariable("RBC_WEB_ROOT", $webDir, "Machine")
            Write-Log "OK" "Registered SYSTEM startup task RAMBlockCacheBridge via Schedule.Service COM."
        } catch {
            Write-Log "WARN" "Schedule.Service COM failed ($($_.Exception.Message)); falling back to HKLM Run."
            $rk = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run"
            New-ItemProperty -Path $rk -Name "RAMBlockCacheBridge" -Value "`"$daemonExe`"" -Force | Out-Null
            [Environment]::SetEnvironmentVariable("RBC_WEB_ROOT", $webDir, "Machine")
        }
    }
}

function Create-ShortcutsAndUninstaller {
    param([string]$TargetDir, [string]$Root)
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
    $rollbackCmd = Join-Path $Root "scripts\offline_rollback.cmd"
    if (-not (Test-Path -LiteralPath $rollbackCmd)) {
        $rollbackCmd = Join-Path $Root "src\scripts\offline_rollback.cmd"
    }
    if (Test-Path -LiteralPath $rollbackCmd) {
        Copy-Item -LiteralPath $rollbackCmd -Destination (Join-Path $TargetDir "offline_rollback.cmd") -Force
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
    throw "Administrator privileges are required. Please run OneClick_Install.cmd."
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

function Copy-DirWithRetry {
    param([string]$Src, [string]$Dst)
    New-Item -ItemType Directory -Force -Path $Dst | Out-Null
    for ($try = 1; $try -le 3; $try++) {
        try {
            Get-ChildItem -LiteralPath $Src -Force | Copy-Item -Destination $Dst -Recurse -Force
            return
        } catch {
            if ($try -eq 3) { throw }
            Write-Log "WARN" "Copy retry $try/3 for $Dst ($($_.Exception.Message))..."
            Start-Sleep -Milliseconds (400 * $try)
        }
    }
}

Copy-DirWithRetry -Src $binStaging -Dst $InstallDir

$webPayload = Join-Path $PackageRoot "web"
if (-not (Test-Path -LiteralPath $webPayload)) {
    $webPayload = Join-Path $PackageRoot "src\ui\web\dist"
}
if (Test-Path -LiteralPath $webPayload) {
    $webDest = Join-Path $InstallDir "web"
    Copy-DirWithRetry -Src $webPayload -Dst $webDest
    Write-Log "OK" "Deployed Web UI assets to $webDest."
}

Initialize-BootGuardSafeBaseline
if (-not $SkipDriver) {
    Install-KernelDriverIfPresent -Root $PackageRoot -TargetDir $InstallDir
}
Create-ShortcutsAndUninstaller -TargetDir $InstallDir -Root $PackageRoot
Register-BridgeDaemonTask -TargetDir $InstallDir

$runKey = "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Run"
New-ItemProperty -Path $runKey -Name "RAMBlockCacheHost" -Value "`"$(Join-Path $InstallDir 'RAMBlockCacheHost.exe')`"" -Force | Out-Null

$daemonExe = Join-Path $InstallDir "rbc-bridge-daemon.exe"
$hostExe   = Join-Path $InstallDir "RAMBlockCacheHost.exe"
$env:RBC_WEB_ROOT = Join-Path $InstallDir "web"
foreach ($reqBin in @($hostExe, $daemonExe)) {
    if (-not (Test-Path -LiteralPath $reqBin)) { throw "Deployment verification failed: missing $reqBin" }
}
try {
    $busyConns = Get-NetTCPConnection -LocalPort 5199 -State Listen -ErrorAction SilentlyContinue
    foreach ($c in $busyConns) {
        if ($c.OwningProcess -gt 4) { Stop-Process -Id $c.OwningProcess -Force -ErrorAction SilentlyContinue }
    }
} catch { }
$daemonErrLog = Join-Path $LogDir "daemon_boot_stderr.log"
Write-Log "INFO" "Starting native Rust control daemon: $daemonExe"
Start-Process -FilePath $daemonExe -WorkingDirectory $InstallDir -WindowStyle Hidden -RedirectStandardError $daemonErrLog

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
    $errHint = if (Test-Path -LiteralPath $daemonErrLog) { (Get-Content -LiteralPath $daemonErrLog -Raw -ErrorAction SilentlyContinue) } else { "" }
    throw "Bridge daemon failed to respond on http://127.0.0.1:5199/api/health within 5 seconds. $errHint"
}

if (-not $NoLaunch) {
    Write-Log "INFO" "Launching RAMBlockCacheHost.exe..."
    Start-Process -FilePath $hostExe -WorkingDirectory $InstallDir
}

if ($script:NeedsReboot) {
    Write-Log "WARN" "A system reboot is required for the kernel driver / TestSigning changes to take effect."
}
Write-Log "OK" "RAMBlockCache V11.0 installation finished cleanly. Log saved to $LogFile"
