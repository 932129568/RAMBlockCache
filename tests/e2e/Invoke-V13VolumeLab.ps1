#Requires -Version 7.2
# Non-elevated checks by default. -Run creates exactly one new, temporary
# file-backed disk and uses only the V13 manual attachment on that disk.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$Python,
    [Parameter(Mandatory)][ValidatePattern('^[0-9A-Fa-f]{64}$')][string]$ExpectedManifest,
    [Parameter(Mandatory)][string]$Audit,
    [switch]$Compare,
    [switch]$IncludeTar,
    [switch]$Run
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if ($IncludeTar -and (!$Compare -or !(Test-Path -LiteralPath "$env:SystemRoot/System32/tar.exe"))) {
    throw 'IncludeTar requires Compare and the Windows tar executable'
}
$service = 'RAMBlockCacheV13Flt'
$serviceKey = "HKLM:\SYSTEM\CurrentControlSet\Services\$service"
$pkg = (Resolve-Path -LiteralPath $Package).Path
$inf = Join-Path $pkg "$service.inf"
$catalog = Join-Path $pkg "$service.cat"
$manifest = Join-Path $pkg 'package.json'
$test = Join-Path $PSScriptRoot 'v13_volume_smoke.py'
$flt = Join-Path $env:SystemRoot 'System32/fltmc.exe'
$toolchain = (Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../build/sources.manifest.json') -Raw | ConvertFrom-Json).toolchain
$verify = Join-Path $toolchain.winSdkRoot "bin/$($toolchain.winSdkVersion)/x64/signtool.exe"
function Invoke-CheckedNative([string]$exe, [string[]]$arguments) {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "$exe failed ($LASTEXITCODE)" }
}
function Test-DriverRunning([string]$Name) {
    $driver = Get-CimInstance Win32_SystemDriver -Filter "Name='$Name'"
    return ($null -ne $driver -and $driver.State -ne 'Stopped')
}
function Get-LabInstallationState {
    $store = Join-Path $env:SystemRoot 'System32/DriverStore/FileRepository'
    $packages = @(Get-ChildItem -LiteralPath $store -Filter "$service.inf_*" -Directory)
    $entry = if (Test-Path -LiteralPath $serviceKey) { Get-ItemProperty -LiteralPath $serviceKey }
    [pscustomobject]@{
        servicePresent = $null -ne $entry
        pendingDelete = $entry.DeleteFlag -eq 1
        startType = $entry.Start
        packages = $packages.Count
    }
}
function Connect-LabFilter {
    $target = Get-Partition -DriveLetter $part.DriveLetter
    if ($target.DiskNumber -ne (Get-DiskImage -ImagePath $image | Get-Disk).Number -or
        (Get-Volume -DriveLetter $part.DriveLetter).FileSystemLabel -ne $label) { throw 'Mount changed' }
    Invoke-CheckedNative $flt @('attach',$service,$drive)
}
function Assert-LabAttachment {
    $instances = @(Invoke-CheckedNative $flt @('instances','-f',$service))
    $instances | Write-Output
    if (($instances -match 'C:') -or !($instances -match [regex]::Escape($drive))) {
        throw 'Unexpected filter attachment'
    }
}
function Assert-LabReady {
    if ([Environment]::OSVersion.Version.Build -lt 26100) { throw 'Requires Windows 11 24H2 or newer' }
    if ((Get-FileHash -LiteralPath $manifest).Hash -ne $ExpectedManifest) { throw 'Manifest changed' }
    $m = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
    if ($m.format -ne 'RAMBlockCache-V13-Lab' -or $m.service -ne $service -or
        $m.version -ne '13.0.0.5' -or !$m.signer) { throw 'Expected the signed V13 lab package' }
    foreach ($ext in 'sys','inf','cat') {
        $path = Join-Path $pkg "$service.$ext"
        if ((Get-FileHash -LiteralPath $path).Hash -ne $m.$ext) { throw "$ext changed" }
        if ($ext -ne 'inf') {
            $signature = Get-AuthenticodeSignature -LiteralPath $path
            if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Thumbprint -ne $m.signer) {
                throw "Signature rejected for $ext"
            }
        }
        if ($ext -ne 'cat') { Invoke-CheckedNative $verify @('verify','/pa','/c',$catalog,$path) }
    }
    $state = Get-LabInstallationState
    if ($state.pendingDelete) {
        $boot = (Get-CimInstance Win32_OperatingSystem).LastBootUpTime.ToString('o')
        throw ("V13 service pending deletion (DeleteFlag=1, Start=$($state.startType), " +
               "packages=$($state.packages)). Last Windows boot $boot. Sleep/resume does not restart Windows.")
    }
    if ($state.servicePresent -or $state.packages) {
        throw 'V13 already installed or staged. Do not replace an existing installation.'
    }
    if ((Test-DriverRunning 'RAMBlockCacheFlt') -or (Test-DriverRunning 'RAMBlockCache')) {
        throw 'Another RAMBlockCache driver is active'
    }
    Invoke-CheckedNative $Python @('-B','-E','-s',$test,'--help')
    Write-Host 'PASS: V13 preflight'
}
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class LabDriverPackage {
    [DllImport("newdev.dll", CharSet=CharSet.Unicode, ExactSpelling=true, SetLastError=true)]
    public static extern bool DiInstallDriverW(IntPtr window, string inf, uint flags, out bool reboot);
    [DllImport("newdev.dll", CharSet=CharSet.Unicode, ExactSpelling=true, SetLastError=true)]
    public static extern bool DiUninstallDriverW(IntPtr window, string inf, uint flags, out bool reboot);
}
'@
if (!$Run) { Assert-LabReady; return }
if (!([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Administrator token required' }
if (Test-Path -LiteralPath $Audit) { throw 'Use a fresh audit directory' }
New-Item -Path $Audit -ItemType Directory | Out-Null
Start-Transcript -LiteralPath (Join-Path $Audit 'run.log') | Out-Null
$id = [guid]::NewGuid().ToString('N')
$image = Join-Path $Audit "$id.vhdx"
$created = $mounted = $installed = $attached = $passed = $false
$reboot = $false
$remaining = $null
$clean = $true
try {
    Assert-LabReady
    if ($image -match '[^ -~]|"' -or (Test-Path -LiteralPath $image)) { throw 'Use a new ASCII lab path' }
    $script = Join-Path $Audit 'create.txt'
    # DiskPart only creates a NEW image. Never select a numbered disk or partition.
    ('create vdisk file="' + $image + '" maximum=128 type=expandable') |
        Set-Content -LiteralPath $script -Encoding ascii
    Invoke-CheckedNative "$env:SystemRoot/System32/diskpart.exe" @('/s',$script)
    $created = $true
    Mount-DiskImage -ImagePath $image -NoDriveLetter -StorageType VHDX | Out-Null
    $mounted = $true
    $disk = Get-DiskImage -ImagePath $image | Get-Disk
    if (@($disk).Count -ne 1 -or $disk.IsBoot -or $disk.IsSystem -or $disk.Number -eq 0 -or
        $disk.PartitionStyle -ne 'RAW' -or $disk.Size -ne 128MB -or
        $disk.CimInstanceProperties['BusType'].Value -ne 15) {
        throw 'Image is not a new, file-backed lab disk'
    }
    $disk | Format-List Number,BusType,PartitionStyle,IsBoot,IsSystem,Size
    Initialize-Disk -InputObject $disk -PartitionStyle MBR
    $letter = @('V','T','R','S','X','Y','Z') | Where-Object {
        "$($_):\" -notin [Environment]::GetLogicalDrives()
    } | Select-Object -First 1
    if (!$letter) { throw 'No unused lab drive letter' }
    $part = New-Partition -InputObject $disk -UseMaximumSize -DriveLetter $letter
    $fresh = Get-DiskImage -ImagePath $image | Get-Disk
    if (!$part.DriveLetter -or $part.DiskNumber -ne $fresh.Number -or $fresh.Path -ne $disk.Path -or
        $fresh.IsBoot -or $fresh.IsSystem -or $part.Size -gt 128MB) {
        throw 'New partition identity mismatch'
    }
    $drive = "$($part.DriveLetter):"
    if ($drive -eq $env:SystemDrive -or $drive -eq 'C:') { throw 'System disk forbidden' }
    $label = 'RBC-' + $id.Substring(0,10)
    Format-Volume -Partition $part -FileSystem NTFS -NewFileSystemLabel $label -Confirm:$false | Out-Null
    $vol = Get-Volume -DriveLetter $part.DriveLetter
    if ($vol.FileSystemLabel -ne $label -or $vol.FileSystem -ne 'NTFS') { throw 'Test volume mismatch' }
    $root = "$drive\RBC-V13-$id"
    [IO.Directory]::CreateDirectory($root) | Out-Null
    Write-Host "Created isolated volume $drive"
    # Keep the writable control on its own file. After the control, detach
    # this image and remount it read-only without purging global caches.
    $prepare = @('-B','-E','-s',$test,$root,'--prepare')
    if ($IncludeTar) { $prepare += '--tar' }
    Invoke-CheckedNative $Python $prepare
    $reboot = $false
    if (![LabDriverPackage]::DiInstallDriverW([IntPtr]::Zero,$inf,0,[ref]$reboot)) {
        throw [ComponentModel.Win32Exception]::new([Runtime.InteropServices.Marshal]::GetLastWin32Error())
    }
    $installed = $true
    if ($reboot) { throw 'Installation requested a reboot. No restart will be performed.' }
    $instance = Get-ItemProperty -LiteralPath "$serviceKey\Parameters\Instances\$service Instance"
    if ($instance.Flags -ne 1 -or $instance.Altitude -ne '370030.13' -or
        (Get-ItemProperty -LiteralPath $serviceKey).Start -ne 3) { throw 'Not manual-only' }
    if (Test-DriverRunning $service) { Invoke-CheckedNative $flt @('unload',$service) }
    New-ItemProperty -LiteralPath $serviceKey -Name EnableTelemetry -PropertyType DWord -Value 1 -Force | Out-Null
    New-ItemProperty -LiteralPath $serviceKey -Name ReadOnlyVolumeLab -PropertyType DWord -Value 1 -Force | Out-Null
    Invoke-CheckedNative $flt @('load',$service)

    if ((Get-DiskImage -ImagePath $image | Get-Disk).IsReadOnly) { throw 'Expected writable control' }
    Connect-LabFilter
    $attached = $true
    Assert-LabAttachment
    Invoke-CheckedNative $Python @('-B','-E','-s',$test,$root,'--writable-control',
        '--journal',(Join-Path $Audit 'control.jsonl'))
    Invoke-CheckedNative $flt @('detach',$service,$drive)
    $attached = $false
    Dismount-DiskImage -ImagePath $image | Out-Null
    $mounted = $false
    Mount-DiskImage -ImagePath $image -StorageType VHDX -Access ReadOnly -NoDriveLetter | Out-Null
    $mounted = $true
    $fresh = Get-DiskImage -ImagePath $image | Get-Disk
    if (@($fresh).Count -ne 1 -or !$fresh.IsReadOnly -or $fresh.IsSystem -or $fresh.IsBoot -or $fresh.Size -ne 128MB -or
        $fresh.CimInstanceProperties['BusType'].Value -ne 15) { throw 'Wrong disk after remount' }
    $part = $fresh | Get-Partition
    if (@($part).Count -ne 1 -or ($part | Get-Volume).FileSystemLabel -ne $label) {
        throw 'Wrong partition after remount'
    }
    if (!$part.DriveLetter -or [int][char]$part.DriveLetter -eq 0) {
        Set-Partition -InputObject $part -NewDriveLetter $letter
        $part = $fresh | Get-Partition
    }
    if ($part.DriveLetter -ne $letter -or !(Test-Path -LiteralPath $root)) {
        throw 'Lab mount changed after remount'
    }
    Write-Host "Remounted $drive read-only with the prepared fixture set"
    Connect-LabFilter
    $attached = $true
    Assert-LabAttachment
    Invoke-CheckedNative $Python @('-B','-E','-s',$test,$root,
        '--journal',(Join-Path $Audit 'measurements.jsonl'))
    if ($Compare) {
        # Exclude the initial correctness pass. Pair identical, already prepared
        # fixtures on one read-only mount. No system cache purge or driver reload.
        foreach ($pair in 1..4) {
            $modes = if ($pair % 2) { 'detached','attached' } else { 'attached','detached' }
            foreach ($mode in $modes) {
                $diskNow = Get-DiskImage -ImagePath $image | Get-Disk
                if (!$diskNow.IsReadOnly -or $diskNow.IsBoot -or $diskNow.IsSystem -or
                    $diskNow.Number -ne $fresh.Number -or $diskNow.Path -ne $fresh.Path -or
                    (Get-Partition -DriveLetter $letter).DiskNumber -ne $diskNow.Number -or
                    (Get-Volume -DriveLetter $letter).FileSystemLabel -ne $label) { throw 'Lab volume changed' }
                $journal = Join-Path $Audit "pair-$pair-$mode.jsonl"
                $trial = @('-B','-E','-s',$test,$root,'--journal',$journal,'--pair',"$pair")
                if ($IncludeTar) { $trial += '--tar' }
                if ($mode -eq 'attached') {
                    if (!$attached) {
                        Connect-LabFilter
                        $attached = $true
                    }
                    Assert-LabAttachment
                } else {
                    if ($attached) {
                        Invoke-CheckedNative $flt @('detach',$service,$drive)
                        $attached = $false
                    }
                    $instances = @(Invoke-CheckedNative $flt @('instances'))
                    if (!$instances -or ($instances -match [regex]::Escape($service))) {
                        throw 'Unexpected instance during detached control'
                    }
                    $trial += '--detached'
                }
                Write-Host "Pair $pair $mode"
                Invoke-CheckedNative $Python $trial
            }
        }
        $analysis = @('-B','-E','-s',(Join-Path $PSScriptRoot 'v13_volume_pairs.py'),$Audit)
        if ($IncludeTar) { $analysis += '--tar' }
        Invoke-CheckedNative $Python $analysis |
            Tee-Object -FilePath (Join-Path $Audit 'pairs.json')
    }
    $passed = $true
} catch {
    Write-Host $_.Exception.Message $_.ScriptStackTrace
} finally {
    # Clean up only things created in this run. Unload even if detach failed.
    if ($attached) {
        try { Invoke-CheckedNative $flt @('detach',$service,$drive) }
        catch { Write-Host "Detach failed: $_" }
    }
    if ($installed) {
        try {
            if (Test-DriverRunning $service) { Invoke-CheckedNative $flt @('unload',$service) }
            if (Test-DriverRunning $service) { throw 'V13 remains loaded' }
            $reboot = $false
            if (![LabDriverPackage]::DiUninstallDriverW([IntPtr]::Zero,$inf,0,[ref]$reboot)) {
                throw [ComponentModel.Win32Exception]::new([Runtime.InteropServices.Marshal]::GetLastWin32Error())
            }
            for ($i=0; $i -lt 10 -and (Test-Path -LiteralPath $serviceKey); $i++) { Start-Sleep -Milliseconds 300 }
            $remaining = Get-LabInstallationState
            if ($reboot -or $remaining.servicePresent -or $remaining.packages) {
                Write-Host ($remaining | ConvertTo-Json -Compress)
                throw 'Uninstall pending. No restart performed.'
            }
            Write-Host 'PASS: V13 removed'
        } catch { $clean = $false; Write-Host "Driver cleanup: $_" }
    }
    try {
        if ($mounted) { Dismount-DiskImage -ImagePath $image | Out-Null }
        if ($created -and (Test-Path -LiteralPath $image)) {
            if ((Get-DiskImage -ImagePath $image).Attached) { throw 'Image still mounted' }
            Remove-Item -LiteralPath $image -Force
            Write-Host 'PASS: temporary disk removed'
        }
    } catch { $clean = $false; Write-Host "Image cleanup: $_" }
    Stop-Transcript | Out-Null
    @{ passed=$passed; cleanup=$clean; restartRequestedByInstaller=$reboot; afterUninstall=$remaining } |
        ConvertTo-Json | Set-Content -LiteralPath (Join-Path $Audit 'result.json')
}
if (!$clean -or !$passed) { exit 1 }
