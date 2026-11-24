#Requires -Version 5.1
<#
    RB-b2-observe-postboot.ps1
    =====================================================================
    目的：重启后**第一时间**取一批可复核的现场证据，把
          deliverables/305-batch2-observation-matrix-2026-11-21.md 的判据
          落成"一条命令 + 每项一行"的输出。

    只读保证（本脚本的全部写操作 = 写一个报告文本文件，别的一律不做）：
      · 不写注册表（只 Get-ItemProperty / Get-Item / Test-Path）
      · 不启停服务、不改驱动、不加载卸载、不重启
      · 不碰 src/ 与 build/（只**读**源码做静态判据）
      · 不调用任何"写"类控制命令：只用 ramboostctl 的
        status / get-config / volumes / log 与 rbfeatctl 的 stats
      · 不删除任何文件

    三态口径（与 305 §0.2 的 R7 纪律一致）：
      [PASS]       判据成立，且**实测值来自本机可复核的读数**
      [FAIL]       判据不成立
      [NO-CHANNEL] 没有观测通道 —— 不编判据、不拿"看起来正常"顶替

    ⚠ 只要出现任何一项 NO-CHANNEL，总体就不会打印裸 PASS（见末尾）。

    退出码： PASS=0 / PARTIAL=2 / FAIL=1
#>
[CmdletBinding()]
param(
    # 不写报告文件（默认会在脚本同目录写一份 utf8-BOM 文本报告）
    [switch]$NoReport,
    # 完全不调用用户态 CLI（怀疑 CLI 自身有问题时用）
    [switch]$SkipCli
)

$ErrorActionPreference = 'Continue'

# ---------------------------------------------------------------- 常量
$SvcKey    = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache'
$SvcParams = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'
$SvcFeat   = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features'
$VolClass  = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{71a27cdd-812a-11d0-bec7-08002be2092f}'
$MemMgmt   = 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Memory Management'

# 已确证的部署事实（由 team-lead 钉死；不匹配即视为"跑的不是待测镜像"）
$ExpSysBytes = 210248
$ExpSysSha   = '82b2a89bff5d1dcf8883fc65dce9ba4e694ba2fb952db3b9402f3ee986543ef6'
$ExpRawSha   = 'ffaddaf64c6773d19bfd04624648575173965c6398fd5b15c4386f92406d74c2'

$SysPath = Join-Path $env:SystemRoot 'System32\drivers\RAMBlockCache.sys'

# ---------------------------------------------------------------- 输出设施
$script:Lines   = New-Object System.Collections.Generic.List[string]
$script:Results = New-Object System.Collections.Generic.List[object]

function Out-Line {
    param([string]$Text)
    $script:Lines.Add($Text)
    Write-Host $Text
}

function Out-Section {
    param([string]$Title)
    Out-Line ''
    Out-Line ('=' * 78)
    Out-Line $Title
    Out-Line ('=' * 78)
}

function Out-Info {
    param([string]$Text)
    Out-Line ('      ' + $Text)
}

function Add-Check {
    param(
        [ValidateSet('PASS', 'FAIL', 'NO-CHANNEL')][string]$State,
        [string]$Id,
        [string]$Name,
        [string]$Criterion,
        [string]$Actual,
        [string]$Source
    )
    $o = [pscustomobject]@{
        State = $State; Id = $Id; Name = $Name
        Criterion = $Criterion; Actual = $Actual; Source = $Source
    }
    $script:Results.Add($o)
    Out-Line ('[{0}] {1} {2} | 判据={3} | 实测={4} | 证据来源={5}' -f `
            $State, $Id, $Name, $Criterion, $Actual, $Source)
}

# ---------------------------------------------------------------- 注册表读（只读）
function Get-RegRaw {
    param([string]$Path, [string]$Name)
    try {
        $item = Get-ItemProperty -Path $Path -Name $Name -ErrorAction Stop
        return $item.$Name
    } catch {
        return $null
    }
}

function Get-RegDword {
    param([string]$Path, [string]$Name)
    $v = Get-RegRaw -Path $Path -Name $Name
    if ($null -eq $v) { return $null }
    try { return [int64]$v } catch { return $null }
}

function Format-Nullable {
    param($Value)
    if ($null -eq $Value) { return '(缺失)' }
    return [string]$Value
}

# ---------------------------------------------------------------- CLI（只读子命令）
function Resolve-Cli {
    $root = Split-Path -Parent $PSScriptRoot
    $cands = @(
        (Join-Path $env:SystemRoot 'System32\ramboostctl.exe'),
        (Join-Path $root 'src\ctl\ramboostctl.exe'),
        (Join-Path $PSScriptRoot 'ramboostctl.exe'),
        (Join-Path $env:SystemRoot 'System32\rbfeatctl.exe'),
        (Join-Path $root 'src\ctl\rbfeatctl.exe')
    )
    $rb = $null; $feat = $null
    foreach ($c in $cands) {
        if (-not (Test-Path -LiteralPath $c)) { continue }
        $leaf = [IO.Path]::GetFileName($c).ToLowerInvariant()
        if ($leaf -eq 'ramboostctl.exe' -and -not $rb) { $rb = $c }
        if ($leaf -eq 'rbfeatctl.exe' -and -not $feat) { $feat = $c }
    }
    return [pscustomobject]@{ RamBoost = $rb; Rbfeat = $feat }
}

# 白名单：只有这些子命令是只读的；别的一律不执行（防误调 set/flush/attach）
$script:ReadOnlyVerbs = @('status', 'get-config', 'volumes', 'log', 'stats')

function Invoke-ReadOnlyCtl {
    param([string]$Exe, [string[]]$ArgList)
    if (-not $Exe) { return $null }
    if (-not $ArgList -or $ArgList.Count -lt 1) { return $null }
    if (-not ($script:ReadOnlyVerbs -contains $ArgList[0])) {
        return $null      # 非白名单：静默拒绝（这正是"不写"的保证）
    }
    # 实测：ramboostctl 的 printf 直接吐 UTF-8 字节（"[错误]" = E9 94 99 E8 AF AF）。
    # 若按系统 ANSI(936) 解码，UTF-8 字节会被解成 "閿欒…" —— 乱码会污染"证据文本"本身。
    # 这里只切换**本进程**的控制台解码，退出时还原，不改系统设置。
    $prevEnc = $null
    try { $prevEnc = [Console]::OutputEncoding } catch { }
    try { [Console]::OutputEncoding = [Text.Encoding]::UTF8 } catch { }
    try {
        $text = & $Exe @ArgList 2>&1 | Out-String
        $rc = $LASTEXITCODE
        return [pscustomobject]@{ Text = $text; ExitCode = $rc }
    } catch {
        return $null
    } finally {
        if ($prevEnc) { try { [Console]::OutputEncoding = $prevEnc } catch { } }
    }
}

# ---------------------------------------------------------------- 开始
Out-Section 'RB B-2 重启后观测（305 观测矩阵可执行版）'
Out-Line ('采集时间      : ' + (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'))
Out-Line ('计算机 / 用户 : ' + $env:COMPUTERNAME + ' / ' + $env:USERNAME)
Out-Line ('PowerShell    : ' + $PSVersionTable.PSVersion.ToString())
Out-Line ('脚本位置      : ' + $PSCommandPath)
Out-Line '提示          : 控制台会按窗口宽度自动折行；**以落盘报告文件为准**（每项一行、不折行）'

$isAdmin = $false
try {
    $principal = New-Object Security.Principal.WindowsPrincipal(
        [Security.Principal.WindowsIdentity]::GetCurrent())
    $isAdmin = $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
} catch { }
Out-Line ('提权状态      : ' + $(if ($isAdmin) { '管理员' } else { '普通用户（部分读数可能被拒）' }))
if (-not $isAdmin) {
    Out-Line '  ⚠ 未提权：控制设备仅允许管理员访问 ⇒ CLI 读数（stats/log/status）会失败，'
    Out-Line '    相关项会如实标成 NO-CHANNEL 而不是"看起来正常"。请用管理员身份重跑一次以取全量证据。'
}

$boot = $null
try { $boot = (Get-CimInstance -ClassName Win32_OperatingSystem -ErrorAction Stop).LastBootUpTime } catch { }
Out-Line ('本次引导时刻  : ' + $(if ($boot) { $boot.ToString('yyyy-MM-dd HH:mm:ss') } else { '(取不到)' }))

# ================================================================ 第 1 节：镜像与引导
Out-Section '第 1 节  这次启动到底发生了什么（部署守卫）'

# --- 1.1 镜像身份：跑的是不是待测的那一个
$sha = $null; $bytes = $null
if (Test-Path -LiteralPath $SysPath) {
    $bytes = (Get-Item -LiteralPath $SysPath).Length
    try { $sha = (Get-FileHash -LiteralPath $SysPath -Algorithm SHA256 -ErrorAction Stop).Hash.ToLowerInvariant() } catch { }
}
if ($null -eq $bytes) {
    Add-Check -State 'FAIL' -Id 'IMG-1' -Name '部署镜像存在且为待测版本' `
        -Criterion "$SysPath 存在，大小=$ExpSysBytes，sha256=$($ExpSysSha.Substring(0,12))…" `
        -Actual '文件不存在' -Source "Get-Item $SysPath"
} else {
    $okSize = ($bytes -eq $ExpSysBytes)
    $okSha = ($sha -eq $ExpSysSha)
    if ($okSize -and $okSha) {
        Add-Check -State 'PASS' -Id 'IMG-1' -Name '部署镜像存在且为待测版本' `
            -Criterion "大小=$ExpSysBytes 且 sha256=$($ExpSysSha.Substring(0,12))…" `
            -Actual ("大小=$bytes sha256=" + $sha) `
            -Source "Get-FileHash -Algorithm SHA256 $SysPath"
    } else {
        Add-Check -State 'FAIL' -Id 'IMG-1' -Name '部署镜像存在且为待测版本' `
            -Criterion "大小=$ExpSysBytes 且 sha256=$($ExpSysSha.Substring(0,12))…" `
            -Actual ("大小=$bytes sha256=" + $(if ($sha) { $sha } else { '(算不出)' }) + ' ⇒ 跑的不是待测镜像') `
            -Source "Get-FileHash -Algorithm SHA256 $SysPath"
        Out-Info "未签名原始产物的 sha256 = $($ExpRawSha.Substring(0,12))…（若相等说明部署的是未签名原件，必须停下）"
    }
}

# --- 1.2 签名
$sigState = $null
try {
    $sig = Get-AuthenticodeSignature -LiteralPath $SysPath -ErrorAction Stop
    $sigState = [string]$sig.Status
} catch { }
if ($sigState) {
    if ($sigState -eq 'Valid') {
        Add-Check -State 'PASS' -Id 'IMG-2' -Name '驱动签名有效' -Criterion 'Status = Valid' `
            -Actual $sigState -Source 'Get-AuthenticodeSignature'
    } else {
        Add-Check -State 'FAIL' -Id 'IMG-2' -Name '驱动签名有效' -Criterion 'Status = Valid' `
            -Actual $sigState -Source 'Get-AuthenticodeSignature'
        Out-Info '未签名或签名无效的 BOOT_START 过滤驱动会被 CI 引导路径拒载（0x7B）'
    }
} else {
    Add-Check -State 'NO-CHANNEL' -Id 'IMG-2' -Name '驱动签名有效' `
        -Criterion 'Status = Valid' -Actual '取不到签名状态' -Source 'Get-AuthenticodeSignature 失败'
}

# --- 1.3 服务启动配置
$startType = Get-RegDword -Path $SvcKey -Name 'Start'
$drvType = Get-RegDword -Path $SvcKey -Name 'Type'
$imgPath = Get-RegRaw -Path $SvcKey -Name 'ImagePath'
if ($null -eq $startType) {
    Add-Check -State 'NO-CHANNEL' -Id 'IMG-3' -Name '服务为引导启动的内核驱动' `
        -Criterion 'Start=0（BOOT_START）且 Type=1（内核驱动）' -Actual 'Start 值缺失' -Source $SvcKey
} else {
    $okBoot = ($startType -eq 0) -and ($drvType -eq 1)
    Add-Check -State $(if ($okBoot) { 'PASS' } else { 'FAIL' }) -Id 'IMG-3' `
        -Name '服务为引导启动的内核驱动' -Criterion 'Start=0（BOOT_START）且 Type=1（内核驱动）' `
        -Actual ("Start=$startType Type=$($drvType) ImagePath=$($imgPath)") -Source $SvcKey
}

# --- 1.4 引导失败计数
$bootFail = Get-RegDword -Path $SvcParams -Name 'BootFailCount'
if ($null -eq $bootFail) {
    Add-Check -State 'NO-CHANNEL' -Id 'B-1' -Name '本次引导无失败记账' `
        -Criterion 'BootFailCount = 0' -Actual '值缺失' -Source "$SvcParams\BootFailCount"
} elseif ($bootFail -eq 0) {
    Add-Check -State 'PASS' -Id 'B-1' -Name '本次引导无失败记账' `
        -Criterion 'BootFailCount = 0' -Actual 'BootFailCount=0' -Source "$SvcParams\BootFailCount"
} else {
    Add-Check -State 'FAIL' -Id 'B-1' -Name '本次引导无失败记账' `
        -Criterion 'BootFailCount = 0' -Actual ("BootFailCount=$bootFail ⇒ 驱动在引导/加载阶段失败过") `
        -Source "$SvcParams\BootFailCount"
}

# --- 1.5 UpperFilters 是否被 boot_guard 摘除（这条是硬失败）
$uf = $null
try { $uf = (Get-ItemProperty -Path $VolClass -Name 'UpperFilters' -ErrorAction Stop).UpperFilters } catch { }
$hasRb = $false
if ($uf) { $hasRb = (@($uf) | Where-Object { $_ -eq 'RAMBlockCache' }).Count -gt 0 }
$ufText = if ($uf) { (@($uf) -join ', ') } else { '(读不到)' }
if ($null -eq $uf) {
    Add-Check -State 'FAIL' -Id 'B-2' -Name '卷类 UpperFilters 仍含 RAMBlockCache' `
        -Criterion 'UpperFilters 含 RAMBlockCache' -Actual '读不到 UpperFilters' -Source $VolClass
} elseif ($hasRb) {
    Add-Check -State 'PASS' -Id 'B-2' -Name '卷类 UpperFilters 仍含 RAMBlockCache' `
        -Criterion 'UpperFilters 含 RAMBlockCache' -Actual ("UpperFilters = $ufText") -Source $VolClass
} else {
    Add-Check -State 'FAIL' -Id 'B-2' -Name '卷类 UpperFilters 仍含 RAMBlockCache' `
        -Criterion 'UpperFilters 含 RAMBlockCache' `
        -Actual ("ROLLBACK-DETECTED：UpperFilters = $ufText（已被 boot_guard 摘掉）") -Source $VolClass
    Out-Info '⇒ 这是硬失败：说明 boot_guard 判定本次启动失败并回滚过，后续所有项的证据都不成立'
}

# --- 1.6 宽限是否被一次性消费（DeployAck 是否推进到 DeploySeq）
$depSeq = Get-RegDword -Path $SvcParams -Name 'DeploySeq'
$depAck = Get-RegDword -Path $SvcParams -Name 'DeployAck'
if (($null -eq $depSeq) -or ($null -eq $depAck)) {
    Add-Check -State 'NO-CHANNEL' -Id 'B-3' -Name '部署宽限已被驱动一次性消费' `
        -Criterion 'DeployAck = DeploySeq' -Actual '值缺失' -Source "$SvcParams\DeploySeq|DeployAck"
} elseif ($depSeq -gt 0 -and $depAck -eq $depSeq) {
    Add-Check -State 'PASS' -Id 'B-3' -Name '部署宽限已被驱动一次性消费' `
        -Criterion 'DeployAck = DeploySeq' -Actual ("DeploySeq=$depSeq DeployAck=$depAck") `
        -Source "$SvcParams\DeploySeq|DeployAck"
} else {
    Add-Check -State 'FAIL' -Id 'B-3' -Name '部署宽限已被驱动一次性消费' `
        -Criterion 'DeployAck = DeploySeq' `
        -Actual ("DeploySeq=$depSeq DeployAck=$depAck ⇒ 本次启动**没有走到** RbBootFailLoad 的宽限分支（不是通过）") `
        -Source "$SvcParams\DeploySeq|DeployAck"
    Out-Info '⇒ 这不是"崩了"，而是"那次加载没进宽限分支"：可能是启动很早即失败、或驱动根本没被加载'
    Out-Info '⇒ 判读注意：**重启前**跑本脚本时 ack=0 是预期的（宽限还没被消费）；重启后应为 ack=seq'
}

# --- 1.7 背景读数（只打印，不判 PASS/FAIL —— 它们的期望值随流程变化）
$latchHealthy = Get-RegDword -Path $SvcParams -Name 'LastBootHealthy'
$ticketUser = Get-RegDword -Path $SvcParams -Name 'BootReachedUser'
$bootSeq = Get-RegDword -Path $SvcParams -Name 'BootSeq'
$cleanShut = Get-RegDword -Path $SvcParams -Name 'LastCleanShutdown'
$armed = Get-RegDword -Path $SvcParams -Name 'FilterArmed'
Out-Info '—— 以下为背景读数（不单独判 PASS/FAIL，供人工判断）——'
Out-Info ("LastBootHealthy   = " + (Format-Nullable $latchHealthy) + '   （1 = 上次登录时已确认健康）')
Out-Info ("BootReachedUser   = " + (Format-Nullable $ticketUser) + '   （一次性票据，驱动下次启动消费）')
Out-Info ("BootSeq           = " + (Format-Nullable $bootSeq) + '   （**不可作为判据**：只在 RbL2IdxLoad:322 / RbL2BootUnsealInt:556 里懒自增，Flags=0 不开 L2 时很可能根本不变。2026-11-22 实测：重启前后均为 15。判断\"本次加载的是新件\"请改用 boot_time > sys32 mtime + DeployAck 已被消费）')
Out-Info ("LastCleanShutdown = " + (Format-Nullable $cleanShut) + '   （1 = 上次关机干净）')
Out-Info ("FilterArmed       = " + (Format-Nullable $armed) + '   （登录脚本会清零，1 只在"已武装未确认"的窗口内出现）')

# --- 1.8 服务运行状态
$svcStatus = $null
try { $svcStatus = (Get-Service -Name 'RAMBlockCache' -ErrorAction Stop).Status } catch { }
if ($svcStatus) {
    if ("$svcStatus" -eq 'Running') {
        Add-Check -State 'PASS' -Id 'B-4' -Name '驱动服务在运行' -Criterion 'Status = Running' `
            -Actual "$svcStatus" -Source 'Get-Service RAMBlockCache'
    } else {
        Add-Check -State 'FAIL' -Id 'B-4' -Name '驱动服务在运行' -Criterion 'Status = Running' `
            -Actual "$svcStatus" -Source 'Get-Service RAMBlockCache'
    }
} else {
    Add-Check -State 'NO-CHANNEL' -Id 'B-4' -Name '驱动服务在运行' -Criterion 'Status = Running' `
        -Actual '服务不存在' -Source 'Get-Service RAMBlockCache'
}

# --- 1.9 本次引导是否发生过蓝屏（事件 1001 / 41）
# ⚠ 语义要点：1001(BugCheck) / 41(非正常断电) 这两类事件是**下一次启动时**才写进去的，
#   所以"自本次引导时刻起"查到的那一条，描述的是**上一次会话**怎么结束的，不是本次。
#   ⇒ 这里只作背景打印，**不判 PASS/FAIL**；否则每次"上回没干净关机"都会被误判成本次崩溃。
try {
    $since = if ($boot) { $boot } else { (Get-Date).AddHours(-24) }
    $evts = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; Id = 1001, 41; StartTime = $since } `
            -MaxEvents 5 -ErrorAction Stop)
} catch { $evts = @() }
if ($evts.Count -eq 0) {
    Out-Info '上一次会话结束方式 : 无 1001/41 记录（上次是干净结束或日志已滚动）'
} else {
    foreach ($e in $evts) {
        $desc = '1001(BugCheck)' 
        if ($e.Id -eq 41) { $desc = '41(非正常断电/复位)' }
        Out-Info ('上一次会话结束方式 : ' + $e.TimeCreated.ToString('yyyy-MM-dd HH:mm:ss') + '  ' + $desc)
    }
    Out-Info '⇒ 解释：这些记录说的是**上一次**会话怎么结束的；本次启动崩没崩，要看"机器是否还活着 + 本次日志"'
}
if ($null -ne $cleanShut) {
    Out-Info ("交叉验证：LastCleanShutdown=" + $cleanShut + "（1=上次关机干净；0 与上面的 41 记录互相印证）")
}

# ================================================================ 第 2 节：数据安全红线
Out-Section '第 2 节  数据安全红线（任一不符 ⇒ 总体 FAIL，先别做任何验收）'

# Features 子键的真实位置是 Services\RAMBlockCache\Features，**不是** Parameters\Features。
# 依据：rbfeat.c:26 `#define RB2_SVC L"...\Services\RAMBlockCache"`，Rb2Query(:107-121)
# 把 Sub 拼在 RB2_SVC 之后 ⇒ Rb2GetDW(L"Features", L"Flags", 0) 读的是
# Services\RAMBlockCache\Features\Flags。deploy.ps1:73 `$featKey = "$svcReg\Features"`
# 写的也是同一个位置。
# [2026-11-22 修正] 本脚本原先把路径写成 $SvcParams\Features（不存在），于是恒走
# "整键缺失 ⇒ 缺省 0" 分支产出一个 PASS —— 结论碰巧对，理由是错的。这是 R7 禁止的
# "结论对了、理由错了"，已改为真实路径。
$featExists = Test-Path -LiteralPath $SvcFeat

$flagsVal = Get-RegDword -Path $SvcFeat -Name 'Flags'
if ($null -eq $flagsVal) {
    if ($featExists) {
        Add-Check -State 'FAIL' -Id 'R-1' -Name 'Features\Flags 必须为 0' `
            -Criterion 'Services\RAMBlockCache\Features\Flags = 0' -Actual 'Features 键存在但 Flags 值缺失' -Source $SvcFeat
    } else {
        Add-Check -State 'PASS' -Id 'R-1' -Name 'Features\Flags 必须为 0' `
            -Criterion 'Services\RAMBlockCache\Features\Flags = 0（键缺失时驱动按缺省 0 处理）' `
            -Actual 'Features 子键整键缺失 ⇒ 驱动 Rb2GetDW 取缺省 0' -Source $SvcFeat
        Out-Info '⚠ 严格说这是"键不存在"而不是"显式写了 0"：两者在驱动侧等价，但请在报告里如实这么写'
    }
} elseif ($flagsVal -eq 0) {
    Add-Check -State 'PASS' -Id 'R-1' -Name 'Features\Flags 必须为 0' `
        -Criterion 'Features\Flags = 0' -Actual 'Flags=0' -Source "$SvcFeat\Flags"
} else {
    Add-Check -State 'FAIL' -Id 'R-1' -Name 'Features\Flags 必须为 0' `
        -Criterion 'Features\Flags = 0' -Actual ("Flags=0x{0:X}" -f $flagsVal) -Source "$SvcFeat\Flags"
}

$wbVal = Get-RegDword -Path $SvcParams -Name 'WriteBack'
Add-Check -State $(if ($null -eq $wbVal) { 'FAIL' } elseif ($wbVal -eq 0) { 'PASS' } else { 'FAIL' }) `
    -Id 'R-2' -Name 'WriteBack 必须为 0（直写）' -Criterion 'Parameters\WriteBack = 0' `
    -Actual (Format-Nullable $wbVal) -Source "$SvcParams\WriteBack"

$cpioVal = Get-RegDword -Path $SvcParams -Name 'CachePagingIo'
Add-Check -State $(if ($null -eq $cpioVal) { 'FAIL' } elseif ($cpioVal -eq 0) { 'PASS' } else { 'FAIL' }) `
    -Id 'R-3' -Name 'CachePagingIo 必须为 0' -Criterion 'Parameters\CachePagingIo = 0' `
    -Actual (Format-Nullable $cpioVal) -Source "$SvcParams\CachePagingIo"

$bsVal = Get-RegDword -Path $SvcParams -Name 'BlockSize'
if ($null -eq $bsVal) {
    Add-Check -State 'FAIL' -Id 'R-4' -Name 'BlockSize 必须 4096，永不为 131072' `
        -Criterion 'Parameters\BlockSize = 4096 且 != 131072' -Actual '(缺失)' -Source "$SvcParams\BlockSize"
} elseif ($bsVal -eq 4096) {
    Add-Check -State 'PASS' -Id 'R-4' -Name 'BlockSize 必须 4096，永不为 131072' `
        -Criterion 'BlockSize = 4096 且 != 131072' -Actual 'BlockSize=4096' -Source "$SvcParams\BlockSize"
} else {
    Add-Check -State 'FAIL' -Id 'R-4' -Name 'BlockSize 必须 4096，永不为 131072' `
        -Criterion 'BlockSize = 4096 且 != 131072' -Actual ("BlockSize=$bsVal") -Source "$SvcParams\BlockSize"
}

# ================================================================ 第 3 节：用户态读数
Out-Section '第 3 节  用户态读数（CLI 只读子命令；拿不到就如实记录）'

$cli = Resolve-Cli
$statusText = $null
$cfgText = $null
$volsText = $null
$logText = $null
$featStatsText = $null
$instanceCount = $null
$dirtyMB = $null
$safeModeHint = $null
$statusErr = $null
$featStatsErr = $null

if ($SkipCli) {
    Out-Info '已按 -SkipCli 跳过全部 CLI 调用'
} else {
    Out-Info ('ramboostctl : ' + (Format-Nullable $cli.RamBoost))
    Out-Info ('rbfeatctl   : ' + (Format-Nullable $cli.Rbfeat))
    if ($cli.RamBoost) {
        $r = Invoke-ReadOnlyCtl -Exe $cli.RamBoost -ArgList @('status')
        if ($r) {
            Out-Info ("ramboostctl status 退出码 = " + $r.ExitCode)
            if ($r.ExitCode -eq 0) { $statusText = $r.Text } else { $statusErr = $r.Text }
        }
        $r = Invoke-ReadOnlyCtl -Exe $cli.RamBoost -ArgList @('get-config')
        if ($r -and $r.ExitCode -eq 0) { $cfgText = $r.Text }
        $r = Invoke-ReadOnlyCtl -Exe $cli.RamBoost -ArgList @('volumes')
        if ($r -and $r.ExitCode -eq 0) { $volsText = $r.Text }
        $r = Invoke-ReadOnlyCtl -Exe $cli.RamBoost -ArgList @('log')
        if ($r -and $r.ExitCode -eq 0) { $logText = $r.Text }
    }
    if ($cli.Rbfeat) {
        $r = Invoke-ReadOnlyCtl -Exe $cli.Rbfeat -ArgList @('stats')
        if ($r) {
            Out-Info ("rbfeatctl stats 退出码 = " + $r.ExitCode)
            if ($r.ExitCode -eq 0) { $featStatsText = $r.Text } else { $featStatsErr = $r.Text }
        }
    }
}

# 从 status 里抠两个数：附加卷数 / 脏数据
if ($statusText) {
    $m = [regex]::Match($statusText, '附加卷数[:：]\s*(\d+)')
    if ($m.Success) { $instanceCount = [int]$m.Groups[1].Value }
    $m = [regex]::Match($statusText, '脏数据[:：]\s*([0-9.]+)\s*MB')
    if ($m.Success) { $dirtyMB = [double]$m.Groups[1].Value }
    if ($statusText -match '安全模式') { $safeModeHint = '出现[安全模式]提示' }
}

if ($statusText) {
    Out-Info '—— ramboostctl status 摘要 ——'
    foreach ($ln in ($statusText -split "`r?`n")) {
        if ($ln.Trim().Length -gt 0) { Out-Info ('  ' + $ln.TrimEnd()) }
    }
}

if ($statusErr) {
    Out-Info '—— ramboostctl status 失败原文（多半是"需要管理员"，不是驱动坏了）——'
    foreach ($ln in ($statusErr -split "`r?`n")) {
        if ($ln.Trim().Length -gt 0) { Out-Info ('  ' + $ln.TrimEnd()) }
    }
}
if ($featStatsErr) {
    Out-Info '—— rbfeatctl stats 失败原文 ——'
    foreach ($ln in ($featStatsErr -split "`r?`n")) {
        if ($ln.Trim().Length -gt 0) { Out-Info ('  ' + $ln.TrimEnd()) }
    }
}

# 安全模式 = 上次异常退出；这是引导层的重要否证
if ($safeModeHint) {
    Add-Check -State 'FAIL' -Id 'B-6' -Name '上次退出不是异常退出' `
        -Criterion 'ramboostctl status 不出现[安全模式]' -Actual $safeModeHint -Source 'ramboostctl status'
} elseif ($statusText) {
    Add-Check -State 'PASS' -Id 'B-6' -Name '上次退出不是异常退出' `
        -Criterion 'ramboostctl status 不出现[安全模式]' -Actual '未出现安全模式提示' -Source 'ramboostctl status'
} else {
    Add-Check -State 'NO-CHANNEL' -Id 'B-6' -Name '上次退出不是异常退出' `
        -Criterion 'ramboostctl status 不出现[安全模式]' -Actual 'CLI 不可用/取不到输出' -Source 'ramboostctl status'
}

# 驱动内存里的特性位（比注册表更硬：注册表写了但 REFRESH 没送到时两者会不一致）
$drvFlags = $null
if ($featStatsText) {
    $m = [regex]::Match($featStatsText, '(?im)^\s*flags\s*[=:]\s*(0x[0-9a-f]+|\d+)')
    if ($m.Success) {
        $raw = $m.Groups[1].Value
        if ($raw -like '0x*') { $drvFlags = [Convert]::ToInt64($raw.Substring(2), 16) } else { $drvFlags = [int64]$raw }
    }
}
if ($null -ne $drvFlags) {
    if ($drvFlags -eq 0) {
        Add-Check -State 'PASS' -Id 'R-1b' -Name '驱动内存里的特性位为 0' `
            -Criterion 'stats 输出 flags = 0（不是只看注册表）' -Actual ("flags=0x{0:X}" -f $drvFlags) `
            -Source 'rbfeatctl stats'
    } else {
        Add-Check -State 'FAIL' -Id 'R-1b' -Name '驱动内存里的特性位为 0' `
            -Criterion 'stats 输出 flags = 0' -Actual ("flags=0x{0:X}" -f $drvFlags) -Source 'rbfeatctl stats'
    }
} else {
    Add-Check -State 'NO-CHANNEL' -Id 'R-1b' -Name '驱动内存里的特性位为 0' `
        -Criterion 'stats 输出 flags = 0' -Actual '取不到 STATS2（CLI 缺 stats 或驱动未运行）' -Source 'rbfeatctl stats'
}

# ================================================================ 第 4 节：305 矩阵逐项
Out-Section '第 4 节  305 观测矩阵逐项（八项）'

$repoRoot = Split-Path -Parent $PSScriptRoot
$coreDir = Join-Path $repoRoot 'src\core'
$rlogC = Join-Path $repoRoot 'src\driver\rblog.c'

# ---------- P0-1 读快路径几何 off-by-one
$p01Actual = '不可测：需在非系统卷上做 4KB→5KB 两段读并逐字节比对；本脚本不制造 IO'
if ($null -ne $instanceCount) {
    if ($instanceCount -eq 0) {
        $p01Actual += '（当前附加卷数=0，连缓存命中的前置都没有）'
    } else {
        $p01Actual += ("（当前附加卷数=$instanceCount，但要判几何仍需手工那两段读）")
    }
}
Add-Check -State 'NO-CHANNEL' -Id 'P0-1' -Name '读快路径几何 off-by-one' `
    -Criterion '无可用判据：在机方向 B 无出口（STATS2.Hits 被 worker 路径的 RbFeatOnHit 掩盖）' `
    -Actual $p01Actual -Source '305 §1；rbio_worker.c:493'

# ---------- P0-5 关停窗口 TOCTOU
Add-Check -State 'NO-CHANNEL' -Id 'P0-5' -Name '关停窗口 TOCTOU（s_Stop 不复验）' `
    -Criterion '无可用判据：FlushJobs 无用户态出口；Rb2Count(6,1) 已删除（槽 16 越界/槽 6 与 13 未在 Rb2StatsFill 映射）；且路径被 WBCOAL 红线封死' `
    -Actual '不可测（本脚本不启停驱动、不拆卷，也不改 WBCOAL）' -Source '305 §2、§12.3；rbwback.c:82-85 注释'

# ---------- P0-6 热区预热裸引用
$hotActual = '不可测：HOT 位未开（Flags=0）⇒ RbHotPrewarm 在入口即返回，路径根本不会被执行'
if ($null -ne $drvFlags) { $hotActual += ("；stats flags=0x{0:X}" -f $drvFlags) }
Add-Check -State 'NO-CHANNEL' -Id 'P0-6' -Name '热区预热裸引用原语' `
    -Criterion '无可用判据：本项只有"回归向"判据（attach/detach 耗时差），不能证明引用协议正确' `
    -Actual $hotActual -Source '305 §3；rbhot.c:84'

# ---------- P1-1 温度护栏恒 0℃
$thermActual = '不可测：THERMAL 位未开（Flags=0）⇒ 不采样、日志里不会有 thermal: 行'
if ($logText) {
    $thermHits = ([regex]::Matches($logText, 'thermal:')).Count
    $thermActual += ('；本次日志中 thermal: 命中 {0} 次（0 次即证明护栏没在跑，不等于温度正常）' -f $thermHits)
}
Add-Check -State 'NO-CHANNEL' -Id 'P1-1' -Name '温度护栏读出恒 0℃' `
    -Criterion '无可用判据：需 THERMAL=0x40 + 盘温>31℃ + 持续读≥180s；本脚本不改标志位、不制造负载' `
    -Actual $thermActual -Source '305 §4、§12.2.1；rbthermal.c:177/186'

# ---------- P1-2 回写热路径每作业两次注册表
Add-Check -State 'NO-CHANNEL' -Id 'P1-2' -Name '回写热路径每作业两次注册表' `
    -Criterion '无可用判据：没有"每作业注册表调用数"的计数器；Procmon/ETW 能否采到内核态 Zw* 未核验' `
    -Actual '不可测（代戳缓存已落码，但"调用次数"没有出口）' -Source '305 §5、§12.2'

# ---------- P1-3 PID 复用投毒
Add-Check -State 'NO-CHANNEL' -Id 'P1-3' -Name 'PID 复用投毒（s_ExPid 单键）' `
    -Criterion '无可用判据：缓存键(含 CreateTime)是文件内静态数据，无任何对外投影；PID 复用时机不可控' `
    -Actual '不可测（双键 (Pid,CreateTime) 已落码，但运行时无观测面）' -Source '305 §6、§12.2'

# ---------- P1-8 core 层混入 Windows 原子（静态判据，305 §7 ① 认定的唯一可执行主判据）
if (Test-Path -LiteralPath $coreDir) {
    $bare = New-Object System.Collections.Generic.List[string]
    foreach ($f in (Get-ChildItem -LiteralPath $coreDir -Filter *.c -File -ErrorAction SilentlyContinue)) {
        $ln = 0
        foreach ($line in (Get-Content -LiteralPath $f.FullName -ErrorAction SilentlyContinue)) {
            $ln++
            if ($line -match '^\s*(\*|/\*|//)') { continue }        # 整行注释
            $code = $line -replace '//.*$', ''                      # 去行尾注释
            if ($code -match 'Interlocked') {
                $bare.Add(('{0}:{1}' -f $f.Name, $ln))
            }
        }
    }
    if ($bare.Count -eq 0) {
        Add-Check -State 'PASS' -Id 'P1-8' -Name 'core 层无裸 Interlocked（剔除注释）' `
            -Criterion 'src/core/*.c 中剔除注释后，含 Interlocked 的代码行为 0' `
            -Actual '0 行' -Source 'Grep src/core/*.c（跳过注释行与行尾注释）'
    } else {
        Add-Check -State 'FAIL' -Id 'P1-8' -Name 'core 层无裸 Interlocked（剔除注释）' `
            -Criterion 'src/core/*.c 中剔除注释后，含 Interlocked 的代码行为 0' `
            -Actual (('剩余 {0} 行：{1}' -f $bare.Count, (($bare | Select-Object -First 8) -join '; '))) `
            -Source 'Grep src/core/*.c'
    }
    Out-Info '提示：本判据是**源码静态**判据；它证明的是"落码后的源码已迁移"，不证明已部署的 .sys 里的机器码。'
    Out-Info '      要与 IMG-1（sha256 钉死）合并阅读，两者一起才能说明"部署的确实是这份源码的产物"。'
} else {
    Add-Check -State 'NO-CHANNEL' -Id 'P1-8' -Name 'core 层无裸 Interlocked（剔除注释）' `
        -Criterion 'src/core/*.c 中剔除注释后，含 Interlocked 的代码行为 0' `
        -Actual "源码目录不存在：$coreDir" -Source 'Grep src/core/*.c'
}

# ---------- P2-6 rblog 锁内变长拷贝（静态 A 段）
if (Test-Path -LiteralPath $rlogC) {
    $viol = New-Object System.Collections.Generic.List[string]
    $inLock = $false
    $ln = 0
    foreach ($line in (Get-Content -LiteralPath $rlogC -ErrorAction SilentlyContinue)) {
        $ln++
        if ($line -match '^\s*(\*|/\*|//)') { continue }   # 注释行不参与（注释里也提到这两个 API）
        if ($line -match 'KeAcquireSpinLock') { $inLock = $true }
        if ($inLock -and $line -match 'RtlStringCchCopyW') {
            $viol.Add(('rblog.c:{0}' -f $ln))
        }
        if ($line -match 'KeReleaseSpinLock') { $inLock = $false }
    }
    if ($viol.Count -eq 0) {
        Add-Check -State 'PASS' -Id 'P2-6' -Name 'rblog 锁临界区内无变长拷贝' `
            -Criterion 'KeAcquireSpinLock 与 KeReleaseSpinLock 之间不出现 RtlStringCchCopyW' `
            -Actual '0 处' -Source 'Grep src/driver/rblog.c（按锁区间扫描）'
    } else {
        Add-Check -State 'FAIL' -Id 'P2-6' -Name 'rblog 锁临界区内无变长拷贝' `
            -Criterion 'KeAcquireSpinLock 与 KeReleaseSpinLock 之间不出现 RtlStringCchCopyW' `
            -Actual (('{0} 处：{1}' -f $viol.Count, ($viol -join '; '))) -Source 'Grep src/driver/rblog.c'
    }
} else {
    Add-Check -State 'NO-CHANNEL' -Id 'P2-6' -Name 'rblog 锁临界区内无变长拷贝' `
        -Criterion 'KeAcquireSpinLock 与 KeReleaseSpinLock 之间不出现 RtlStringCchCopyW' `
        -Actual "源码不存在：$rlogC" -Source 'Grep src/driver/rblog.c'
}

# P2-6 的时序面（锁持有时间）—— 结构性无通道，单独列一行，避免"整体 PASS"把这一层吞掉
Add-Check -State 'NO-CHANNEL' -Id 'P2-6t' -Name 'P2-6 的时序面（锁持有时间）' `
    -Criterion '无可用判据：没有 spinlock 计时计数器；零售内核能否用 WPR/ETW 采到第三方驱动自旋锁持有时长未核验' `
    -Actual '不可测（A 段静态判据成立 ≠ 锁持有时间可测）' -Source '305 §8、§9.2 第 7 条'

# ================================================================ 第 5 节：环境旁注
Out-Section '第 5 节  环境旁注（影响"能不能宣称性能"）'

$vrfLevel = Get-RegDword -Path $MemMgmt -Name 'VerifyDriverLevel'
$vrfListRaw = Get-RegRaw -Path $MemMgmt -Name 'VerifyDrivers'
if ($null -ne $vrfLevel) {
    $vrfList = if ($vrfListRaw) { (@($vrfListRaw) -join ',') } else { '(空)' }
    Out-Info ("VerifyDriverLevel = $vrfLevel ; VerifyDrivers = $vrfList")
    Out-Info '⇒ 只要这一层开着，任何吞吐/延迟数字都**不得**作为性能结论（只能同机相对比较，并标注验证器开销）'
} else {
    Out-Info 'VerifyDriverLevel 取不到（可能键不存在或权限不足）'
}

# ================================================================ 第 6 节：结论
Out-Section '第 6 节  总体结论'

$passN = @($script:Results | Where-Object { $_.State -eq 'PASS' }).Count
$failN = @($script:Results | Where-Object { $_.State -eq 'FAIL' }).Count
$ncN = @($script:Results | Where-Object { $_.State -eq 'NO-CHANNEL' }).Count

Out-Line ("合计：PASS={0}  FAIL={1}  NO-CHANNEL={2}  （共 {3} 条）" -f $passN, $failN, $ncN, $script:Results.Count)

if ($failN -gt 0) {
    Out-Line '—— 失败项 ——'
    foreach ($r in ($script:Results | Where-Object { $_.State -eq 'FAIL' })) {
        Out-Line ('  · {0} {1}：{2}' -f $r.Id, $r.Name, $r.Actual)
    }
}
if ($ncN -gt 0) {
    Out-Line '—— 无通道项（不构成证据，也不构成通过）——'
    foreach ($r in ($script:Results | Where-Object { $_.State -eq 'NO-CHANNEL' })) {
        Out-Line ('  · {0} {1}' -f $r.Id, $r.Name)
    }
}

$overall = ''
$code = 0
if ($failN -gt 0) {
    $overall = 'OVERALL: FAIL'
    $code = 1
} elseif ($ncN -gt 0) {
    $overall = ('OVERALL: PARTIAL(有 {0} 项 NO-CHANNEL)' -f $ncN)
    $code = 2
} else {
    $overall = 'OVERALL: PASS'
    $code = 0
}
Out-Line ''
Out-Line $overall
Out-Line ''
Out-Line '口径提醒（R7）：本报告里的 PASS 只覆盖"有读数的判据"；八项中凡标 NO-CHANNEL 的，'
Out-Line '本次启动**没有**为它提供任何证据 —— 不得据此宣称该项"已验证"。'

# ---------------------------------------------------------------- 报告落盘
if (-not $NoReport) {
    try {
        $report = Join-Path $PSScriptRoot ('RB-b2-postboot-' + (Get-Date -Format 'yyyyMMdd-HHmmss') + '.txt')
        [IO.File]::WriteAllLines($report, $script:Lines, (New-Object System.Text.UTF8Encoding($true)))
        Write-Host ''
        Write-Host ('报告已保存：' + $report)
    } catch {
        Write-Host ('[警告] 报告写入失败：' + $_.Exception.Message)
    }
}

exit $code
