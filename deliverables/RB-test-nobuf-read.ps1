# RAMBlockCache — SyncReadFill=1 验证脚本（FILE_FLAG_NO_BUFFERING 非分页读）
#
# 用途：绕过 Windows 的 Cc 页缓存，直接对卷发【非分页】读 IRP，
#       这样才能命中 SyncReadFill=1 覆盖的那条路径。
#
# 为什么必须用 FILE_FLAG_NO_BUFFERING：
#   普通 ReadFile -> Ntfs -> CcCopyRead -> IRP_PAGING_IO（分页 IRP）
#   =1 只处理【非分页】读，普通 ReadFile 根本进不来。
#
# 约束（NO_BUFFERING 的硬要求，违反会 ERROR_INVALID_PARAMETER）：
#   1) 文件偏移必须 512 字节对齐
#   2) 读长度必须 512 字节对齐
#   3) 缓冲区内存地址必须 512 字节对齐
#
# 用法：
#   pwsh -File RB-test-nobuf-read.ps1
#   pwsh -File RB-test-nobuf-read.ps1 -OffsetMB 6000 -ReadMB 64

param(
    [string]$File   = 'F:\Ollama\models\blobs\sha256-3c13133469e431312fffb8b1d9c85ae42199e6bb5746ea1da84e8ddf2097d73c',
    [int]$OffsetMB  = 6000,
    [int]$ReadMB    = 64,
    [int]$ChunkKB   = 256
)

$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class NoBuf
{
    const uint GENERIC_READ            = 0x80000000;
    const uint FILE_SHARE_READ         = 0x00000001;
    const uint OPEN_EXISTING           = 3;
    const uint FILE_FLAG_NO_BUFFERING  = 0x20000000;
    const uint FILE_FLAG_SEQUENTIAL_SCAN = 0x08000000;
    const uint FILE_BEGIN              = 0;
    const uint MEM_COMMIT              = 0x1000;
    const uint MEM_RESERVE             = 0x2000;
    const uint PAGE_READWRITE          = 0x04;
    const uint MEM_RELEASE             = 0x8000;

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    static extern IntPtr CreateFileW(string name, uint access, uint share,
                                     IntPtr sec, uint disp, uint flags, IntPtr tmpl);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool ReadFile(IntPtr h, IntPtr buf, uint len, out uint read, IntPtr ov);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool CloseHandle(IntPtr h);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetFilePointerEx(IntPtr h, long dist, out long newPos, uint method);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern IntPtr VirtualAlloc(IntPtr addr, UIntPtr size, uint type, uint protect);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool VirtualFree(IntPtr addr, UIntPtr size, uint type);

    // 返回 0 成功，否则 Win32 错误码
    public static int Run(string path, long offset, int totalBytes, int chunkBytes,
                          out long bytesRead, out double seconds)
    {
        bytesRead = 0;
        seconds = 0;
        IntPtr h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, IntPtr.Zero,
                               OPEN_EXISTING,
                               FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN,
                               IntPtr.Zero);
        if (h == new IntPtr(-1)) return Marshal.GetLastWin32Error();

        // 512 对齐的缓冲：VirtualAlloc 返回页对齐（4KB），天然满足 512 对齐
        int chunk = chunkBytes;
        IntPtr buf = VirtualAlloc(IntPtr.Zero, (UIntPtr)chunk, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (buf == IntPtr.Zero) { CloseHandle(h); return 3000; }

        long dummy;
        if (!SetFilePointerEx(h, offset, out dummy, FILE_BEGIN)) {
            int e = Marshal.GetLastWin32Error();
            VirtualFree(buf, UIntPtr.Zero, MEM_RELEASE);
            CloseHandle(h);
            return e;
        }

        var sw = System.Diagnostics.Stopwatch.StartNew();
        long got = 0;
        uint rd;
        while (got < totalBytes) {
            if (!ReadFile(h, buf, (uint)chunk, out rd, IntPtr.Zero)) {
                int e = Marshal.GetLastWin32Error();
                sw.Stop();
                VirtualFree(buf, UIntPtr.Zero, MEM_RELEASE);
                CloseHandle(h);
                bytesRead = got;
                seconds = sw.Elapsed.TotalSeconds;
                return e;
            }
            if (rd == 0) break;
            got += rd;
        }
        sw.Stop();
        bytesRead = got;
        seconds = sw.Elapsed.TotalSeconds;
        VirtualFree(buf, UIntPtr.Zero, MEM_RELEASE);
        CloseHandle(h);
        return 0;
    }
}
'@

function Rpc($m, $pp) {
    $b = @{ method = $m }
    if ($null -ne $pp) { $b.params = $pp }
    try {
        Invoke-RestMethod -Uri 'http://127.0.0.1:5199/rb/rpc' -Method Post `
            -ContentType 'application/json' -Body ($b | ConvertTo-Json -Depth 6 -Compress) -TimeoutSec 60
    } catch { @{ status = -1; error = $_.Exception.Message } }
}

# ---- 前置检查 ----
$p = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'
$srf = Get-ItemProperty $p -Name SyncReadFill -EA SilentlyContinue
$srfVal = if ($null -eq $srf) { 0 } else { [int]$srf.SyncReadFill }
Write-Host ("=== 前置检查 ===")
Write-Host ("  SyncReadFill = {0}  (本脚本要求 >= 1)" -f $srfVal)
Write-Host ("  CachePagingIo = {0}" -f (Get-ItemProperty $p -Name CachePagingIo -EA SilentlyContinue).CachePagingIo)
Write-Host ("  file = {0}" -f $File)
if (-not (Test-Path $File)) { Write-Host "  [FATAL] 文件不存在"; exit 2 }
if ($srfVal -lt 1) { Write-Host "  [WARN] SyncReadFill=0，本次读走的是 313 基线路径，不会进回填逻辑" }

$offset = [int64]$OffsetMB * 1MB
$total  = [int]$ReadMB * 1MB
$chunk  = [int]$ChunkKB * 1KB

# NO_BUFFERING 硬约束校验
foreach ($pair in @(@('offset', $offset), @('total', $total), @('chunk', $chunk))) {
    if ($pair[1] % 512 -ne 0) { Write-Host ("  [FATAL] {0}={1} 非 512 对齐" -f $pair[0], $pair[1]); exit 3 }
}

$b0 = (Rpc 1 $null).data
Write-Host ("`nBEFORE: ReadReq={0} ReadBytes={1:N0} ReadHit={2} Chunk={3} Cur={4:N0}" -f `
    $b0.ReadReq, $b0.ReadBytes, $b0.ReadHit, $b0.ChunkCount, $b0.CurBytes)

# ---- PASS1（冷）----
$read1 = 0L; $sec1 = 0.0
$rc1 = [NoBuf]::Run($File, $offset, $total, $chunk, [ref]$read1, [ref]$sec1)
if ($rc1 -ne 0) { Write-Host ("  [FATAL] PASS1 失败 rc={0} ({1})" -f $rc1, [ComponentModel.Win32Exception]::new($rc1).Message); exit 4 }
$b1 = (Rpc 1 $null).data
$mbs1 = if ($sec1 -gt 0) { ($read1 / 1MB) / $sec1 } else { 0 }
Write-Host ("`nPASS1 (nobuf, cold): {0:N0} MB / {1:N3} s = {2:N0} MB/s" -f ($read1/1MB), $sec1, $mbs1)
Write-Host ("  dReadReq={0}  dReadBytes={1:N1}MB  dHit={2}  dHitBytes={3:N1}MB  dChunk={4}  dCur={5:N1}MB" -f `
    ($b1.ReadReq - $b0.ReadReq), (($b1.ReadBytes - $b0.ReadBytes)/1MB),
    ($b1.ReadHit - $b0.ReadHit), (($b1.ReadHitBytes - $b0.ReadHitBytes)/1MB),
    ($b1.ChunkCount - $b0.ChunkCount), (($b1.CurBytes - $b0.CurBytes)/1MB))

Start-Sleep -Milliseconds 800

# ---- PASS2（热）----
$read2 = 0L; $sec2 = 0.0
$rc2 = [NoBuf]::Run($File, $offset, $total, $chunk, [ref]$read2, [ref]$sec2)
if ($rc2 -ne 0) { Write-Host ("  [FATAL] PASS2 失败 rc={0}" -f $rc2); exit 5 }
$b2 = (Rpc 1 $null).data
$mbs2 = if ($sec2 -gt 0) { ($read2 / 1MB) / $sec2 } else { 0 }
Write-Host ("`nPASS2 (nobuf, warm): {0:N0} MB / {1:N3} s = {2:N0} MB/s" -f ($read2/1MB), $sec2, $mbs2)
Write-Host ("  dReadReq={0}  dReadBytes={1:N1}MB  dHit={2}  dHitBytes={3:N1}MB  dChunk={4}  dCur={5:N1}MB" -f `
    ($b2.ReadReq - $b1.ReadReq), (($b2.ReadBytes - $b1.ReadBytes)/1MB),
    ($b2.ReadHit - $b1.ReadHit), (($b2.ReadHitBytes - $b1.ReadHitBytes)/1MB),
    ($b2.ChunkCount - $b1.ChunkCount), (($b2.CurBytes - $b1.CurBytes)/1MB))

# ---- 判定 ----
$dReq  = ($b1.ReadReq - $b0.ReadReq) + ($b2.ReadReq - $b1.ReadReq)
$dHit  = ($b1.ReadHit - $b0.ReadHit) + ($b2.ReadHit - $b1.ReadHit)
$dChk  = ($b1.ChunkCount - $b0.ChunkCount) + ($b2.ChunkCount - $b1.ChunkCount)
$dHit2 = $b2.ReadHit - $b1.ReadHit

Write-Host "`n=== 判定（SyncReadFill=$srfVal）==="
Write-Host ("  V-N1 驱动接住非分页读      dReadReq={0}      {1}" -f $dReq, $(if ($dReq -gt 0) { 'PASS' } else { 'FAIL —— 驱动完全没看到这次读' }))
Write-Host ("  V-N2 回填产生缓存块        dChunk={0}        {1}" -f $dChk, $(if ($dChk -gt 0) { 'PASS' } else { 'FAIL —— 回填没生效' }))
Write-Host ("  V-N3 二次读命中            dHit2={0}         {1}" -f $dHit2, $(if ($dHit2 -gt 0) { 'PASS' } else { 'FAIL —— 命中没生效' }))
Write-Host ("  V-N4 热读加速              {0:N2}x" -f $(if ($sec2 -gt 0) { $sec1 / $sec2 } else { 0 }))
Write-Host ""
Write-Host "  说明：'驱动没看到' 可能是 (a) SyncReadFill=0 仍在生效，(b) 文件系统把它转成了分页读，"
Write-Host "        或 (c) 卷/路径未 attach 到缓存。先看 dReadReq，再查 Bypass 计数。"
