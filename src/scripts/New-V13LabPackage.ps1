# Build an isolated test package. No service operations or trust-store changes.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [ValidatePattern('^[0-9a-fA-F]{40}$')][string]$LabSigner,
    [ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExpectedUnsignedHash
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../build/paths.ps1')
$v = $Manifest.targets.v13
$name = $v.service
if ($name -ne 'RAMBlockCacheV13Flt') { throw 'Unexpected lab service name' }
$build = Get-RepoPath 'src/minifilter/x64/V13/lab'
$unsigned = Join-Path $build "$name.sys"
$hash = (Get-FileHash -LiteralPath $unsigned).Hash
if ($ExpectedUnsignedHash -and $ExpectedUnsignedHash -ne $hash) { throw 'Unexpected unsigned image' }
if ($LabSigner -and !$ExpectedUnsignedHash) { throw 'Signing requires the reviewed unsigned SYS hash' }
# Check the linked image, not just the INF version. A stale .4 image after
# a partial build must never be packaged as the corrected laboratory driver.
$dumpbin = Join-Path $Msvc 'bin/Hostx64/x64/dumpbin.exe'
if (!(Test-Path -LiteralPath $dumpbin) -and $env:VCToolsInstallDir) {
    $dumpbin = Join-Path $env:VCToolsInstallDir 'bin/Hostx64/x64/dumpbin.exe'
}
$imports = & $dumpbin /nologo /imports $unsigned
if ($LASTEXITCODE -ne 0 -or !$imports -or ($imports -match '\bFltLockUserBuffer\s*$')) {
    throw 'Cannot confirm isolated V13 user MDLs. Refusing to package this image.'
}
foreach ($symbol in 'FltGetRequestorProcess','IoAllocateMdl','MmProbeAndLockPages','MmUnlockPages','IoFreeMdl') {
    if (!($imports -match ("\b" + $symbol + '\s*$'))) { throw "V13 is missing $symbol" }
}
$infText = [IO.File]::ReadAllText((Join-Path $build "$name.inf"))
$expected = [IO.File]::ReadAllText((Get-RepoPath $v.infTemplate))
$expected = $expected.Replace('@DATE@', $v.driverDate).Replace('@VERSION@', $v.driverVersion)
$expected = $expected.Replace('@SERVICE@', $name).Replace('@ALTITUDE@', $v.testAltitude)
if ($infText.Replace("`r",'') -cne $expected.Replace("`r",'')) {
    throw 'Lab INF is out of date. Rebuild v13-minifilter.'
}
$out = [IO.Path]::GetFullPath($OutputDirectory)
if (Test-Path -LiteralPath $out) { throw 'Output directory must be new' }
$infverif = Join-Path $WinSdk "Tools/$SdkVer/x64/InfVerif.exe"
$inf2cat = Join-Path $WinSdk "bin/$SdkVer/x86/Inf2Cat.exe"
$signtool = Join-Path $WinSdk "bin/$SdkVer/x64/signtool.exe"
function Invoke-LabTool([string]$Program, [string[]]$Arguments) {
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program failed ($LASTEXITCODE)" }
}
if ($LabSigner) {
    $cert = Get-Item -LiteralPath "Cert:/CurrentUser/My/$LabSigner"
    if (!$cert.HasPrivateKey -or $cert.Subject -notmatch '^CN=RAMBlockCache V1[23] Lab\b' -or
        $cert.NotBefore -gt (Get-Date) -or $cert.NotAfter -le (Get-Date)) {
        throw 'Only a current RAMBlockCache lab certificate can be used'
    }
}
New-Item -ItemType Directory -Path $out | Out-Null
$sys = Join-Path $out "$name.sys"
$inf = Join-Path $out "$name.inf"
$cat = Join-Path $out "$name.cat"
Copy-Item -LiteralPath $unsigned -Destination $sys
Copy-Item -LiteralPath (Join-Path $build "$name.inf") -Destination $inf
if ((Get-FileHash -LiteralPath $sys).Hash -ne $hash -or [IO.File]::ReadAllText($inf) -cne $infText) {
    throw 'Build output changed during staging'
}
Invoke-LabTool $infverif @('/w', $inf)
if ($LabSigner) {
    Invoke-LabTool $signtool @('sign','/fd','SHA256','/sha1',$LabSigner,$sys)
}
Invoke-LabTool $inf2cat @("/driver:$out",'/os:10_GE_X64','/uselocaltime')
if ($LabSigner) {
    Invoke-LabTool $signtool @('sign','/fd','SHA256','/sha1',$LabSigner,$cat)
    foreach ($file in $sys,$cat) {
        $signature = Get-AuthenticodeSignature -LiteralPath $file
        if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Thumbprint -ne $LabSigner) {
            throw "Invalid signature on $file"
        }
    }
    foreach ($member in $sys,$inf) {
        Invoke-LabTool $signtool @('verify','/pa','/c',$cat,$member)
    }
}
[ordered]@{
    format = 'RAMBlockCache-V13-Lab'
    version = $v.driverVersion
    service = $name
    unsigned_build_sha256 = $hash
    sys = (Get-FileHash -LiteralPath $sys).Hash
    inf = (Get-FileHash -LiteralPath $inf).Hash
    cat = (Get-FileHash -LiteralPath $cat).Hash
    signer = $LabSigner
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $out 'package.json') -Encoding utf8
Write-Host "Validated $name $($v.driverVersion) at $out"
