# RAMBlockCache 应用加速调研与迭代路线

2026-12-11 · VMware Windows 11 x64 · GitHub 基线 7df2cdc，含本地 V12 对齐修复与遥测

## 当前证据

| 场景 | 已验证结果 | 结论 |
|---|---|---|
| 512 KiB 独占异步无缓冲读取 | 四组配对共 224/256 次 L1 命中，热读吞吐中位数约 522 → 7,238 MiB/s，首轮约 393 → 351 MiB/s | V12 能加速符合准入条件的热读。该计时只包含块读取等待，宿主缓存状态未知 |
| Windows tar 解压与 Git 源码搜索 | 两个任务输出均一致，L1 准入及命中均为零。进程耗时中位数约 22.75 → 21.44 ms、59.89 → 59.94 ms | 已验证这两个任务的基本兼容性，未测到缓存加速 |
| 手动预读后立即启动任务 | 已热的 tar/Git 任务计入预读后约 22 → 117 ms、49 → 148 ms | 将现有 Python 预读插入启动关键路径没有收益。提前预读与应用首次打开仍需单独实验 |

本机证据位于 %LOCALAPPDATA%\RAMBlockCache-Toolchain 下的 V12-AB-20261211-215547/summary.json、V12-Apps-20261211-215941/summary.json 与 V12-AppAdmission-20261211-220534/app-prewarm-comparison.json。

V12 在文件打开时检查 NTFS、独占、异步、无缓冲和无映射状态，在读回调里继续检查非分页 IRP、原文件对象、长度、偏移、设备对齐与缓冲区。应用试验中 open_options 与 read_flags 增加，open_admitted 始终为零。现有计数是整机增量，单个应用和文件的具体 I/O 模式需要按进程与路径取证。源码见 [打开准入](../../src/minifilter/rb_flt_ctx.c#L188)、[读取路径](../../src/minifilter/rb_flt_io.c#L105) 与 [测量入口](../../tests/e2e/v12_read_benchmark.py#L36)。

后续已采集 tar/Git 的一组 V12/原生 Windows ETW，零丢失事件，输出完整性一致。两份来宾磁盘路径汇总均未见输入 ZIP 或 Git pack/idx 的读请求；少量进程读主要伴随运行库硬缺页。已热的这两个样本无需优先加做输入缓存。另确认同一文件在 V12 卸载时支持 BypassIO，挂载时返回状态 506、阻断者 RAMBlockCacheFlt。证据见本机 V12-ETW-20261211-222949/findings.md 及原始轨迹。

首次打开预读已有一个正向样本。用 9 个各自独立、无缓冲写入的 4 MiB ZIP，轮换无预读、即时预读、提前 250 ms 预读，tar 从归档抽出同一数据项，全部哈希通过。前台中位数 49.65 / 31.81 / 32.34 ms，即时预读连同预读成本 41.93 ms，3 组中 2 组更快。每个归档来宾磁盘均读 4,259,840 B，未预读 37 次均在 tar 进程期间，预读 6 次均发生在 tar 进程启动前。提前 250 ms 的人为等待计入完整时间为 283.14 ms，快速响应需要提前的真实用户信号；单样本场景不做默认启用依据。证据见本机 V12-FirstOpen-20261211-230840/summary.json。

Git 首次打开对照使用 9 份独立对象库，固定源码搜索，输出与 730 行参考的 SHA-256 一致。无预读、仅 idx、整 pack 加 idx 的端到端中位数依次为 96.56、100.58、92.44 ms，来宾对象库读字节中位数约为 3.94、3.94、12.45 MiB。整包预读将读盘移到 Git 启动前，但带来约 3.16 倍读量。三次无预读 FileIO 轨迹得到相同的 71 个 64 KiB 对齐块，可合并成 7 段、请求约 4.38 MiB。候选范围来自文件逻辑偏移。随后实现只读映射分段、单次 PrefetchVirtualMemory 提交，在 9 份新的同内容对象库测试。无预读 / 范围 / 整包总耗时中位数为 95.82 / 88.31 / 89.32 ms，来宾对象库读量 3.94 / 4.45 / 12.45 MiB。范围读取量较整包低 64.3%，3 组均快于各自无预读对照，9 轮输出哈希一致。固定 pack 与提交，跨提交及其他仓库仍待验证。证据见本机 V12-GitRangePrefetch-20261211-234027/summary.json。见本机 V12-GitFirstOpen-20261211-231808/summary.json 和 candidate-pack-ranges.json。

## 实现方向

| 目标 | 建议实现 | 关键验证 |
|---|---|---|
| 日常应用启动和首次打开 | 用 ETW 找到启动关键路径上的实际存储等待。对已知文件范围和可预测的启动信号，使用现有 Windows 缓存做提前、按需预读。先复用用户态实验工具证明有效，再评估将预读移入常驻用户态工作进程 | 测应用就绪时间、预读耗时与提前量、硬缺页、虚拟磁盘读取、后台 CPU 和内存。已热、预算耗尽、内存不足或取消时回退 |
| tar 解压与 Git 搜索 | 将真实应用作为固定回归工作负载。tar 分辨归档读取、解压 CPU、创建文件和目标盘写入，Git 分辨 pack/索引读取、对象解压、搜索和输出。只对耗时占比明显的阶段设计干预 | tar 核对路径和逐文件哈希，Git 核对原始输出。输入路径预读要在独立的首次打开样本中证明收益，已热任务继续用于检验额外开销 |
| V12 无缓冲应用 | 保留当前直读快路径。先验证较大工作集、不同队列深度、首次读开销和压力回收。只有存在明确的应用控制权时，再评估应用侧适配，使其自然产生合格的异步无缓冲请求 | 分别测首次未命中、稳定命中、淘汰后回填、宿主读字节、填充失败和非分页池。用真实重复读验证净收益 |
| 普通缓冲或映射读透明加速 | 先做观测型实验，记录请求阶段、进程和文件标识以及旁路原因。只有在 Windows 缓存以下存在重复存储读取，且用户态预读无法覆盖时，启动独立的只读实验分支 | 初期使用独立的非系统测试卷和明确的只读数据范围。覆盖写入、截断、重命名、映射、共享、Oplock、EOF、文件指针、并发与卸载。跨过一致性门禁后再评估扩大范围 |

Windows 已用 Cache Manager 处理普通文件缓存。对已有文件系统缓存的普通读，再复制一份 V12 缓存会占用额外内存，并引入另一套数据有效期。Fast I/O、普通 IRP、分页和建映射各有契约。保持 Windows 的缓存与映射语义，新的实验范围必须明确证明其失效与回退规则。微软的建映射同步回调也限制了可返回失败的条件。[Windows 文件缓存](https://learn.microsoft.com/en-us/windows/win32/fileio/file-caching) · [IRP 与 Fast I/O](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/operations-that-can-be-irp-based-or-fast-i-o) · [建映射同步契约](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/flt-parameters-for-irp-mj-acquire-for-section-synchronization) · [Oplock 同步](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/oplock-synchronization)

当前 [手动预读工具](../../src/scripts/v12_app_prewarm.py) 可作为实验载体。建议先从 ETW 提取确实被访问的少量文件范围，再比较提前预读和无预读。记录预读成功仅表示 Windows 接受请求，实际驻留和启动收益由测量确认。微软说明该接口会利用物理内存，低内存时提示可能部分生效，也可能失败。[PrefetchVirtualMemory](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-prefetchvirtualmemory)

V11 现有卷层也对全部分页 IRP 直接透传，源码记录了以往尝试拦截分页路径时的稳定性问题。仓库中 V11 的历史热读值来自直读试验，无法推导日常应用启动收益。如果未来确需卷块级只读层，先在非系统测试卷验证独立原型和物理 I/O 收益，维持直写与可恢复部署。V11/V12 不叠加作性能对照。[V11 分页旁路](../../src/driver/rbio.c#L453) · [Windows 存储筛选器架构](https://learn.microsoft.com/en-us/windows-hardware/drivers/storage/storage-filter-drivers)

直读路线的第一个优化目标是首轮开销。分别测量每次打开的卷几何查询与流上下文创建、读回填的排队至执行时间、缓冲复制和非分页池占用。如果卷几何查询在跟踪里占比明显，可把固定卷属性搬到实例上下文，按挂载生命周期重建；如果回填队列延迟集中在低频或一次性读取，优先降低无效回填。每个改动单独复测首轮、热读及淘汰回填。

## 下一轮执行顺序

1. **先取得应用归因。** 本机已发现 WPR/WPA，WPR 列出了 CPU、FileIO、DiskIO、Minifilter 等配置。用原生 Windows、V12 Baseline 和预读实验三种模式分别记录 tar、Git 和一个有明确就绪信号的日常应用。按进程树、路径、时间线关联文件读取、磁盘请求、硬缺页、CPU 和等待。CLI 使用成功退出加内容检查作为完成信号。GUI 使用首个可操作窗口、文档已加载或应用事件，加固定自动化判据。先采少量诊断轨迹，正式计时另跑以隔离 ETW 开销。[WPR](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/introduction-to-wpr) · [资源配置](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/recording-for-resource-based-analysis) · [硬缺页与进程事件](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/recording-for-basic-system-diagnosis) · [响应性与关键路径](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/optimizing-performance-and-responsiveness)
2. **分开测首次打开与热重开。** 固定 VM 内存、vCPU、磁盘拓扑、文件版本、防护软件和背景负载，交替实验顺序。来宾重启后的首开标记为“来宾首次打开”，并记录启动后等待时间、实际读盘字节和缓存状态。宿主没有独立采样时把物理读盘和宿主冷热标为未知。报告每组分布、配对差值及长尾，避免只报最快样本。正式对比可从每场景 20 组配对开始，根据方差与目标收益调整。[Windows 无缓冲读取边界](https://learn.microsoft.com/en-us/windows/win32/fileio/file-buffering)
3. **只把已证实的存储等待交给预读。** 若 ETW 确认启动关键路径有实际读盘等待，选出所需文件和范围，比较无预读、需求前预读及启动时串行预读。用现有工具先验证方向，跨过净收益验收后再考虑常驻进程、低优先级、取消、字节预算和内存回退。若 tar/Git 主要耗时在 CPU 或输出写入，分别优化热点阶段或保持 Windows 原路径。阶段指标包括就绪 p50/p95、额外磁盘字节、CPU、内存与输出正确性。[PrefetchVirtualMemory](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-prefetchvirtualmemory)
4. **把兼容性回归加入发布门禁。** 保留 V12 的手动启动、验签和回滚，分开运行完整性、并发、内存回收、VM 重启、Filter Verifier 和 HLK。固定包与实装哈希。旧版挂载后会阻断 BypassIO（状态 506）。12.0.0.5 更新能力声明并处理查询与启用时的缓存状态，在本机 VMware 虚拟 NVMe 验证了查询、实际启用、数据一致性以及普通句柄重新命中。DirectStorage 业务性能仍待验证。[BypassIO](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/bypassio) · [Filter Verifier](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/development-and-testing-tools) · [HLK Filter.Driver](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/installing-a-minifilter-driver)
5. **再决定是否开发透明缓冲 L1。** 只有可复现的实际 I/O 瓶颈和上两条路线的收益边界清楚后，才给该实验投入驱动开发。测试窗口内需要覆盖不同文件对象、映射与普通读取混用、共享写入、截断后的长度、Oplock 中断、硬链接、路径替换、低内存与卸载。所有内容一致性用例通过，回退可用，且应用 p95 有可复现改善，才考虑逐步扩大。如果对比 PrimoCache，先对齐 RAM 容量和只读策略，关闭 SSD L2 与延迟写，避免把配置差异算成读缓存收益。[PrimoCache 配置术语](https://www.romexsoftware.com/en-us/primo-cache/terms-configuration.html)

## 决策标准

V12 .10 的实机采样已经把无缓冲直读被排除的原因定位到数据 section。现有条件包括独占异步 NTFS 句柄，新增原因计数和同进程夹具使复现与现有文件的历史状态解耦。另一个本机试验中，保留只读映射视图且关闭原句柄后，独占读取可打开。可写视图依然存在时返回共享冲突。后续验证需要分别覆盖只读视图、写入后尚未完成回写的缓存、断锁即时继续的可写映射、ADS、截断、硬链接及卸载。NTFS oplock 的真实授予只验证一部分安全条件，候选应先测持续的撤销和回填顺序，再决定扩大可服务的范围。[Windows 文件共享规则](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew) · [Oplock 授予](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/granting-oplocks) · [创建映射时的断锁规则](https://learn.microsoft.com/en-us/windows-hardware/drivers/ifs/fs-filter-acquire-for-section-synchronization2)

原生启动器的首次打开实验使用 16 份新对象库。来宾 ETW 在所有无预读样本中记录到 Git 运行期间 4,134,912 B 对象库读盘，两种准确预读则均在 Git 启动前读取 4,663,296 B。原生预读完整耗时中位数 222.63 ms，Python 预读 534.90 ms，直接 Git 198.64 ms。原生实现已缩短启动器开销，而串行预读的完整耗时在此次四对中都高于直接启动。当前保留按需启动，提前预读仍需用真实使用信号验证。固定 V12 12.0.0.8，输出 SHA-256 一致，ETW 零丢事件。证据位于本机 `DeepAudit/git-wpr-launch-e29a8e1f5847/result`。[Windows 预读 API](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-prefetchvirtualmemory) · [WPR 命令行](https://learn.microsoft.com/en-us/windows-hardware/test/wpt/wpr-command-line-options)

应用是否变快看从开始到可用的完整耗时，驱动是否工作看准入与命中，是否减少系统负担看 CPU、被访问的内存和虚拟磁盘字节。三组证据应来自同一个可复现的场景。一次热点吞吐提升只支持该负载的结论。建议把输出正确、可恢复、p95 无退化作为每阶段验收条件，缓存收益与内存/CPU 成本按场景单独记录。
