# V13 读缓存与真实应用验证

更新于 2026-12-20。13.0.0.5 是 Windows 11 24H2 及以上的 x64 测试构建，使用实验室签名。仓库只交付源码。旧版 V11 的回写和 L2 不属于这个只读过滤器。

## 代码与边界

- `src/core-rs/src/read_plan.rs` 计算读窗口和完整回填区间。C 参考实现继续服务 V11/V12 和差分测试。
- `src/core-rs/src/cache.rs` 管理按需分配的四路组相联读缓存、流身份、视图代次、并发访问、淘汰与低内存释放。冲突时放弃该次命中或回填。64 槽活跃表按代次隔离身份，流关闭只注销身份。维护线程每 500 ms 扫描最多 4 组，每组 256 个集合，遇到争用在下一轮重试。低内存时暂停回填并回收缓存，维护线程启动失败会阻止过滤器启动。实验数据预算为 128 MiB。
- V13 对普通无缓冲 IRP 的可回填缺失使用私有非分页缓冲区和独立 MDL，成功插入的 MDL 由 FltMgr 释放。将实际返回字节交付给原缓冲区后，只有完整成功的读能从私有缓冲回填。短读、撤销、失败、系统缓冲和链式 MDL 不回填。参见 [Windows 直接 I/O 注意事项](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/errors-in-direct-i-o) 和 [FltMgr 缓冲交换规则](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/modifying-parameters)。
- 每组优先替换同键、空位及本流旧代数据。容量用尽时采用双峰插入策略，通常把新块放到最低优先级，每 32 次替换提升一次。命中提升优先级。这样长扫描可以复用一个位置，同时保留重复读取的数据。
- `src/core-rs/platform.c` 负责 Windows 非分页池及 C 配置和统计结构。FltMgr 回调、MDL、文件对象引用与工作队列仍在 `src/minifilter`。V13 的链接输入排除了六个 C 缓存文件。普通缓冲读、映射和分页 I/O 仍交给 Windows，驱动只接纳符合原准入条件的读。内存预算统计覆盖块数据，元数据和暂存缓冲另计。
- Rust 桥接按运行中的服务选择端口，两者同时运行时报告冲突。界面按实际版本显示 V12 或 V13。支持新版驱动的完整块和映射诊断，不把缺失字段当成零。

## 本机复现

在仓库根目录运行 PowerShell，使用 x64 MSVC、Windows SDK、WDK 和 Rust MSVC 工具链。本次使用 rustc 1.100.1。以下命令不安装驱动。

```powershell
./build/build.ps1 -Target v13-minifilter
. ./build/paths.ps1
Set-ToolchainEnv user
cargo test --offline --manifest-path src/bridge-daemon/Cargo.toml
cargo build --release --offline --features replay --manifest-path src/core-rs/Cargo.toml
$bin = Join-Path $env:LOCALAPPDATA 'RAMBlockCache-Toolchain/V13-ClashVerge/portable'
foreach ($exe in 'clash-verge.exe','verge-mihomo.exe') {
    foreach ($mib in 16,64) {
        ./src/core-rs/target/release/rbc-replay.exe (Join-Path $bin $exe) $mib
    }
}
```

仅验证用户态核心可用 `-Target v13-core`。构建检查 COFF 外部符号与向量寄存器，并检查链接图中的关键函数。Release 和 ASan 两套宿主各跑 889,598 个读规划差分样本、稀疏读取回归和 16,000 次并发操作。ASan 覆盖 C 宿主与用户态分配器，未对 Rust COFF 或内核插桩。驱动同款 Rust 对象由 C 宿主运行，回放程序通过 Cargo 从同一 Rust 源码单独构建。

## 合并重复预读请求

启动 `rbprewarm.exe --worker --budget-mib 4`，调用方通过继承的私有管道收发单行 UTF-8 JSON。收到 `{"ready":true}` 后可提交如下请求，示例假定普通本地文件长度为 1 MiB。

```json
{"path":"V:\\sample.bin","size":1048576,"ranges":[[0,65536],[262144,65536]],"coalesce_ms":2000}
```

`coalesce_ms` 为可选整数，范围 100 至 10,000 ms。省略时保留原行为。启用时仍重新打开文件，校验长度、卷、文件编号、创建及修改时间、路径、预算与排序后的范围。每个工作进程仅记住上一次成功提交的普通文件，不保留句柄、映射或内容。压缩和稀疏文件不参与合并。前后两个窗口取较短值，跳过不会延长时间窗。元数据相同无法保证内容或驻留状态不变，因此这个判断只用于减少提示，应用仍需自行读取和校验内容。

当可用物理内存小于 256 MiB 加本次预算或内存查询失败时，启用合并的请求跳过预读并清空记录。成功跳过时返回 `ok=true`，三个工作量字段均为零，`skipped` 为 `memory_guard` 或 `recent_request`。调用方可以直接继续启动应用。内存门槛为实验取值，未制造系统低内存实测。原有 Clash 计时脚本继续使用不合并的请求，以便保持对照条件。

```powershell
./build/build.ps1 -Target app-prewarm
python -B tests/e2e/native_app_prewarm.py src/tools/rbprewarm/build/rbprewarm.exe -v
```

本机开启三项可选夹具后 20 项测试全部通过。Windows tar 在同路径、同大小、同修改时间的 ZIP 替换前后均提取出正确内容。对照另用 Clash Verge Rev 2.6.0 已验证身份的 EXE 和 16 段计划，向同一工作进程连续提交三次。默认三次各请求 4 MiB，启用 2 秒窗口后三次依次请求 4、0、0 MiB。这一实验没有启动 Clash，也未测量来宾磁盘或宿主机实际读取。

## 普通用户启动器接入

`src/scripts/rbc_prewarm.py` 为现有 Python 启动器提供常驻客户端。用可信的本地程序绝对路径在启动器初始化时创建一次上下文。用户选择文件时调用 submit，随即由原应用打开。不要把等待回执放在启动之前。示例假定当前目录为仓库根目录，应用已经取得本地 ZIP 文件路径和成员名。

```python
from pathlib import Path
import os
import subprocess
import sys
from src.scripts.rbc_prewarm import ResidentPrewarm

worker = Path("src/tools/rbprewarm/build/rbprewarm.exe").resolve()
tar = Path(os.environ["SystemRoot"]) / "System32/tar.exe"
with ResidentPrewarm(worker, budget_mib=4, coalesce_ms=2000) as client:
    for archive, member in user_selections:
        hint = client.submit(archive)
        subprocess.run([tar, "-xOf", archive, member], check=True)
        if hint.done():
            print(hint.result(), file=sys.stderr)
```

可选 `submit(path, size=文件长度, ranges=[[偏移, 长度], ...])` 使用范围计划。路径、普通文件和范围由本机 worker 验证。仅允许一个在途提示，繁忙或子进程不可用时直接返回已跳过的 Future。客户端不启动目标应用，不注册服务，不监听网络。退出上下文只结束自己的 worker。首次建立上下文会等待握手，按需为每个文件新建进程的开销未纳入以下比较。

### Windows tar 首次打开和重开

2026-12-20，V12 与 V13 均停止。每种格式创建 12 个独立 ZIP，使用无缓冲直写，首次计时前不读取其内容。先在另一个文件上初始化应用与工作进程。每种格式六对，交替先测直接打开和先测并行预读。每次首次打开后立即重开同一文件。每个成员输出 4,194,182 字节，计时从提交提示前至 tar.exe 退出且完整接收标准输出。48 次正式提取均通过 SHA-256 校验。磁盘计数涵盖整台来宾机，采到提示回执后为止。未清空缓存，无法确认宿主缓存状态。

| ZIP 输入 | 直接首次打开中位 ms | 并行首次打开中位 ms | 配对中位差 ms | 配对中位降幅 | 首次读盘次数中位 | 更快对数 |
|---|---:|---:|---:|---:|---:|---:|
| 4 MiB 存储 | 79.921 | 66.869 | −12.355 | 15.81% | 36 → 6 | 6/6 |
| 2 MiB Deflate | 74.615 | 66.655 | −7.504 | 10.12% | 19 → 4 | 6/6 |

降幅在每对内先除以直接打开用时，再取中位数。两种格式的首次读盘字节数均与输入大小一致。重开两组均无来宾磁盘读取，预读组 12 次均合并提示，耗时配对中位差 −0.063、−0.588 ms，分别 3/6 和 4/6 更快。仅支持这两个受控首次打开负载。此处为按应用请求触发的用户态效果，不能外推到系统透明加速或 Clash 的首页时间。

```powershell
$lab = Join-Path $env:LOCALAPPDATA 'RAMBlockCache-Toolchain/V13-ReadPlanning'
$worker = 'src/tools/rbprewarm/build/rbprewarm.exe'
python -B tests/e2e/v13_resident_tar.py $worker "$lab/new-stored"
python -B tests/e2e/v13_resident_tar.py $worker "$lab/new-deflate" --deflate
```

每次使用不存在的输出目录。脚本保留 runs.jsonl 和 summary.json，自动移除临时归档。压缩样本使用可重复生成的随机前缀、零填充和 ZIP 注释对齐，按不同格式分别比较。启用真实低内存回退时会停止试验，避免把未提交的预读算作处理组。

## 文件内容回放

输入取自 [Clash Verge Rev 2.6.0 官方发布包](https://github.com/clash-verge-rev/clash-verge-rev/releases/tag/v2.6.0)，x64 安装包 SHA-256 为 `11c0acb973993910d49c85a6f8d3039372f4c88ddb64417005afc056656e93c0`。解包后两个文件分别测试。程序把文件读入一次，按 4 KiB 完整块模拟两遍顺序读。第一遍均为零命中，表中是第二遍逐字节验证通过的块数。

| 文件 | 完整块 | 尾部未测字节 | 16 MiB 原策略 | 16 MiB 新策略 | 64 MiB 新策略 |
|---|---:|---:|---:|---:|---:|
| clash-verge.exe | 13,640 | 1,536 | 0 | 3,072 | 13,640 |
| verge-mihomo.exe | 14,943 | 2,048 | 0 | 3,072 | 14,943 |

四种配置都拒绝了过期回填，并在压力测试中释放全部驻留数据。文件按顺序回放，无法推断 Windows 加载器访问顺序、实际物理读盘量或启动提速比例。

## 真实启动的证据与后续

在同一台 Windows 虚拟机上，用空配置和独立 WebView2 数据启动原版应用。初次探测和正式批次初始化均不计入比较。正式批次一次初始化、六对交替顺序共 13 次启动，沿用 Windows 热缓存。原生窗口通过可见性、大小和 WM_NULL 响应判定，首页以 UI Automation 同时识别 Home 与 Settings 判定。测试使用强制可访问性选项，未等待代理服务联网。每次都重新创建进程，保留应用配置和 WebView2 数据。关闭测试进程树可能影响下次启动。

下表时间单位为毫秒。常驻 `rbprewarm` 对主程序提交 16 MiB 映射预读，请求与创建进程并行。计时包括发送请求的时间，排除常驻进程自身初始化。六次请求均返回成功，每次一个映射视图，未用缓冲读取兜底。

| 对次 | 顺序 | 直接窗口 | 预读窗口 | 直接首页 | 预读首页 | 首页差值 |
|---:|---|---:|---:|---:|---:|---:|
| 1 | 直接优先 | 502.69 | 524.62 | 915.35 | 881.88 | −33.47 |
| 2 | 预读优先 | 438.63 | 478.03 | 791.57 | 789.12 | −2.45 |
| 3 | 直接优先 | 418.49 | 501.35 | 814.65 | 761.01 | −53.64 |
| 4 | 预读优先 | 422.78 | 403.95 | 842.87 | 834.79 | −8.08 |
| 5 | 直接优先 | 402.13 | 481.79 | 846.81 | 832.88 | −13.93 |
| 6 | 预读优先 | 472.78 | 410.41 | 838.38 | 766.16 | −72.22 |

首页中位数从 840.625 降至 811.00，配对差中位数 −23.70。窗口中位数从 430.705 升至 479.91，配对差中位数 +30.665。首页六对均提前，窗口四对延后。暂不默认启用此预算。后续比较更小预算和精确范围，并采集磁盘 I/O。此时 V12 服务停止，V13 未加载。上述启动数据不能归因于驱动缓存。

[上游系统代理逻辑](https://github.com/clash-verge-rev/clash-verge-rev/blob/v2.6.0/src-tauri/src/core/sysopt.rs) 在禁用代理时仍可能清除系统代理与 PAC。默认拒绝已有 Verge 配置或活动系统代理与 PAC。输出目录必须不存在。仅在允许短暂断开代理且无人同时编辑网络设置的实验环境使用 `--restore-proxy`。正式批次每次均检测到代理开关及两项连接配置变化，逐轮恢复，结束时六个字段与启动前一致。主进程逻辑读计数无法代表物理读盘。

```powershell
./build/build.ps1 -Target app-prewarm
python -B tests/e2e/v13_clash_startup.py "$bin/clash-verge.exe" src/tools/rbprewarm/build/rbprewarm.exe "$env:TEMP/verge-pairs-01" --pairs 6 --mib 16
```

## 首页与核心监听的时间差

Clash Verge Rev 2.6.0 的 [启动流程](https://github.com/clash-verge-rev/clash-verge-rev/blob/v2.6.0/src-tauri/src/utils/resolve/mod.rs#L53-L96) 依次调用窗口初始化与资源初始化，之后启动核心初始化任务。窗口创建调用结束、窗口首次响应、首页可见、核心报告监听是四个不同的时点。仅解析已有应用日志，不连接代理端口，不把监听日志当成外网连通证明。

2026-12-20 晚，普通用户、空配置、16 MiB 主程序前缀提示、未加载缓存驱动、未启用 WPR。首轮 log-phase-01 用应用自身的警告时间戳对齐保留的核心日志，估算首页 4,054 ms、监听 4,925 ms。log-phase-02 的固定 1.5 秒观察期漏掉一条监听记录，四次正式启动只观察到三条，不计算成对监听差值。

在原命令添加 `--observe-core` 后，仍先采集首页时间和磁盘计数。自首页起等待 1.5 秒，再按需每 200 ms 复查隔离配置的 sidecar 日志，观察至约 5 秒。记录首次配置、API 管道与混合代理监听时间，只保存相对时间和警告分类。记录时钟跳变、日志缺失和无匹配行。首页后的磁盘计数覆盖至观察结束，包含后台活动及日志读取。即使日志过早轮转或未及时刷出，也不能把缺测填为零。

log-phase-03 的初始化不计入以下两对。时间单位为毫秒。窗口和首页使用单调时钟，核心监听按本地日志毫秒时间戳对齐，取整会引入少量差异。

| 对次 | 启动方式 | 窗口 | 首页 | 核心监听 | 监听晚于首页 | 首页后整机读盘 |
|---|---|---:|---:|---:|---:|---:|
| 1 | 直接 | 1863.52 | 2914.31 | 4085 | 1171 | 12 KiB |
| 1 | 预读 | 1716.01 | 3183.48 | 4084 | 900 | 0 |
| 2 | 预读 | 1753.84 | 2727.16 | 3830 | 1103 | 0 |
| 2 | 直接 | 1717.63 | 2783.72 | 3854 | 1071 | 0 |

预读相对直接启动的首页差为 +269.17 和 −56.56 ms，监听差为 −1 和 −24 ms。四次从核心报告配置开始至监听只用了 17 至 20 ms，较长间隔位于配置开始之前。每次都观察到连接警告，有些延续至首页之后。不能据此确定具体重试目标或将警告跨度折算为可节省时间。后续应优先确认首页之前哪些文件存在实际磁盘读取。所有批次已恢复并复核原代理。没有安装 Clash 服务。

## 按文件核对启动读盘

`tests/e2e/v13_clash_startup.py` 在每次启动的 runs.jsonl 中记录主进程 main_pid。旧文件缺失 PID 时不能用于此分析。在独立的 Windows 记录器会话中使用 DiskIO.Light 与 FileIO.Light，覆盖一次初始化和一对直接、预读启动。只给记录器提权。应用使用普通用户的新配置，遵守前述代理恢复约束。原始 ETL 和导出文件含其他进程及路径，仅限本机。诊断轮不计入正式性能对比。

下面只导出并分析已完成的本机录制。将 disk.etl 和应用输出目录 runs 放在同一新目录下，以下命令在仓库根目录执行。需要 Windows Performance Toolkit。

```powershell
$trace = Join-Path $env:LOCALAPPDATA 'RAMBlockCache-Toolchain/V13-ClashVerge/disktrace-01'
foreach ($spec in 'tracestats,tracestats','tree,process,-tree','detail,diskio,-detail') {
    $name, $action, $extra = $spec.Split(',')
    $params = @('-i', "$trace/disk.etl", '-a', $action)
    if ($extra) { $params += $extra }
    $report = & xperf.exe @params
    if ($LASTEXITCODE) { throw "xperf failed for $name" }
    $report | Set-Content -LiteralPath "$trace/$name.txt" -Encoding utf8
}
python -B tests/e2e/v13_startup_trace.py $trace
```

分析器核对丢失缓冲区、丢失事件、主进程 PID 和生命周期。根据进程创建时间、恢复线程和首页识别耗时估算边界。read_bytes 和 read_ops 只统计落在内部区间的完整磁盘请求，boundary_bytes 单列进程创建前可能的预读、首页边界附近的请求及跨界读取。按文件名或目录识别主映像、核心、用户配置及 WebView2，无法解析路径的请求单列。统计涵盖整台来宾机，同名文件及并行进程可能混入。不能据此判断某个进程必然等待了该请求，也不能折算宿主机实际读盘。

分析器另列 `phase_bytes`、`xperf_process_bytes` 和 `read_in_flight_us`。窗口出现时刻有估计区间，跨过该区间的请求进入 window_boundary。每个文件类别按进程名及主进程 PID 单独计数。四个地理数据库依照 resources 和配置目录区分。读取在途时间取完整请求区间的并集，不重复累加重叠的请求，也不能解释为 UI 等待时间。

历史 tar 首次打开轨迹说明为什么要同时核对文件和进程。三份未预读归档各 37 次读盘中，每份均有 33 次记在 System、2 次在 tar.exe、2 次在 MsMpEng.exe。按归档路径统计，tar 进程存活期间的读取在途时间分别为 11.385、6.021、7.320 ms。即时预读及提前预读组的归档读均已在 tar 创建之前结束。这是旧版独立轨迹，与本次 Clash 数据分开。

## 4 MiB 启动对照

独立批次使用一次初始化、三次训练和六组三路交叉对照。每种顺序出现一次。训练只记录窗口首次响应时主程序映像的驻留页号，三个样本各为 2,050、1,883 和 1,904 页。Rust 工具按 PE 节表换算文件偏移，按重合字节和出现次数平方评分，合并 64 KiB 块，最终选定 34 段。训练时间不计入对照。驻留信号只反映 [QueryWorkingSetEx](https://learn.microsoft.com/en-us/windows/win32/api/psapi/nf-psapi-queryworkingsetex) 的采样时刻，不代表物理文件访问轨迹。

| 方案 | 窗口中位数 ms | 首页中位数 ms | 首页相对直接启动配对差 ms | 首页更快组数 |
|---|---:|---:|---:|---:|
| 直接启动 | 469.99 | 856.02 | — | — |
| 开头 4 MiB | 496.885 | 859.61 | +6.175 | 3/6 |
| 按样本选 4 MiB | 512.92 | 879.78 | +18.535 | 1/6 |

三种方案的来宾机总读取中位数均为 752,128 字节、28 次。PDH 计数包含背景读取。两种预读均无稳定收益，保持默认直接启动。V13 在此期间未加载。不同批次的 16 MiB 和 4 MiB 数据不作配对比较。以下命令适用于无代理的隔离账户。

```powershell
cargo build --offline --release --manifest-path src/core-rs/Cargo.toml --bin rbc-startup
python -B tests/e2e/v13_clash_startup.py "$bin/clash-verge.exe" src/tools/rbprewarm/build/rbprewarm.exe "$env:TEMP/verge-4m" --planner src/core-rs/target/release/rbc-startup.exe --pairs 6 --mib 4
```

## 13.0.0.3 受控装载记录

实验服务 `RAMBlockCacheV13Flt`、同名 SYS/INF、端口和实验高度与 V12 分开。仅手动挂载。测试高度 370030.13 不用于发布。独立 INF 使用 [Driver Store 原始驱动包](https://learn.microsoft.com/en-us/windows-hardware/drivers/develop/creating-a-primitive-driver) 和 [Parameters 下的实例注册](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/creating-an-inf-file-for-a-minifilter-driver)。打包工具 `src/scripts/New-V13LabPackage.ps1` 默认只生成未签名包。签名需要显式指定已审核的 SYS 哈希和现有测试证书指纹。未改动系统信任库。

本次 InfVerif /w、Inf2Cat、文件验签、SYS 和 INF 目录成员检查通过。Windows build 26300 的隔离实验只挂载了新建的 128 MiB NTFS 虚拟盘。测试过程中 V12 已停止。每种读取跑六轮，校验了 SHA-256 和后续缓冲读取内容。

| 读取大小 | 并发数 | 缺少上下文的请求 | 准入请求 | 命中 |
|---|---:|---:|---:|---:|
| 64 KiB | 1 | 48 | 0 | 0 |
| 4 KiB | 1 | 768 | 0 | 0 |
| 16 KiB | 2 | 384 | 0 | 0 |

三次打开都观察到已有数据映射，测试按零命中判失败。未触发的内核命中、私有回填和并发关闭不可算作实机通过。已卸载过滤器，Windows 安装日志确认删除驱动库包，临时 VHDX 已移除。首次清理时服务项仍标记为待删除，需重启后复核。

重启后服务返回 1060。第二轮在独立的两次挂载间分开创建与读取，三组请求数和拒绝原因与上表一致。18 轮摘要、三组覆盖写后直读和缓冲重读均正确。实测并未进入缓存，关闭时零占用无法证明回收成功。包和 VHDX 已删除，服务再次处于停止、禁用、待删除状态。两个结果字段 passed 和 cleanup 均为 false。

## 13.0.0.4 只读卷实验

Windows 的 [SECTION_OBJECT_POINTERS](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/ns-wdm-_section_object_pointers) 包含缓存管理器和内存管理器使用的状态。仅凭数据节存在无法断定有用户写映射，也不能证明文件不可变。实验保留默认拒绝策略，只有手动装载的 V13 同时启用遥测和 ReadOnlyVolumeLab 时才尝试新路径。每次候选打开都要求本机 NTFS、[FltIsVolumeWritable](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/fltkernel/nf-fltkernel-fltisvolumewritable) 查询成功且磁盘不可写、文件系统返回 FILE_READ_ONLY_VOLUME。查询失败时旁路。实验期间禁止切换卷写保护或修改后端镜像。

已有数据节还要通过 [MmDoesFileHaveUserWritableReferences](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/nf-ntifs-mmdoesfilehaveuserwritablereferences) 检查。该检查只能额外拒绝请求。镜像节、缺失节指针仍拒绝。发布上下文后及读取路径重复检查，观察到不允许的状态就永久撤销当前流并使旧代失效。独占、异步、无缓冲、同一文件对象等限制仍然生效。

用 `tests/e2e/Invoke-V13VolumeLab.ps1` 预检，显式 -Run 才装载。首先在可写卷上验证第四个文件确实触发磁盘拒绝且零准入，并覆盖写后重读。再将同一临时 VHDX 只读重挂，验证三种读取每轮完整准入、首轮之后存在命中、逐轮哈希与字节计数正确。最后检查驻留字节、脏字节、活动流和在途填充字节全部归零。每轮耗时为一遍工作负载的用时，排除等待回填的时间。尚未完成全部实机测试、低内存、竞争失效和 Driver Verifier 验证。勿将实验包覆盖到 V12。

### .4 蓝屏与 .5 修正

停止使用 .4。可写卷负对照记录一次拒绝、32 次无上下文、零准入，覆盖写后两种读取正确。只读重挂和手动挂载成功，但 Windows 随后蓝屏重启。只读测量文件为空，无法报告命中或性能。KD 确认退出进程为 python.exe，栈在 nt!MmDeleteProcessAddressSpace，错误 [0x76 PROCESS_HAS_LOCKED_PAGES](https://learn.microsoft.com/en-us/windows-hardware/drivers/debugger/bug-check-0x76--process-has-locked-pages) 的第一参数为零，第三参数为 0x1e0，即 480 个未解锁页。第四参数为零，缺少锁页来源调用栈，不能从该转储直接确定责任驱动。

高风险路径是 .4 在预读回调里通过 [FltLockUserBuffer](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/fltkernel/nf-fltkernel-fltlockuserbuffer) 生成 MDL 后，又在未命中时替换同一个请求的 MDL。.5 取消这种组合，按以下规则管理生命周期。

- 请求自带的 MDL 只借用，不解锁、不释放。无 MDL 时只在原请求进程中探测用户目标，独立分配 MDL，以写访问在异常处理内调用 [MmProbeAndLockPages](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-mmprobeandlockpages)。此 MDL 从不插入回调数据。
- 命中、放弃、映射失败、取消和排空均结束自有锁页。未命中时先交付，再解锁和释放目标，最后才可排队回填。替换到请求中的非分页暂存 MDL 仍由 [FltMgr 管理](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/modifying-parameters)。
- 由测试宿主注入分配、探测和映射失败，执行 1,200 次模拟交付和清理。宿主不执行内核分页操作。实机测试逐轮同步写入 JSONL 并检查 owned_pins_now，结束还需核对进程退出和系统事件。此计数只覆盖项目自有 MDL，不代表全系统锁页。

### .5 隔离卷实测

2026-12-20 13:25，Windows 11 build 26300。仅手动挂载临时 V 盘，V12 停止。可写阶段 32 次读取全部旁路，覆盖后两种重读内容正确。只读重挂后，三个 512 KiB 文件各读六遍，三次打开都观察到已有数据节，均通过只读验证。每轮内容与预期一致。

| 读大小及并发 | 首轮命中 | 后五轮命中 | 首轮用时 µs | 后五轮中位 µs |
|---|---:|---:|---:|---:|
| 64 KiB × 1 | 0/8 | 40/40 | 4756.0 | 212.8 |
| 4 KiB × 1 | 0/128 | 640/640 | 72852.1 | 2427.2 |
| 16 KiB × 2 | 3/64 | 320/320 | 20983.0 | 3706.0 |

合计 1,003/1,200 次命中，命中字节 10,534,912/12,582,912。双读者在首轮可复用另一读者刚回填的块。单读者记录各次读耗时之和，双读者记录两线程同步开始至完成的耗时。轮间等待和写日志时间不计入表内。该表缺少未挂载对照，不能当作相对 Windows 或应用启动的提速。

18 个轮末观测点的自有锁页计数均为零。关闭后 3,518 ms，驻留、脏数据、活动流、在途回填和自有锁页五项归零。测试进程退出后无新增蓝屏事件，单次通过尚不足以证明所有并发和异常路径安全。Windows 已删除驱动库包，临时盘已卸载并移除。服务仍为停止、禁用、待删除，因此 passed 为 true，cleanup 为 false。离线复核工具 `tests/e2e/v13_volume_report.py` 读取证据目录，返回 0 表示读与清理通过，1 表示证据失败或不完整，2 表示读通过而清理未完成。

显式添加 `-Compare` 后，首次验证不计入对照。保持同一只读卷与驱动版本，按未挂载→挂载、挂载→未挂载的顺序交替四对。未挂载组仍保留驱动和遥测端口，要求卷上没有实例且计数没有活动。每组都重新打开，校验摘要并等资源归零。用 `tests/e2e/v13_volume_pairs.py` 对每种块大小分别计算首轮、后五轮中位和六轮总计的组内差值。负数代表挂载组更快。

### 同卷对照的证据检查

旧版成对分析会接受一份矛盾的模拟日志，其中未挂载组的汇总为零，原始计数却有 1,003 次命中。首次 .5 单独验证已有逐轮核算，不受该问题影响。两类报告现在共用逐轮核算。再次读取 live-05-01 的结果仍是 1,003/1,200，清理未完成。

每次比较都从最初读验证结束时的累积计数开始核对。八个子进程依次写入配对编号、挂载状态、夹具目录标识、单调时钟、前后计数和 18 个轮末观察值。分析程序核对前后连续性、运行顺序、首轮约束、命中和字节增量、流数量、锁页及最终回收。未挂载时驱动的累计值可以非零，但整个阶段不能增加。拒绝缺少边界记录的旧模拟对照。

加 `-Compare -IncludeTar` 可在每次直读验证完成且缓存释放后运行 Windows 自带 tar.exe。用启动前创建的同一个 ZIP，将 512 KiB 成员解压到标准输出，计时从创建进程前到完整接收数据并退出。核对原始字节、长度和 SHA-256。记录应用期间的驱动全局计数差，包括准入拒绝原因。未挂载组出现读或准入活动立即判为对照无效。挂载组的计数含同卷后台活动，不能代替进程级 I/O 追踪。

### .5 同卷实测与普通读取

2026-12-20 17:19 至 17:20，重新启动清除旧服务后，使用相同签名包和全新 128 MiB VHDX。可写对照 32 次全旁路，覆盖重开正确。只读初验命中 1,007/1,200，关闭后 3,775 ms 回收。下面的四对比较另计。耗时仅含读阶段，单读者逐次累加，双读者计并发区间。每对先用未挂载耗时除以挂载耗时，再取四对中位数。首轮指每次重开后的第一遍，没有清空 Windows 或宿主机缓存。

| 读大小及并发 | 首轮配对差 ms | 重复读未挂载中位 ms | 重复读挂载中位 ms | 重复读倍数 | 六轮合计倍数 |
|---|---:|---:|---:|---:|---:|
| 64 KiB × 1 | +0.409 | 4.370 | 0.230 | 19.11 | 4.49 |
| 4 KiB × 1 | +1.654 | 63.143 | 1.945 | 33.20 | 5.09 |
| 16 KiB × 2 | +0.129 | 22.090 | 3.749 | 5.89 | 3.22 |

各负载后五轮的中位耗时在四对中均下降。挂载组合计命中 4,010/4,800，其中首轮 11/800，后五轮 3,999/4,000。第三对双读者第六轮命中 63/64 次。摘要通过，轮末无在途回填或自有锁页。现有计数不能区分集合争用、暂存分配失败等原因。四次关闭后等待 3,274 至 3,528 ms，五项资源均归零。未挂载组驱动读计数均无变化。

Windows tar 八次完整输出均通过校验。挂载组耗时中位 35.559 ms，未挂载组 38.255 ms，四对均缩短，配对差中位 −2.555 ms。第一次未挂载耗时 75.418 ms，明显高于其余样本。挂载期间累计 options 6、flags 48、准入读取 0、命中 0。**本轮没有驱动缓存加速 tar 的证据。**

离线运行 `python -B tests/e2e/v13_volume_pairs.py "$lab/live-05-02" --tar --detail` 可复算倍数、逐轮命中总数和应用期间的计数。去掉 `--detail` 的输出与原始 pairs.json 一致。测试通过，清理未完成。临时盘与驱动库包已删除，服务停止且待删除。未自动重启。

## Clash Verge Rev 预读时机对照

在同一批次用 `--after-window --pairs 6 --mib 4` 替换上文的学习参数。每种排列执行一次，排除一次初始化。V13 停止，逐轮恢复并复核代理。窗口出现后才提交的预读无法解释先前的窗口时间变化。以下差值为各组相对直接启动的配对中位数，与独立中位数之差可能不同。

| 提交时机 | 首页中位 ms | 首页配对差 ms | 窗口到首页配对差 ms | 首页更快 | 来宾机读字节中位 |
|---|---:|---:|---:|---:|---:|
| 直接启动 | 2808.16 | 0 | 0 | — | 779776 |
| 启动前提交 | 2856.14 | +47.925 | +45.935 | 2/6 | 752640 |
| 窗口出现后提交 | 2879.39 | −13.49 | +12.97 | 4/6 | 752640 |

三组作业进程数中位数均为 9。作业的逻辑读传输约 9.5 MB，CPU 时间为进程树累计值，不含外部预读进程。来宾机磁盘数值包含背景活动，无法单独归因到应用。窗口后预读没有稳定降低其可影响阶段的耗时。继续默认直接启动。不同批次绝对时间差异很大，不跨批次相减。

## Clash Verge Rev 预读分段对照

Rust 工具 `rbc-startup` 通过 `--max-ranges N` 限制文件范围数。先按原策略挑选得分最高的 64 KiB 块。若分段超限，在总块数和分段数的双重限制下，用动态规划寻找总得分最高的连续区间组合。未观测到的块会断开区间。若计算需要超过 16,777,216 个状态，回退到按排名缩减候选块的有界算法，不保证达到最高分。限制范围数可能减少实际预读字节。

用前一批 learn4-r1 的三个样本做三折留一验证。每次仅用两个样本训练，第三个统计文件范围与驻留页面的重叠字节。4 MiB 预算下，原方案的覆盖字节中位数为 3,372,228，16 段为 3,196,928，8 段为 2,878,464。16 段保留原方案约 94.8% 的覆盖字节，对应全部文件支持的驻留字节约 41.1%。这些数据不代表物理读盘或驱动命中。6 种限制、3 个留出样本的 18 个结果与独立按 PE 区间交叉计算的值一致。

以下示例从同一版本应用采集的三个样本中留出一个。如需比较不同策略，保持训练文件与留出文件相同。省略 `--max-ranges` 即可恢复原有范围预算。

```powershell
$planner = 'src/core-rs/target/release/rbc-startup.exe'
& $planner "$bin/clash-verge.exe" 4 --max-ranges 16 --holdout "$data/sample-3.txt" "$data/sample-1.txt" "$data/sample-2.txt"
```

实机测试沿用前文启动命令，增加 `--max-ranges 16`，此时三组为直接、限制分段和原学习方案。compact16-r1 重新采集三个训练样本，每组正式启动六次，覆盖全部顺序。两种预读均申请 4,194,304 字节，均使用一个映射视图。V13 停止，代理已逐轮恢复和复核。

| 方案 | 窗口中位 ms | 首页中位 ms | 首页配对差 ms | 首页快于直接启动 |
|---|---:|---:|---:|---:|
| 直接 | 1581.150 | 2897.305 | 0 | — |
| 16 段 | 1582.330 | 2873.780 | −11.725 | 3/6 |
| 原方案 35 段 | 1655.675 | 2879.265 | +5.640 | 3/6 |

三组来宾机读取的中位数均为 752,128 字节、28 次。16 段首页的配对差从 −118.74 到 +119.68 ms，未显示稳定收益。保留显式实验入口，默认不启用。后续应先定位主镜像以外的启动开销，再决定是否扩大预读。
