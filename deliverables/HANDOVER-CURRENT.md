# HANDOVER-CURRENT — 活交接（任何时刻都是当前真相）

> 本文件是**活文件**：每完成一个可验证步骤就原地更新，不攒到最后。
> 上下文被压缩时，接手人只读本文件 + `AGENTS.md` 即可继续，无需历史对话。
>
> **上一版完整快照** = `deliverables/341-handover-2026-12-10.md`
> （191,301 B / sha256 `d0a0b737…` / 3787 行，内含 11-22 → 12-06 全部 §0.x 时间倒序段）。
> 需要追溯历史时读它。
>
> **下一个可用编号 = 342**

---

## §0 当前工作树（2026-12-20）

当前批次为 V13 13.0.0.5。隔离卷四对实测通过，重复直读 3,999/4,000 次命中，Windows tar 零准入。卸载后服务待删除。**停用 .4，测试期间发生 0x76 蓝屏。** 先读 [实机记录和测试边界](design/v13-rust-core.md)。远程开发分支 v13-rust-cache，本地保留 main 原工作状态，勿覆盖。

- .3 在可写卷重挂后 1,200 次读全部未准入。12:59 已按授权重启，待删除服务清除。13:04 在 V 盘装载 .4，可写负对照零准入，覆盖写后直读与缓冲读通过。只读重挂成功，随后蓝屏，13:05 Windows 自动重启。只读阶段没有可用测量，不能宣称已命中。
- %LOCALAPPDATA%/RAMBlockCache-Toolchain/V13-ReadPlanning/live-04-01 下保留 run.log、control.jsonl、kd-local.txt、cleanup.log。系统小型转储 122026-9984-01.dmp 显示 python.exe 退出时仍锁 480 页，未记录具体锁页调用栈。已按哈希核对并移除脱机临时 VHDX 与 oem16.inf，未动 .8。服务查询 1060，驱动库无 V13 残留，V 盘不存在，.8 仍停止。未修改启动项或全局跟踪配置。不要再加载 .4。
- .5 分离用户目标与暂存 MDL，逐轮落盘并检查归零。rev05-build.log 的未签名 SYS 为 27,648 字节，SHA-256 a44da5c106bd9d9dc5c85442ecd8a4746d11e8ffb26530e4decd3520a7efa753。rev05-sign.log 记录独立包 lab-05-signed 验签。Release/ASan 六项宿主、13 项 Python 测试及五项仓库检查通过。打包前检查导入表，已确认 .4 被拒绝，.5 通过。
- 13:25 复测证据在 live-05-01。可写卷 32 次全部旁路，只读卷 1,003/1,200 次命中，首轮后 1,000/1,000。18 轮摘要通过，所有观测点自有锁页数为零，关闭后 3,518 ms 各资源计数归零。进程已退出，无新增蓝屏事件。独立复核命令 `python -B tests/e2e/v13_volume_report.py "$lab/live-05-01"` 返回 2 表示读通过但清理未完成。驱动包和临时盘已删除，服务仍 STOPPED、Start=4、DeleteFlag=1。不要手动删除键。旧 .8 仍停止。
- 17:03 经授权重启，服务已清除。17:19 至 17:20 使用原签名包在全新 128 MiB 临时 NTFS 卷上运行 -Compare -IncludeTar。证据 live-05-02。可写对照 32 次旁路，只读初验 1,007/1,200 命中，3,775 ms 回收。四对同卷比较另计，挂载组 4,010/4,800 命中，未挂载组计数无变化。Windows tar 的 8 次解压内容全部正确，挂载组累计 options 6、flags 48、准入读和命中均为零。原始日志重算与 pairs.json 完全一致。
- 17:20 核对 passed=true、cleanup=false。脚本退出 1，安装器未要求重启。V13 已卸载，临时盘、盘符及驱动库包均已移除，服务仍 STOPPED、Start=4、DeleteFlag=1。V12 .8 仍停止。期间系统事件 41、1001、6008、1074 均为零。保留现场，勿强删注册表键。重新启动需用户另行授权。下一次装载前须确认服务查询返回 1060，使用新审计目录。禁止挂载 C 盘或替换 .8。
- 17:31 用户态 rbprewarm 增加可选 coalesce_ms 与内存不足回退，不改默认请求。app-prewarm 构建成功，EXE SHA-256 4f4d6a94545f0e315c4e690281932244f9fa7c83de40ff10f739669f451c653a。开启 RBC_TEST_SPARSE_PREFETCH、RBC_TEST_COMPRESSED_PREFETCH、RBC_TEST_LARGE_PREFETCH 后 20 项原生测试通过。V13-ClashVerge/worker-coalesce-01.json 记录 16 段计划三次连续提示从总计 12 MiB 减至 4 MiB，未测物理读盘，未启动应用，未测试真实低内存状态。
- 17:43 至 17:44 新增普通用户客户端 src/scripts/rbc_prewarm.py。V13-ReadPlanning/resident-tar-01 和 resident-tar-02 分别为 4 MiB 存储及 2 MiB Deflate ZIP。12 对首次打开均缩短，配对中位降幅 15.81%、10.12%，读盘次数 36 → 6、19 → 4，字节量不变。重开无读盘，12 次提示均合并。两批 48 条正式日志已复算并比对，临时文件已移除。22 项 V13 Python 测试通过。见 [用户态接入和复现](design/v13-rust-core.md#普通用户启动器接入)。
- 22:09 来宾机从睡眠恢复，启动时间仍为 17:03。22:18 至 22:23 完成 V13-ClashVerge/log-phase-01、02、03 普通用户诊断。02 的第二对直接启动缺监听日志，保持缺测。03 加 --observe-core，两对 16 MiB 预读首页差 +269.17、−56.56 ms，核心首次监听差 −1、−24 ms。首页后监听前相隔 900 至 1,171 ms，观察期三次无读盘、一次 12 KiB。未证实重试造成阻塞。三批均逐次恢复原代理，六字段一致，7877 正常，活动用户目录无残留配置，进程已退出。26 项 V13 Python 测试通过。见 [分阶段实测](design/v13-rust-core.md#首页与核心监听的时间差)。
- 下一步用 Windows WPR 定位 Clash Verge Rev 首页前的实际读盘路径，等待用户确认 UAC 时间。仅提升记录器权限，应用继续普通用户运行。V13-ClashVerge/disktrace-01 目前仅准备了 capture.ps1，未生成 ETL。计划一次初始化加一对 --pairs 1 --mib 4 --observe-core --restore-proxy，既有代理必须复原。compact16-r1 中初始化主进程逻辑读取 37,853,585 字节。四个数据库共 37,751,003 字节，安装包资源与生成的配置目录逐一比对 SHA-256 相同。只能作为初次配置读盘线索，不能归因。新日志包含 main_pid，旧日志缺该字段无法与进程树配对。v13_startup_trace.py 按阶段、进程和文件类别分别统计，详情见 [按文件核对启动读盘](design/v13-rust-core.md#按文件核对启动读盘)。不要把 ETL 或用户配置提交到仓库。
- 下列命令离线复核临时卷证据。首个命令退出 2 表示读取通过但清理未完成，第二个命令应返回 0。

```powershell
$lab = Join-Path $env:LOCALAPPDATA 'RAMBlockCache-Toolchain/V13-ReadPlanning'
python -B tests/e2e/v13_volume_report.py "$lab/live-05-02"
python -B tests/e2e/v13_volume_pairs.py "$lab/live-05-02" --tar --detail
```

- --detail 按每对比值取中位，分开报告应用耗时与卷计数，16 项 Python 回归通过。第三对双读者第 6 轮 63/64，不能仅凭总计推断全命中或确定未命中原因。
- Clash Verge Rev 分段对照见 V13-ClashVerge/compact16-r1/summary.json。4 MiB 原方案 35 段和限制 16 段相对直接启动的首页配对中位差为 +5.640、−11.725 ms，均仅 3/6 更快。来宾机读取中位数均为 752,128 字节、28 次。未加载驱动，代理复核通过。Rust 新增 --max-ranges 与 --holdout，4 项规划器测试、14 项 Python 回归、五项仓库检查通过，18 个留一结果与独立计算一致。保持默认直接启动。
- Clash Verge Rev 时机对照见 V13-ClashVerge/timing4-r1/summary.json。18 次正式启动，启动前和窗口后提交的首页配对中位差分别为 +47.925、−13.49 ms。后者在窗口至首页阶段为 +12.97 ms，无稳定改善。代理恢复复核通过。驱动停止期间采集，不能归为驱动加速。
- Rust 只读引擎新增流身份注销和分批回收，预算 128 MiB。C 适配改为私有回填。已通过 Release 和 ASan 两套宿主各 16,000 次并发操作、2,048 次并发关闭、私有交付回归、读规划差分与稀疏读取测试。Rust 工具链在 `%LOCALAPPDATA%/RAMBlockCache-Toolchain/Rust/msvc-1.100.1/bin`。
- Clash Verge Rev 热启动三路对照为 `V13-ClashVerge/learn4-r1/summary.json`。直接、固定开头 4 MiB、按样本 4 MiB 的首页中位数分别为 856.02、859.61、879.78 ms。三组来宾机读盘中位数相同，未启用默认预读。代理已逐轮恢复并复核。

V12 源码目录中旧 ramblockcacheflt.cat 的 SHA-256 前缀为 f7c66f60。SignTool 确认当前 INF 不在其中，已移至本机 V13-ReadPlanning/retired-shared-name/legacy-f7c66f60.cat 存档。制作 V12 安装包时需用匹配的 SYS 与 INF 重新生成目录并签名。安装器依赖的公开根证书保留。

### 上一批 13.0.0.2 记录

- 实验包在 `src/minifilter/x64/V13/lab`。独立服务 RAMBlockCacheV13Flt 使用手动挂载。未签名 SYS 25,600 字节，SHA-256 `a7087b1318f478615bcb334a73344b66f79f08c3645f34e517c76c2158f398f2`。此前与 V12 同名的实验输出已移出构建目录。虚拟机 01:53 重启后原服务 RAMBlockCacheFlt 为手动、已停止。
- 缓存命中、回填、淘汰、失效和压力回收已链接 Rust。保留 C 的 FltMgr 适配和原有准入条件。六项核心宿主运行、20 项桥接测试、41 项状态及启动界面测试通过。尚未实机装载。
- Clash Verge Rev 2.6.0 在用户允许临时切换代理后完成六对热启动。每次结束恢复代理，最终复核一致。16 MiB 常驻预读的首页配对差中位数 −23.70 ms，窗口 +30.665 ms。V13 没有加载。数据位于工具目录 `V13-ClashVerge/paired-16-01/runs.jsonl`。另用 V13 Rust 引擎对两份文件分别顺序回放，16 MiB 下各从零提升到 3,072 个完整块命中。
- 下一步比较较小预读预算与精确范围，继续 V13 独立签名与测试卷验证。普通缓冲读取、内存映射和镜像加载尚未进入 V13 L1。需分开记录 Windows 预读、驱动命中与物理读盘。不可把测试高度作为正式发行配置。

## 历史记录（2026-12-17）

**00:17–00:19 `.12` vs Windows 原生 tar/Git 真实应用对照（用户提权运行 `run-app-ab-12.ps1`）**。4 对交替顺序（1/3 对 Windows→`.12`，2/4 对 `.12`→Windows），每轮 `tar -xf documents.zip`（8 文件 SHA-256 全对）与 `git grep -n -I RAMBlockCache 7df2cdc… -- src tests build`（730 行、摘要 `76b8dfaa…f445d` 全对）；`.12` 以 Telemetry 加载、跑完卸载。结果：
- tar 耗时中位：Windows **19.36 ms** vs `.12` **19.18 ms**（配对差中位 −0.35 ms；4 对 −0.38/−1.74/−0.33/+1.83）。
- git 耗时中位：Windows **46.29 ms** vs `.12` **44.81 ms**（配对差中位 −1.23 ms；4 对 −3.24/−1.27/−1.19/−0.59，约 −2.7%，属波动范围）。
- `.12` 遥测增量：8 次试验 `read_requests / read_hits / read_hit_bytes` 全部为 **0**——两个已热负载由 Windows 缓存供给，不进入 V12 L1，无提速也无回退（与 12-11 ETW 归因一致）；未达"双倍提速"。
- 结束时恢复 `.8`（`result.txt=0`，`PASS: FOUR PAIRED TRIALS`、`PASS: BASELINE RESTORED`）；当前 `.8` Running/Manual、SYS `E511554C…9224`、`EnableTelemetry` 不存在。
- 证据：`Audit-20261215/app-ab-12/{1..4}-{Windows,V12}.json`、`run.log`、`Run-V12AppAB.ps1`。

**00:13–00:15 `.12`（热块留存）实机加载与真实遥测验证（用户提权运行 `run-v12-hotretention.ps1` + 本会话普通权限 WebView2 检查）**。`.8` 停止后置 `EnableTelemetry=1`，部署并加载 `Lab-V12-HotRetention-12.0.0.12`（SYS `1B4F05DC…1DA5`，INF `98605C9C…966E`），真实桥 `/rb/v12/status` 返回 `available`、`driverVersion=12.0.0.12`、2048 MiB / 4096 B / 读开 / 回写关 / L2 关；Edge 与真实 WebView2 宿主均显示「V12 状态 / 驱动 12.0.0.12 / V12 遥测在线 / 准入诊断」，零页面错误（`Audit-20261215/live-native.png`、`live-edge-result.json`、`live-native-result.json`）。
- 读路径：重启后已知夹具与新写入的 `fresh-512k.bin`（`--fresh-from baseline-4k.bin`，SHA `7aa299c7…`）两次打开均被准入门拒绝（`openSections` 0→1→2、`openAdmitted=0`、`readContext +64/+64`，计数保持 `0/0/0`），吞吐退回盘面 passes 2–8 中位 519.2 / 487.2 MiB/s（p95 180.7 / 197.8 µs）——`.12` 准入守卫与透传在实机正常；热块留存的内核淘汰收益需压力场景，本次未测（用户态混合热集回归已通过）。
- 结束时恢复 `.8`（`result.txt=0`，`PASS: BASELINE RESTORED`）；当前 `.8` Running/Manual、SYS `E511554C…9224`、`EnableTelemetry` 不存在、无残留进程/监听。
- 证据：`Audit-20261215/v12-hotretention/{run.log,counters.json,read-known.json,read-fresh.json,live-ready.json,live.done,result.txt}`、`Audit-20261215/{live-native.png,live-edge-result.json,live-native-result.json}`。

**00:05–00:09 `.11` Telemetry 握手复测（WebView2 补测）**。用户提权运行 `run-v11-telemetry-live.ps1`（`.8` 停止 → `.11` Telemetry 加载，oem16，桥接 `/rb/v12/status` = `available` / `12.0.0.11`），提权窗口等待 `live.done`；本会话以普通权限运行 `live-console-check.cjs ... native` 后写入 `live.done`，脚本随即恢复 `.8`（`result.txt=0`，`PASS: BASELINE RESTORED`）。当前 `.8` Running/Manual、SYS `E511554C…9224`、`EnableTelemetry` 不存在、无 5199/9382 监听。
- 本次 512 KiB 夹具直接读**被准入门拒绝**：`before → after` 增量 `openOptions +547`、`openSections +1`、`openAdmitted 0`、`readFlags +238`、`readContext +64`，计数保持 `0/0/0`，吞吐退回盘面 364–582 MiB/s——重启后该夹具已有 section（`openSections: 1`），`.11` 按设计拒绝准入并透传，准入守卫在实机生效。
- Edge 实页复核通过（0 计数状态，驱动 12.0.0.11，遥测在线）。
- **真实 WebView2 桌面宿主实页通过**（`Audit-20261215/live-native.png`）：显示「V12 状态 / 驱动 12.0.0.11 / V12 遥测在线 / L1 命中率 —（尚无已准入的读请求）/ 已准入 0 / 命中 0 / 命中字节 0 / 缓存占用 0 / 缓存预算 2,048 MiB / 块 4,096 B / 读缓存 启用 / 回写 停用 / L2 停用 / 准入诊断」，零页面错误；`.11` 有命中时的真实数值（112 命中 / 7,340,032 B）已在 00:53 的 Edge 实页验证，两端的 `available` 真实遥测显示均已覆盖。
- 证据：`Audit-20261215/v11-telemetry-live/{run.log,counters.json,read-run.json,live-ready.json,live.done,result.txt}`、`Audit-20261215/{live-native.png,live-native-result.json,live-edge-result.json,live-console.json,live-native-run.log}`。

## §0.1 2026-12-16 工作树

**00:53 `.11` 真实 Telemetry 实机验证（用户提权运行 `run-v11-telemetry.ps1`，结果 1）**。`.8` 卸载后置 `EnableTelemetry=1`，用 `RB-diag-v12.ps1 -Profile Telemetry` 部署并加载 `.11`（oem16.inf，SYS `D80A0049…661B`），C: 实例挂载成功。真实 Rust 桥 `/rb/v12/status` 返回 `state=available`、`driverVersion=12.0.0.11`、`cacheBudgetMb=2048`、`blockBytes=4096`、读开/回写关/L2 关。对 512 KiB 已知夹具（SHA `4d108e6a…`）跑 2 轮 64 KiB QD1 直接无缓冲读（各 8 遍，摘要全对）：
- 计数：before `0/0/0`（eligible/hits/hitBytes）→ run1 后 `64/56/3,670,016`（准入 `openAdmitted=1`，`openOptions 1075→1512`、`readFlags 37→190`，`openSections/readRange/readContext/readStream/readBuffer` 均 0）；Step 5 实时累计 `128/112/7,340,032`（run2 增量同为 64/56/3,670,016）。`afterRun2` 立即查询仍是 run1 值，因桥接 250 ms 快照缓存，需等 >250 ms 再读。吞吐 passes 2–8 中位：run1 **7385.5 MiB/s**（p95 13.0 µs）、run2 **6105.0 MiB/s**（p95 15.3 µs），逐遍 3494–8278。
- `cacheBytes=0` 已定位为预期行为而非计数缺陷：V12 流缓存随文件句柄生命周期存在，句柄关闭时 `RbFltStreamCtxCleanup` → `rb_stream_destroy`（`rb_flt_ctx.c:84`）释放块，基准进程退出后 `total_bytes` 归零。`.11` SYS 反汇编确认 `GET_STATS` 正确写入 `CacheBytes = st.cur_bytes`，`rb_engine_get_stats` 正确搬运 `total_bytes(+0x90) → stats.cur_bytes(+0x328) → out+0x70`。
- 真实 Edge 控制台（无模拟）显示「V12 状态 / 驱动 12.0.0.11 / 遥测在线 / L1 命中率 87.5% / 已准入 128 / 命中 112 / 命中字节 7,340,032 / 缓存占用 0 / 准入诊断 已准入 2、读取方式不符 674」，零页面错误，仅加载 index+jsx-runtime+CSS。截图 `Audit-20261215/live-edge.png`。
- 真实 WebView2 未完成：`live-console-check.cjs` 在提权进程内拉起 `RAMBlockCacheHost.exe` 后 CDP 9382 在 10 s 内未就绪且未创建 WebView2 profile 目录，疑为 WebView2 无法在提权宿主进程内初始化并走错误弹窗分支（测试编排问题，非应用缺陷；宿主正常以普通权限运行）。改用「提权脚本保持 `.11`+桥接运行并等待 `live.done`，普通权限会话跑原生宿主」握手方案补测。
- 脚本 `finally` 已恢复 `.8`（`PASS: BASELINE RESTORED (.8 Running, candidate oem removed, profile Baseline)`）。随后 23:53:55 虚拟机重启，当前 `.8` SYS `E511554C…9224`、服务 Stopped/Manual、`EnableTelemetry` 不存在、无 5199/9382 监听。
- 证据：`Audit-20261215/v11-telemetry/{counters.json,read-run1.json,read-run2.json,run.log,result.txt}`、`Audit-20261215/live-edge.png`、`Audit-20261215/live-console-check.cjs`。

**00:18 实机对照完成（用户提权运行 `run-rev11.ps1`）**。`.8` 已加载到 C:（`fltmc instances` 显示 `RAMBlockCacheFlt Instance` 挂在 C:，`PASS: .8 loaded on C:`）。`rev11-compare.ps1 -Run` 退出码 0、`v12-known-hit-launch.txt` = PASS；顺序为 candidate `.11` 先、baseline `.8` 后：
- 功能一致：`.11` 的 `candidate-known-hit-repeat` 与 `.8` 的 `baseline-known-hit` / `baseline-known-hit-repeat` 均为 **1 admitted、56/64 L1 命中、3,670,016 命中字节**；`admission` 夹具两版均 0 admitted、`read_context=1024`；`.11` 新增 `open_data_section: 1` 归因（`.8` 无此计数）。`candidate-known-hit` 首开 0 命中（先测冷态），与上轮 `.10` 反序结果一致。
- 4 轮重复（00:14 / 00:20 / 00:21 / 00:21，每轮 candidate `.11` 先、baseline `.8` 后；4 轮 × 6 份报告齐全，每轮结尾 `Exact baseline image restored and verified`）：功能逐轮一致——两版 known-hit / repeat 均 **1 admitted、56/64 命中**，admission 均 0 admitted、`read_context=1024`，`.11` 每轮读到 `open_data_section: 1`；仅第 1 轮 candidate 首开为冷态 0 命中，后 3 轮首开即 56/64。
- 时序汇总（passes 2–8，每臂 28 个样本）：known-hit-repeat **`.11` 合并中位 6865.8 MiB/s**（p95 13.8 µs，轮中位 4266/6337/7299/7184，范围 3785–8446）vs **`.8` 6410.6 MiB/s**（p95 14.1 µs，轮中位 6281/6361/6188/7474，范围 3394–8418）；known-hit `.11` 5989.1 vs `.8` 5941.6 MiB/s；admission `.11` 74.5 vs `.8` 83.8 MiB/s。两版逐遍波动均约 ±25–30%，第 1 轮 `.11` 偏低属首轮冷启动偏差；4 轮合计**无回退**、中位略高但差异在波动范围内。汇总 `Audit-20261215/v12-rev11-4run-summary.json`。
- 结束时 `.8` 原镜像已恢复并验证（`Exact baseline image restored and verified`），驱动当前 **Running / Manual**，C: 挂载 Baseline profile 实例。
- 真实链路复核（无任何模拟）：真实桥接 `/rb/v12/status` 返回 `{"state":"unavailable","reason":"port_not_found","code":"0x80070002"}`；Edge 与真实 WebView2 宿主打开控制台均显示「V12 状态 / V12 驱动正在运行，遥测端口未启用。驱动 运行中 实时遥测 不可用」，零页面错误，仅加载 `index` + `jsx-runtime` + CSS（无 V11 分块）。截图 `Audit-20261215/real-edge-v12.png`，脚本 `verify-real-console.cjs`。
- 证据：`v12-known-hit-results/run-20261216-001427-284/`（6 份 JSON + `run.log`）、`Audit-20261215/v12-rev11-compare-summary.json`。

## §0.2 2026-12-15 工作树

**23:56 当前状态**。用户于 23:12:25 重启虚拟机（晚于 `primo-uninstall.log`），`FancyCcV` / `rxfcv.sys` 均已不在驱动列表，PrimoCache 卸载完成。`rev11-baseline.ps1` 只读预检输出 `Initial checks passed`；`RAMBlockCacheFlt` 为 Stopped/Manual，系统 SYS 仍为 `.8` 哈希 `E511554C…9224`。**提权未执行**：当前会话为普通权限，`Start-Process -Verb RunAs` 启动 pwsh 被环境安全策略拒绝，未调用 `fltmc load`，未改任何系统状态。待用户在本机提权执行 `rev11-baseline.ps1 -Run`（加载 .8 并确认 C: 实例），随后先预检再执行 `rev11-compare.ps1 -Run` 做 .11 → .8 反序对照。证据目录 `%LOCALAPPDATA%/RAMBlockCache-Toolchain/DeepAudit/Benefit-Window-20261214-000009/`。

**新迭代 111–112（已构建、已回归，未提交）**。V11 控制台去掉 `React.lazy + Suspense` 路由与浮层：`legacy-pages.ts` 改为模块级缓存 + 可重试装载，`router.tsx` 用状态式 `LegacyRoute`，`lazy-overlay.tsx` 装载 `CommandPalette` / `ConfirmDialog` / `ToastHost`，导航项悬停/聚焦预取，首屏就绪后空闲预热其余页面分块。根因是 React 在 Suspense fallback 提交后最多节流 300 ms 才揭示内容。headless Edge + 本机 Rust 桥 + 模拟 V11 RPC 对照：V11 状态页首屏就绪中位 469 → 185 ms（7 轮 180–248，−60.5%）；首次进入各页 350–380 → 46–115 ms（空闲预热后 37–109 ms）；命令面板首次打开 345 → 46–53 ms。深链 `#/benefit`、非法 hash 回退、分块失败错误页与重访恢复、面板 Esc、V12 模式不加载任何 V11 分块均通过。Web 42 文件 310 项通过，`tsc --noEmit`、桥接类型检查、生产构建、`check_repo`、`check_layout`、`check_docs_numbering`、`check_stats_contract`、`check_v12_minifilter_contract` 通过；生产扫描 0 高、新改文件 0 命中。真实 WebView2 桌面宿主（可见窗口、每轮新 profile、3 轮）：状态页就绪 166/162/182 ms（中位 166 ms），首次切到加速页 39.4 ms，命令面板首开 57 ms，零页面错误、窗口保持可见；六条 V11 路由在真实宿主逐页点通（`native-routes.json`），截图 `native-status-0.png` / `native-palette-0.png` / `native-settings.png`，原始数据 `native-boot.json`。收益页首条读数可见时间 405–460 → 166–203 ms；曲线仍在约 500 ms 出现（受第二次采样 250 ms 间隔支配），完整 1 秒窗约 1.52 s。证据 `Audit-20261215/{suspense-fix.json,probe-benefit.cjs,verify-routes.cjs,probe-nav.cjs,probe-overlay.cjs,web-tests-final.log}`。

**12-14 宽域扫描补记（此前未写入交接）**。`wide-hits.json`：476 文件 34 类，19 高 / 173 中 / 103 低。分流结论：19 条 HIGH 全部位于 `tests/core`、`tests/support` 等测试代码（malloc 返回值未判空），生产代码 0 条 HIGH；C04 12 条逐条核对 `rbctl.c` / `rbfeat.c` / `rbmsg.c` / `ctl_conn.c` 均为 `return` / `break` 误报；R02 4 条位于 `main.rs` 测试模块；C05 生产代码 0 条；T03 fetch 均有调用方 try/catch 或错误态；T06/T07 为 bigint 除法与有意 `== null`。未修改扫描器，未为测试代码补判空。扫描覆盖不等于全语言或内核验证。

**Git 对照**。`git fetch origin` 后 `HEAD` 与 `origin/main` 同为 `7df2cdc`（0/0），远程无更新；本地工作树领先于 GitHub：120 个已修改文件 + 53 个未跟踪文件（V12 桥接/宿主/Web/测试等）。未提交、未推送（R1）。

## §0.3 2026-12-14 工作树（历史）

**20:39 复核**。统计契约检查第一次找不到改签名的 Rust 解码入口，已恢复单参数入口并在函数开头取单调时间。未修改检查规则。Rust 15 项、release 重建、check_repo、check_stats_contract、check_build_manifest、check_v12_minifilter_contract、check_blocksize_contract 和 git diff --check 均通过。证据 `fit-*.log`。5199、9381–9383 无监听。扫描 `sweep-fit.json` 为高 0、中 40、低 61。相对 19:56 新增两条监听器提示，scroll 在 useNativeGlassSync 清理函数按相同捕获参数移除，visibilitychange 在最后一个动画取消时移除。另两条数值解析提示对应 motion.test.ts 的 initialProps，无字符串转数值。原有提示仍待逐项核查。用户的卸载后重启确认仍待回复。

**20:38 当前状态**。PrimoCache 已卸载，卸载器要求重启。未收到本次重启确认，启动时间仍为 19:11:33，.8 Manual/Stopped，.11 和 .12 均未安装或加载。先等用户同意重启，核对系统启动时间和驱动状态后，按下方 19:25 的步骤恢复 .8、对照 .11 和 .8。不要用 .12 替换 .11。未提交、未推送。

纠正早前桌面数据。旧的 WebView2 进程隐藏窗口，之前报告的 4241.15 → 3232.45 ms 作废。可见 WebView2 和无头 Edge 各按旧新新旧复跑两轮，模拟 V11 数据。首个约一秒区间出图耗时分别下降 22.86% 和 21.79%。提前采样后首次出图分别为 472 和 505 ms。原生宿主已适配 1024×720，6 个导航及恢复场景通过。短时采样按桥接单调时钟换算，旧版仍可降级。修复设置草稿丢失、深色桌面下浅色面板文字对比度、曲线时间轴和无效区间。Web 301 项、Rust 15 项通过。8 MiB 用户态混合热集留存 5/16 → 16/16，冷集 34/86 → 22/86。真实应用和驱动加速待测。证据及限制见[热块与图表报告](design/v12-retention-and-charts.md)和迭代记录 105–110。

**19:56 当前状态**。尚无卸载后的重启授权。实际启动时间仍为 19:11:33，.8 Manual/Stopped，PrimoCache 卸载完成。未重启、未加载驱动、未改变启动配置。下方重启、.8 启动及 .8/.11 临时实机对照顺序有效。.12 为额外候选，保留 .11 对照。确认重启后核实启动时间晚于 primo-uninstall.log、FancyCcV 和 rxfcv.sys 均不再注册，再执行下列预检。待验证普通应用双倍提速、真实命中、物理读盘、跨启动公平对照、稳定性和剩余扫描提示。未提交或推送。

新源码 12.0.0.12 修复单调时钟未推进及并发回收下溢。现有实验室证书签名，包在 `%LOCALAPPDATA%/RAMBlockCache-Toolchain/Lab-V12-HotRetention-12.0.0.12`，SYS SHA256 `1B4F05DC083F496966066AD733D90CFAD7A4735B6D792B0AA713A4CCB3A61DA5`，StageOnly 通过。5 个核心程序各跑 Release 和 ASan，10/10 通过。保留旧版实测夹具，另有 8 MiB 用户态冷热淘汰对比。详见[热块与图表报告](design/v12-retention-and-charts.md)。

收益页趋势图与分片热力改用 SVG 和 CSS，移除 ECharts 依赖。Edge 模拟整页到图表两帧中位 1891.75→1537.60 ms，桌面结果已由上方复测替代。修复失联状态、百分比边界、读测校验、Gate10 与 P5 假通过。Web 292、Rust 14、Python 23 通过，Gate1、Gate10、Gate16、V12 契约、依赖锁检查和 diff 检查通过。证据 `rev12-final.log`、`chart-tests.log`、`chart-build.log`。30 类启发式检查 0 高、38 中、59 低，未覆盖所有语言。对照进程已退出。

已准备 `$audit/rev11-baseline.ps1` 供重启后检查和启动 .8。先无参数预检，通过后提权带 -Run 加载并验证 C:，不自动执行。已验证重启前对签名、配置及激活记录检查通过并阻止加载。之后再运行 rev11-compare.ps1。

**19:25 当前状态**。用户同意卸载本轮的 PrimoCache 4.4.1、重启前再确认、之后对测 .8 和 .11。19:23:50 提权复查 ls -c 为空，验证 CLI 签名、哈希和本机登记卸载器哈希后运行 /NORESTART。卸载返回 0，日志 Removed all? Yes，Need to restart Windows? Yes。安装目录、卸载登记、FancyCcV 服务已消失。RAMBlockCacheFlt 仍为 Manual/Stopped，系统 .8 SYS 为 `E511554CFA2396224253F63D7692BFF47C0E4FFB1227BB6FA1D3E6079F4D9224`。**必须先等用户确认重启。** 禁止双层运行。先前 19:11:33 的启动发生在卸载之前。

证据目录 `$audit = "$env:LOCALAPPDATA/RAMBlockCache-Toolchain/DeepAudit/Benefit-Window-20261214-000009"`。重启后第一条命令 `Get-CimInstance Win32_SystemDriver -Filter "Name='FancyCcV' OR Name='RAMBlockCacheFlt' OR PathName LIKE '%rxfcv.sys%'" | Format-Table Name,State,StartMode`。核对启动时间、系统 .8 哈希、签名和配置后，UAC 启动现有 .8 并检查 C: 挂载。保留 ProgramData 下原 .8 激活记录。先运行 `& "$audit/rev11-compare.ps1"` 预检，之后提权加 -Run 对比 .11→.8，复测历史样本和新样本，检查恢复 .8 原运行配置。脚本已验证重启前拒绝执行，预检尚未通过。日志为 primo-removal.log、primo-uninstall.log。无自动重启或自动加载任务。

**12.0.0.11** 已在本地构建、测试签名、验证 CAT 成员及 StageOnly，未安装或加载。包在 `%LOCALAPPDATA%/RAMBlockCache-Toolchain/Lab-V12-ReadAdmission-12.0.0.11`，签名 SYS SHA256 `D80A00494E32C67380CBAF9DBFCEBEA0FB4EC699A69561D70348F568344C661B`。保留 ReadAcquire 优化，修复 GET_CONFIG 误报共享核心版本，INF 与源码一致。V12 Rust 桥接可选读取准入计数，UI 兼容旧版。Rust 14 项、Web 285 项和清单 3 项通过，minifilter、bridge-daemon、web 构建通过，check_repo、Gate16、V12 契约、git diff --check 通过。真实桥接返回 inactive，Edge 1280/390 与桌面 WebView2 1044 仅模拟验证新旧数据。尚无 .11 实测性能。见 v11-revision-build.log 和 rev11-*.log。

**00:51 最新状态**。用户授权的重启已于 00:40:51 完成。PrimoCache 4.4.1 的 FancyCcV 正运行，两个临时只读任务均已按 GUID 删除，最终 ls -c 为空。.8 仍为 Manual、Stopped。用户询问更高版本，未同意卸载或再重启。最高签名包 .10 三哈希和双签名通过，更新 ReadAcquire 构建仍未签名。详细数据在 [竞品对照](design/primocache-read-comparison.md)。保持单层运行。已复验 Gate1、报告、打包、读测 20 项测试。Gate1 同集 313 文件读取 1039→313 次，4 对中位 733.45→407.80 ms。扫描 30 类，0 高、40 中、56 低。

**00:38 竞品阶段优先**。用户确认宿主已有当前 .8 快照并授权切换。签名 .8 已用 fltmc unload 停止，保持 Manual。PrimoCache 4.4.1 已安装（安装日志 Installation process succeeded，Need to restart Windows? Yes），Boot 驱动 FancyCcV / rxfcv.sys 签名 Valid，SHA-256 `EDC57F50459E747D52C4E48BE52E5005952E5633283F79FCD594E3D1B2916C2D`，重启前 Stopped。试用 30 天，无需激活。重启需用户确认。重启后先查 Win32_SystemDriver 的 FancyCcV 和 RAMBlockCacheFlt 状态，保持 .8 停止，禁止双层运行。核对缓存配置与内存预算，仅读缓存，不启用延迟写和 L2。安装、前后读测证据在下方同一审计目录 `primo-{switch,install}.log` 和 `preinstall-{v12-8,windows}.json`。夹具 `%LOCALAPPDATA%/RAMBlockCache-Toolchain/V12-read-smoke/telemetry-20261211-213743.bin`，SHA 从 .bin.sha256 取，run --mode direct --passes 8 --block-kib 64 --queue-depth 1。两组均 8/8 摘要一致，.8 遥测关闭，Windows 有明显抖动，暂不推断性能胜负。

本轮 Rust `41e174f0de6ab47265e99c3b305901ddc414f3bda75d58750d6b0d77b808f303` 13 项、Web 276 项及构建通过。进程排除改用 Features 注册表和刷新，废弃误接卷区间排除；V11 特性写串行并验证完整状态，前端支持原生 Flags，L2 只刷新一次，诊断失联重置游标并拒绝迟到回复、文件变化重取尾部。Edge 与桌面端用 V11 模拟交互及实际 Rust 日志接口验证，真实 .8 联调另过，无 V11 实际写入。证据 `feature-{rust-tests,web-tests,web-build,ui}.log`、`archive-recheck.log`、`feature-production.json`。修复 2 个文件不可读仍通过的门禁和直写刷新失败假绿，3+1 项注入通过。扫描 `sweep-features.json` 30 类 0 高/44 中/56 低。C04 12 条逐项核对为 switch 正常返回或共用 break，P02 仍待核查 Gate1 时间戳、关机报告及打包跳过。

12-14 00:25 最新结果，证据目录为 `%LOCALAPPDATA%/RAMBlockCache-Toolchain/DeepAudit/Benefit-Window-20261214-000009/`。下面旧哈希仅对应当时试验。系统签名 .8 仍为手动、运行中，未调启动策略。用户态产物均只在本地构建目录。未更改系统安装。

- 新版预读 `e244f0a7d286d72734dd466fa6b987cce8b5f6fb9481a5b1472929ba9fdfdab9` 在管道 EOF 处理最后一条无 LF 的请求。完整、截断、超限末行之前全部漏回执，现均能应答。活管道回执后删除并重建同名文件成功。新测试 15 通过、3 项大文件/特殊文件跳过，前版开启三个开关已测。见 `worker-eof-{before,after}.log`。
- 宿主 `5d982512876a72a96df87b0978f3db0265903b995b03a5eb2beaa92d549540eb` 及新版 HTML 对首个模块下载错误提前进入单次重试，Edge 提供手动重载。原始入口 HTML 配本地 404 夹具到握手 16.261→1.409 秒，完全无脚本仍保留超时。进程故障 2 项、导航 6 项、Edge 打包入口 404 再加载、真实桥及 .8 联调全部通过。见 `module-before.log`、`host-entry-navigation.log`、`process-final.log`、`entry-edge.cjs`、`host-entry-production.json`。
- Rust 桥 `d465ffbb23711b214f415a3278aad3ef4024ddd652a0c016f33a57204c35ded0` 独立日志模块按长度快照读取末尾至多 64 KiB。8 MiB 本地样本交替 14 对，HTTP 完整响应中位 4896.7→1447.35 µs，最慢 31000.8→26086.9 µs，12/14 更快，响应哈希相同。进程读取字节 8388608→65536，非物理盘指标。含中文、空格、% 的名称 404→200。目录失败可重试，收起取消请求，旧统计缺失预算/压力时显示未提供。Edge 与桌面用可控 V11 握手和真实 Rust 文件接口验证。Rust 10/10、Web 272/272、构建通过。见 `log-ab.py`、`log-ab.json`、`archive-ui.log`、`log-rust-tests.log`、`web-entry-{tests,build}.log`。
- `sweep-archive.json` 30 类启发式扫描 0 高、47 中、56 低，仍需逐项分流及补充 Rust/C++ 核查。Gate16、Gate27（跳过旧宿主产物）、V11 链接后栈检查通过。严格发布仍缺 dist/RAMBlockCache.sys。未完成通用两倍、竞品实测或零缺陷验收。

桌面宿主对 WebView2 主渲染进程退出重新导航，对浏览器进程退出重建控制器，按代丢弃旧消息。旧宿主两类故障 7 秒内均未恢复，修复版 `708c93b339cee544a7fba906ea29a11d3d0cc0dd92bf730aecb6b91cf4cd6296` 首次均自动重新握手，二次故障停止自动尝试，托盘手动重连通过。另 5 项导航回归通过。生产 Rust 桥与系统 .8 联调显示遥测未启用，无旧桥回退，Brotli 页面和 3 个窗口按钮正常。证据 `process-after.log`、`host-navigation.log`、`host-production.json`。

12-14 虚拟机在 12-13 23:52 重启后手动启动的 .8 已停止。用户确认后重新核验系统签名、哈希及启动配置，加载原签名 .8，Filter Manager 证实 C: 挂载。所有本轮证据位于本机 `DeepAudit/Benefit-Window-20261214-000009/`。驱动记录 `start-signed8.log`。

V12 流状态纯读改为 ReadAcquire。WDK 13 个编译单元通过，未签名 SYS SHA-256 `a742fdb53d7e094c0a7a230dc7e90328826509eaf0204c520844f5bb9ca0d999`。反汇编表明 Eligible、StreamActive、PostRead、FillWorker 各消除一次锁定 State 比较交换，PreRead 仍有四个静态准入调用点，撤销保留 CAS 和世代更新。契约及 10 项变异检查通过，未部署。证据 `state-{disassembly.json,verification.log,build.log}`。

收益页趋势改为区间命中字节占比，保留顶部累计值。空闲样本断线、计数器回退不生成假吞吐、过期两分钟的样本淘汰。纯写入样本不替换读热力。折叠时释放两张吞吐图，共用时间轴。V11 统计响应补全旧包缺失的数组和计数，约束分片长度，分片累计单位修为字节。Edge 和 WebView2 使用可控 V11 RPC，纯写入且面板折叠时不再下载解压后 592,658 B 的 ECharts 图表模块，展开后显示写入图，混合读写展开显示两张吞吐图，停流后从旧约 1 MB/s 正确归零。40 文件 270 项测试、Web 生产构建及统计门禁通过。证据 `benefit-run.cjs`、`{baseline,receipt}-{edge,native}.json`、`web-{tests,build}.log`。

原生 `rbprewarm --worker` 通过父进程输入输出管道处理有界本地文件计划。每次仅一个请求，单次预算上限 64 MiB。真实 NTFS 和管道回归 16/16。原生 EXE SHA-256 `9728ab7279ad8e4c92a33f51504299f3b8c5fc22aee96164a59ac6fea6205683`。同一常驻进程共用一次 27.03 ms 启动，36 份独立直写 ZIP，三臂全排列，每组从提交到提取和回执结束，所有输出摘要一致。直接 tar / 一次性并行启动器 / 常驻预读的中位数为文档 44.33 / 49.86 / 33.56 ms、源码 46.87 / 55.49 / 39.17 ms，常驻逐对 12/12 更快。已有 Edge 进程中打开由归档 341 转成的 192 KiB 本地 HTML，八组独立文件直接 / 常驻为 77.11 / 74.06 ms，4/8 更快，正文哈希相同。此组未采 ETW，常驻启动耗时独立报告，默认直接启动。证据 `worker-tests.log`、`native-work-000814/native-tar.json`、`edge-file.json`。

12-13 已用签名 .8 在同一 Windows 来宾上完成常驻并行预读的 WPR FileIO/DiskIO 对照。每个归档两对独立首次打开样本，八轮 tar 提取输出 SHA-256 一致。完整耗时包含 worker，文档 ZIP 中位数 50.369→37.538 ms（−25.5%），官方 WebView2 SDK ZIP 225.597→212.561 ms（−5.8%）。同归档每轮来宾读量分别恒为 2,162,688 B / 9,830,400 B，读盘请求 20→4 / 82→12。并行臂全部归档读在 tar 首个逻辑 FileIoRead 前完成，磁盘事件处于 tar 进程生命周期内。四对皆缩短，ETL 丢事件和缓冲均为零。记录完成后 WPR 停止，签名 .8 在 C: 挂载，手动启动，遥测和维护关闭。仅验证常驻 Win32 预读已知输入的两种工作负载，当前保持应用默认直接启动。证据本机 `DeepAudit/V12-Overlap-ETW-20261213-194518/trace-run-20261213-195142-2c3be5012146/{trace-overlap.etl,trace-io-summary.json,trace-result.json,trace-baseline-before.json,trace-baseline-after.json}`。

12-13 V12 在 NULL 或缓冲文件对象关闭时跳过流上下文查询。准入 owner 始终为无缓冲对象，关闭时原有 owner 校验、旁路、删除上下文及释放引用继续执行。定向契约检查 13 个源文件和六项变异拒绝均通过。WDK 构建 13 个编译单元通过，未签名 SYS SHA-256 `b8ecb1bdff295fb73311a19fd5ed1ba0f69f43fba00a093d6a084fe3c543c8b3`，未部署。Gate8/12/23 已改为读取当前 `v11-rpc.ts` 和 Rust 布局常量，五项回退变异全部拒绝。完整门禁执行到严格发布栈检查，因 `dist/RAMBlockCache.sys` 缺失终止；V11 的本地链接后栈预算单独通过。全仓启发式审查通过。证据 `DeepAudit/V12-Overlap-ETW-20261213-194518/{all-gates.log,minifilter-cleanup-build.log,stack-post-link.log}`。

12-13 源码安装准备改为同一次构建生成 Rust 桥、WebView2 宿主和 Web 首页，验证首页后再停旧进程。构建选取同时具备官方头文件和 x64 加载器的 SDK，动态加载器随暂存宿主分发；随后静态重建验证清理旧生成 DLL。仅动态 SDK 实跑的暂存宿主和 Rust 桥在真实 WebView2 打开生产首页，校验 .8 状态、Brotli 和三个窗口按钮。离线包从当前源码重建 Web，依赖有效签名的 V11 发布 SYS，目前无法生成完整包。CI 修复导致 YAML 无法解析的门禁标题，并增加独立 Windows job 构建和测试实际发布的桥接、宿主及预读工具；本地 YAML/PowerShell 解析和对应工具验证通过，GitHub job 待推送后执行。证据 `DeepAudit/V12-Overlap-ETW-20261213-194518/{source-stage-build.log,source-stage-webview.json,host-static-build.log,ci-local-rust-tests.log,ci-local-native-prefetch-tests.log}`。

12-13 签名 .8 固定运行时完成用户态预读并行筛选。常驻 Python 控制器的同一后台线程在基线空操作，候选与 Windows tar 同一时刻启动只读 PrefetchVirtualMemory，不进入串行启动路径。两类归档六组平衡配对首次打开，完整耗时中位数 40.74→32.89 ms，六组均更快，配对差中位 −6.93 ms。12 份无缓冲写入的新夹具共 20,447,232 B，输出摘要匹配；worker 在 tar 结束前完成，前置打开时序与物理读量没有 ETW 归因。一个归档为文档夹具，另一个为固定 Git 源码归档。证据本机 `DeepAudit/V12-Idle-Poll-20261213-192421/{overlap-screen.py,overlap-result.json}`。

原生 `rbprewarm` 新增显式 `--overlap --run ...`，启动前校验范围，随后复用同一只读预读逻辑及子进程启动逻辑。报告记录 worker、应用以及两者均完成的时间。真实 Windows tar 有 24 份新直写夹具，全部提取摘要一致。直接 / 启动器不预读 / 启动器并行预读的完整中位数，真实源码 ZIP 为 47.23 / 64.32 / 58.13 ms，文档夹具为 42.84 / 59.25 / 51.98 ms。并行预读比无预读启动器快 7/8 组，比直接 tar 快 0/8 组，默认应用继续直接启动。Windows 13 项回归通过，包含稀疏、压缩、64 MiB 映射边界及新模式失败回退和参数串流。EXE SHA-256 `9b47cfbce67d44f8bfe2aaffc842c2f9a999c63d254045d68a81c741089773e9`。证据 `DeepAudit/V12-Idle-Poll-20261213-192421/{native-overlap-comparison.json,rbprewarm-build.log,rbprewarm-tests-ntfs.log}`。

V12 控制台仅将确定为 `port_not_found` 的前台定时查询从 2 秒改为 5 秒，恢复可见时此状态立即复查。通过实际 Rust 端点和签名 .8，Edge 与 WebView2 在各自 6.2 秒的前台观察窗内均由 3 次定时请求降为 1 次。用 Win32 实际最小化和还原各窗口，隐藏 5.4 秒均为零，恢复可见后新版发出请求约 0.6 ms（Edge）和 1.0 ms（WebView2），手动刷新通过。新用例验证权限失败保持 2 秒。265 项 Web 回归和生产构建通过。前端观察启动请求时间，不包含 Rust 响应或绘制。证据 `DeepAudit/V12-Idle-Poll-20261213-192421/{v12-idle-poll-results.json,v12-idle-poll.cjs,web-tests.log,web-build.log}`。

12-13 19:15 用户授权反序测试 .10 → .8。每版同一次挂载先读历史夹具、再直写并读新夹具、最后重开历史夹具。历史夹具四组各 56/64 次 L1 命中，两版新夹具均因 section 门被旁路；.10 计数明确为数据 section。六组共 48 轮 SHA-256 匹配。四组历史夹具第 2–8 轮的吞吐中位数 .10 为 6,993 / 7,634 MiB/s，.8 为 8,039 / 4,897 MiB/s。固定顺序首轮中 .8 的零命中未复现，已证明两版均可为符合条件的无缓冲读供数。反序在卸载 .10 后仅移除其匹配 OEM，先注册并验签 .8、再设遥测配置和加载。PS 5.1/7 注入服务项消失和注册失败回归通过。已恢复原 .8 Running/Manual、C: 挂载、空遥测与维护配置、原 .5 恢复记录。实测日志见本机 `DeepAudit/V12-Reverse-20261213-191240/{v12-reverse-summary.json,v12-known-hit-results/run-20261213-191513-533/run.log}`。

V12 新源码通过 Filter Manager 的操作注册标志略过分页写回调；非分页缓存写、直写和 Fast I/O 写仍进入缓存失效路径。保留回调内既有分页旁路。V12 13 个编译单元和注册契约通过，unsigned V12 SYS SHA-256 `a7de1cfc7d1b3d7d8907253a1497131a44c1b36fe7faa86ecc0817e7536dbea0`，本轮反序使用既有签名包。新写注册的实机回调开销仍需采样。证据本机 `DeepAudit/V12-Reverse-20261213-191240/{minifilter-build.log,v12-contract.log}`。

V12 控制台首屏把 180 ms 渐入从整页移到标题区装饰光。Edge 与原生 WebView2 通过真实 Rust 桥读取 .8 Baseline，默认动效各三次，旧版第一帧控制台不透明度均为 0，新版均为 1。减弱动效下新旧第一帧均为 1，装饰动画停用。真实未启用遥测显示中性色状态。另用复现的命中计数作为可控遥测应答，按 WebView2 亮字极性复查近白面板，按计算颜色估算对比度 1.03:1→14.28:1。前台首帧指标取 rAF 中 CSS 状态，WebView2 帧调度不同不能据此声称整机快一秒。Web 264/264、生产构建通过。证据本机 `DeepAudit/V12-Reverse-20261213-191240/{v12-readable-ui.json,web-tests.log,web-build.log}`，另有在线遥测样本截图 `v12-telemetry-sample.png`。

12-13 V11 同步 SET_CONFIG 在现有 16 B 消息头的 Reserved 字段标记实际配置回执，保留 8,224 B 消息及 156 B 配置布局。Rust 校验 DeviceIoControl 返回的 172 B、类型、状态和标记，然后交给前端完整结构校验。异步几何请求及旧桥接仍单独回读。已拒绝的保存保留用户草稿。真实 Edge 和 WebView2 使用实际 Rust 静态服务及可控 V11 RPC，对旧 Rust 空应答、历史 Node base64 和新版完整回执分别验证，保存后回读次数分别为 1、1、0。Web 264/264、Rust 7/7、生产构建及 Gate10/18/25 通过。证据位于本机 `DeepAudit/Config-Receipt-20261213-185556/{settings-wire-comparison.json,full-web.log,rust-build-test.log,config-contracts.log}`。

V11 修复同步配置拒绝后的几何重建门控泄漏。已获门控且未入队的失败释放本次门控；入队失败先恢复配置副本并写回，再开放后续操作。Windows C 宿主对实际 `RbMsgSetConfig` 源函数覆盖同步配置、普通写拒绝、重建前写拒绝后重试、入队拒绝回退及异步回执 5/5。WDK Release 构建和栈帧门禁通过，unsigned V11 SYS SHA-256 `47e3381e38a4deead1f6469c81eaaf69a9e93e9d536ac4ea715a637065da9d1a`，未部署。日志 `DeepAudit/Config-Receipt-20261213-185556/{config-driver-cases.log,v11-driver-build.log}`。

签名 .8 运行时，使用固定 Git `7df2cdc` 多文件源码 ZIP 做 Windows tar 首次打开和热重开的六组平衡对照。18 份独立直写夹具共 14,155,776 B，36 次单成员流式提取的 stdout SHA-256 一致。直接 / 启动器无预读 / 启动器同步预读的首开完整中位数 35.10 / 51.19 / 51.59 ms，热重开为 25.69 / 41.21 / 41.80 ms。首开时 tar 子进程无预读和同步预读为 34.13 / 26.99 ms，预读计入完整耗时后六组均慢于直接 tar。保持默认直接执行。证据 `DeepAudit/Config-Receipt-20261213-185556/tar_holdout_7df2cdc/tar-comparison.json`，未采 ETW。

复核历史阳性夹具 `V12-read-smoke/telemetry-20261211-213743.bin`，64 KiB、QD1、八轮曾在签名 .4 和 .5 获得 56/64 命中。V12 A/B 新增 `-KnownHitFixture` 与 `-KnownHitSha256`，在每版新夹具之前用直读校验并保留准入计数，避免预检缓冲读取历史夹具。19:05 用户授权后短时测试 .8 和 .10。历史夹具在 .8 被 section 门拒绝，.10 准入 1 次、64 个请求中命中 56 次，共 3,670,016 B；第 2–8 轮读取吞吐中位数为 595.88 / 7,704.16 MiB/s，逐轮 p95 的中位数 132.4 / 10.4 µs。两个新夹具均为零命中，.10 仍归因为数据 section。四组共 32 轮 SHA-256 通过。本轮固定 .8 后 .10 顺序，不能判定开门差异来自版本还是当时 NTFS section 状态。测试结束已恢复 .8 Running/Manual、空遥测和维护配置、C: 挂载及原 .5 恢复记录。证据 `DeepAudit/Config-Receipt-20261213-185556/{v12-known-hit-summary.json,v12-known-hit-results/run-20261213-190544-814/run.log}`。

12-13 系统 18:34:43 重启后 .8 服务为 Stopped/Manual。已重验签名包，用户批准一次 UAC 后 18:48 启动已安装的 12.0.0.8。服务为 Running/Manual，系统 SYS SHA-256 `E511554CFA2396224253F63D7692BFF47C0E4FFB1227BB6FA1D3E6079F4D9224`，`fltmc instances -f RAMBlockCacheFlt` 确认 C: 实例在 370030。预检和启动日志见本机 `DeepAudit/Bridge-Workers-20261213-145558/{v12-8-stage-preflight.log,v12-8-start.log}`。

12-13 Rust 桥接复用 4 个空闲工作线程，忙时立即分派独立线程。旧版与候选各 6 次，每次串行 216 个实际回环请求，状态码、选定响应头和负载 SHA-256 全同。进程 CPU 周期中位数 191725480→107192197（−44.1%），ready / V12 status / Brotli 小资源的中位耗时 658→517 / 651→534 / 856→762 µs。ready 的 p95 19.00→16.74 ms，另两路 17.26→19.45 / 17.55→19.19 ms。空闲工作集增加 90 KiB，进程提交量增加 206 KiB。4 个请求停在未完请求头时 ready 仍返回 200，64 个连接在途时新连接收到 503，随后关停和同端口重启通过。两份 PID 精确隔离，使用相同 Web 构建和真实 Rust 路由。候选 release SHA-256 `7834E9D82B71B7E51F11C3F9C1017B9080D230B2E7F2531DCA3F4C13C87A0A62`。证据见本机 `DeepAudit/Bridge-Workers-20261213-145558/{bridge-comparison.json,candidate-build.log,rust-tests.log}`，Rust 测试 6/6。

签名 .8 恢复后，同一桥接对照再跑各 6 轮。CPU 周期中位 195838692→118018664（−39.7%），三路中位延迟 643→573 / 706→573 / 880→833 µs，p95 16.39→17.00 / 17.09→16.64 / 17.27→17.21 ms。连接上限、关停及同端口重启通过。真实 WebView2 启动新版 Rust 桥和生产 assets，验证 Brotli、三个窗体按钮和 .8 遥测关闭状态。512 KiB 已知夹具做了两轮 64 KiB、QD3 的无缓冲直读和一轮 Windows Robocopy `/J /NOOFFLOAD`，所有 SHA-256 一致。此处是 .8 兼容性及桥接开销复测，无 L1 命中采集。证据 `DeepAudit/Bridge-Workers-20261213-145558/{bridge-comparison-v12-live.json,native-brotli-v12-live.json,v12-8-direct-read.json,robocopy-v12-8-live.json}`。

12-13 设置页保存后，用一次 GET_CONFIG 回读同时比较请求值并发布给共享查询。保存前已发出的轮询结果失效。顶部三个预设仍以驱动值为表单基准，预设保留为可应用草稿。回读完全一致后，以实测值为新表单基准并保留提交后改动，覆盖把已提交的字段改回原值的情况。真实 Edge 和 WebView2 经过实际 Rust 静态服务，使用可控 RPC 应答。两端均复现旧版预设无法应用、保存后发两次 GET_CONFIG、表单仍显示待保存；新版预设可应用、仅发一次 GET_CONFIG 并确认保存。测试为旧版多余的第二次回读注入 400 ms 延迟，浏览器中的耗时仅用于故障对照。Rust 写入前的 GET_CONFIG 仍保留。最终 Vitest 40 文件/261 项通过，生产构建通过，见本机 `DeepAudit/Bridge-Workers-20261213-145558/{settings-wire-comparison.json,full-web-rebase-tests.log,web-rebase-build.log}`。

12-13 已完成 .8 / .10 的真实准入对照。新夹具以同一进程内无缓冲直写、立即用独占异步无缓冲句柄读取，读句柄复查 NTFS、长度和属性。两版各 8 轮、共 16 轮摘要一致，各有 1,024 次请求未取得流上下文。签名 .10 在 C: 以 Telemetry 实际运行（当次 oem16.inf），细分证据为数据 section 1、映像 0、指针缺失 0。系统已移除临时 .10 并验证原 .8 运行、Manual、原空遥测配置及 .5 恢复记录。证据本机 DeepAudit/v12-10-observe-launch-45731c951323/fixtures/run-20261213-144539-802/。.10 签名 SYS SHA-256 为 63DE3F8207DCAF98D78FA85096A3120199BDC75D238647EE26E4D92CAD0E7F25。WDK 构建、包验签及临时 A/B 通过；新增 Baseline 跳过缓冲读/快速读的分流只在构建及静态契约验证，性能仍需单独实测。

同一 VMware Windows 的原生句柄补充试验保留映射视图并关闭原文件与映射对象句柄。只读视图下，独占无缓冲读取打开成功；可写视图下返回共享冲突 32。两者解除映射后均验证原始内容 SHA-256。证据 DeepAudit/section-share-semantics.json。数据 section 存在本身无法判断可写性；当前 V12 保留准入限制。后续扩展必须证明可写映射排除及新映射撤销先于 L1 供数，同时覆盖现存脏页和分页写。

12-13 V11 控制台只在验证协议 v9 后轮询统计与卷列表。离线或不兼容时保留连接提示、预先打开的页面和草稿；已取消的旧响应无法恢复在线状态、更新查询或写入统计历史。刷新按钮先握手再触发当前会话数据。真实 Edge 和 WebView2 使用同一可控 HTTP 桥，在约 6.2 秒的协议不兼容窗口，轮询统计与卷的请求分别由 7 和 6 次降为 0，只保留一次周期版本探测。恢复兼容后两端均重新取得统计和卷列表，第二次不兼容后均停止轮询。生产构建通过，Vitest 40 文件/258 项通过。证据本机 DeepAudit/Legacy-Polling-20261213-143617/，包括 edge-before.json、native-before.json、edge-final.json、native-final.json、final-web-build.log 和 full-web-tests.log。

12-13 V12 移除无条件放行的 pre-create，保留完成打开后的准入和失效。Filter Manager 跳过原来直接放行的分页读。放行 `FSCTL_GET_COMPRESSION` 与 `FSCTL_QUERY_ALLOCATED_RANGES` 后同句柄继续具备读取缓存资格，其他 FSCTL 仍按原规则撤销。WDK 13 个编译单元及 V12 契约通过。VM 签名包 `Lab-V12-ReadDispatch-12.0.0.9`：SYS SHA-256 `581DE84888AD3FC5BDDF7F42EC9A37E123467924DD807A2998DEE08D99AEBAE6`，INF/CAT 签名与目录成员验证通过。12.0.0.8 实机对两种控制码均已验证返回与五轮 SHA-256；该轮仍为 Baseline，无 L1 命中证据。

V12 A/B 新增 `-AgainstCurrentCandidate` 和 `-CheckMetadataQueries`，临时比较使用独立保护记录，先验证当前 .8 对应的原激活事务，恢复 .8 后闭合临时记录并保留 .5 恢复入口。PS7 和 PS5.1 注入失败、重入、OEM 冲突、父记录冲突及超时回归通过，.8/.9 真实普通权限预检通过。用户授权后短时载入 .8 Telemetry，首个既有 `baseline-4k.bin` 的八轮摘要校验后因零 L1 命中中止，尚未加载 .9。流程已自动恢复签名 .8 与空遥测配置，仍保留原 .5 恢复记录；新比较恢复记录 `a2c10615222c42ecb220e33debca85e4` 闭合。证据 `V12-ReadStage-AB/run-20261213-140338-910/{run.log,baseline-4k.stderr}`。原基准未保留失败前准入统计，已修为保留并标记 JSON，比较入口拒绝收录失败样本，专项回归 8/8。下轮使用仅无缓冲写入的新夹具先记录准入和 L1。

12-13 短时重试用 `prepare_v12_readstage_fixture.py` 按同一 SHA-256 无缓冲直写新夹具。实测 .8 的八轮共 1024 次读取摘要一致，`open_sections=1`、`open_admitted=0`、`read_context=1024`、`read_hits=0`，因此在文件打开准入就被拒绝，.9 尚未进入实装步骤。 Windows 的数据 section 可由系统缓存建立，不能把这次计数当成已发现可写映射；现有驱动也没有细分数据、映像和无 section 指针三个原因。保护恢复已第二次确认 .8 签名哈希、Manual、遥测值不存在和原激活记录均正确，临时记录 `da22768cd0e24b76a65e0780c8b24676` 已关闭。证据 `V12-ReadStage-Fresh-20261213-140910/run-20261213-141048-974/{baseline-4k.stdout,run.log}`。PrimoCache 4.4.1 安装包再次验签有效，虚拟机尚未安装，现有恢复事务可恢复 .5，独立的当前 .8 VMware 检查点仍需宿主确认。

V11 修复 J19 与失败关闭后的旧索引复用。显式 REFRESH 直接执行配置和卷身份检查，数据探测与写入仍有 300 ms 节流。关闭排空失败时禁止重新启用原索引及持久化，在周期任务或下一次 REFRESH 清理并尝试重新打开。关闭期间的失效仍记录世代。WDK V11 构建、栈门禁、L2 契约和关机顺序检查通过，四项变异证明门禁能捕获上述缺陷的回退。最新未签名 V11 SYS SHA-256 `9be20beee0712e87f80e43d0e6abed90923c51dc5256f87a0de9d02fde72693d`。证据 `DeepAudit/v11-l2-deferred-reopen-{build,contract}.log`。V11 尚需独立 VM 加载与真实排空调度验证。

12-13 新增 `build/build.ps1 -Target app-prewarm`，产出 `src/tools/rbprewarm/build/rbprewarm.exe`，最终 SHA-256 为 `1d30f95cd31526d1d8e59c1361f1935d85bf581b47632402088cdfcf67a0ba51`。Windows 映射和范围执行从 CLI 拆入 `prefetch.cpp`，稀疏文件仅读取已分配范围与计划的交集，NTFS 压缩文件缓存读计划范围。JSON 增加 `buffered_bytes`，与 `requested_bytes` 共用预算。普通文件继续批量预读。Python 同语义。稀疏夹具准备冻结前以 `FSCTL_SET_ZERO_DATA` 明确形成空洞，避免 CRT 扩大逻辑文件后的实体零块混入基线。真实 NTFS 稀疏、压缩和普通 64 MiB 映射边界回归通过，原生兼容 10/10、Python 11/11、Gate16 PASS。证据见本机 `DeepAudit/native-prewarm-build.log`、`native-prewarm-final-tests.log` 和 `python-prewarm-final-tests.log`。

12-13 最终原生和 Python 预读共用同一 Git 范围，四组平衡，共两条查询 32 轮。两查询的直接 Git / Python 准确预读 / 原生准确预读中位数分别 104.17 / 279.51 / 138.33 ms，及 100.31 / 259.85 / 142.47 ms。原生相对 Python 八对耗时全部下降，直接 Git 的热样本完整耗时仍最低；这组试验固定驱动，未记录实际冷读。证据见 `DeepAudit/Git-Prefetch-Native-Final-20261213-133344/summary.json` 与 `Git-Prefetch-Native-Holdout-20261213-133344/summary.json`。

新增 `--first-open`，验证来源 pack 和 idx 后用无缓冲直写准备每轮独立对象库。实跑 16 份、全部输出摘要一致，直接 Git / 原生无预读 / 原生准确预读 / Python 准确预读外部中位数为 131.79 / 163.38 / 145.87 / 274.53 ms。原生准确预读在四组均比直接 Git 慢 7.55–40.85 ms。证据 `DeepAudit/Git-Prefetch-FirstOpen-20261213-133758/summary.json`。

用户同意 UAC 后用另一批 16 份独立样本完成 `--first-open --record-io`。WPR 的 FileIO 与 DiskIO 全程零丢事件和缓冲区，16 次 Git stdout 摘要一致。直接 Git 和原生无预读的每份来宾对象库读量都是 4,134,912 B，发生于 Git 运行期间。两种准确预读的每份来宾读量都是 4,663,296 B，发生于 Git 启动前。对应外部耗时中位数为 198.64 / 237.32 / 222.63 / 534.90 ms。原生准确预读相对 Python 明显缩短完整耗时，同时较直接 Git 四组均多 2.58–59.40 ms。实验固定已签名的 .8，WPR 已停止。原始 ETL 及可复现汇总见本机 `DeepAudit/git-wpr-launch-e29a8e1f5847/result/{first-open.etl,summary.json,guest-disk-summary.json}`。系统实际读取量按来宾卷统计，宿主机缓存状态无采样。

12-13 已再次核对 `RAMBlockCacheFlt` 在运行，系统 SYS 与下文签名 .8 哈希一致。桌面宿主旧版（SHA-256 开头 `9ae98ece`）在桥接返回 ready、首页返回 503 后只访问首页一次，未恢复。新宿主（`8ab49f3c…c2536`）等待可信顶层页面的 React 就绪消息，区分桥接失败、导航失败与脚本超时，自动重试一次，托盘可手动恢复。真实 Windows / WebView2 的首次 503、脚本未启动、持续 503 后手动重试、桥接离线后从托盘恢复、正常启动五个用例通过；最小化时未弹窗，健康页面探测后保持原文档。托盘重置窗口在本机恢复为可用桌面 `1024×720`。另用正常生产桥和前端验证了 .8 遥测端口关闭的状态提示、Brotli 和三个窗口按钮。证据均在本机 `DeepAudit/navigation-{baseline.log,host-build.log,recovery.jsonl,reset.jsonl,production.log}`。

真实 Git 对照入口 `tests/e2e/v12_git_prefetch_comparison.py` 可复用同一 pack、idx、commit 和预期 stdout 哈希。先验哈希读取会预热输入，结果按热样本解释。每组准确预读与安慰剂均请求 4,587,624 B pack 及 74,908 B idx，范围互不重叠。三组全排列 18 次搜索通过，启动器关闭预读与准确范围的外部耗时中位数 152.45 / 152.25 ms；四组平衡对照 16 次搜索通过，直接 Git / Python 无预读 / 准确预读 / 安慰剂为 50.21 / 151.98 / 159.54 / 152.06 ms。包含解释器和报告写入的启动器开销单独测得 95.97–104.46 ms。详见 `DeepAudit/Git-Prefetch-Placebo-Balanced-20261212-235845/summary.json` 和 `Git-Prefetch-Direct-Balanced-20261213-000508/summary.json`。Python 助手已修复单段或非对齐范围超过 64 MiB 映射上限的问题，可通过 `--report-json` 与子进程 stderr 独立记录，6 项 Windows 回归通过。

12-12 23:42 用户要求先切换驱动。已通过 UAC 执行 `tests/e2e/run_v12_readstage_ab.ps1 -Run -SwitchCandidate`，当前 **12.0.0.8 已加载且保持运行**，Driver Store 为 `oem15.inf`，C: 有 370030 高度的实例，SYS SHA-256 为 `E511554CFA2396224253F63D7692BFF47C0E4FFB1227BB6FA1D3E6079F4D9224`。仍为手动启动的 Baseline，遥测和维护键值均不存在。原 12.0.0.5 为 `oem14.inf`，受保护恢复记录 `40093775ce884e8ab151e8d8b61cbb29` 保留，`-RecoveryStatus` 无冲突。实际 .8 的 512 KiB 夹具四线程共享句柄、每线程 QD4、各两轮直读和 BypassIO 查询通过，SHA-256 一致。证据 `V12-ReadStage-AB/run-20261212-234230-612/run.log`、`switch-complete.json`、`DeepAudit/switch-v12-8-read-smoke.json`。本轮只切换并校验，尚无完整性能 A/B、恢复实机或竞品数据。下文的 .5 实装状态为历史。

GitHub `main` 为 `7df2cdc`。12-11 已在 VMware Windows 11 x64 安装 PowerShell 7.6.9、Python 3.13.17、VS 2022 Build Tools（MSVC 14.44）及 26100 SDK/WDK。完整 WDK 的 `fltUserStructures.h` 位于 `shared`，已修正本地构建和安装检查。

本机 V12 静态门禁通过，`minifilter` 目标编译并链接 13 个源文件。未签名 SYS 为 40,448 B，SHA-256 为 `c7e726d3c9f6f1b2eeb07f176c03f69a5a20980560cef4875f990af2d5fab7db`。Inf2Cat 生成 CAT，签名适用性检查 0 错误、0 警告。证据见本机 `%LOCALAPPDATA%\RAMBlockCache-Toolchain` 下的 `toolchain-verify.log`、`v12-build.log` 和 `v12-inf2cat.log`。固定指纹签名私钥尚未配置，待通过 `-StageOnly -Profile Baseline` 生成并验证签名包。实际驱动加载和内核内存测试待签包及确认 VM 回滚快照。下方 12-10 快照存档供追溯，当前流程使用 L1 基线。

同日在本机补装 MSVC x64 AddressSanitizer，执行 build/build.ps1 -Target core。34 项用户态回归各跑 Release 和 ASan，共 68 个执行结果，RUN_FAIL=0，ASan 日志无报告。详见本机 RAMBlockCache-Toolchain/core-regression.log。后续可从原签名机转入签好的 SYS、INF、CAT 和 package.json，校验文件哈希、目录成员和项目固定签名指纹。私钥可留在原签名机。

本机另用当前用户证书库里的 VM 专用自签名证书对 V12 SYS 与 CAT 签名，签名指纹为 E7F1313E4852D0E02932473EB3D8310FE8FA5CC7。私钥不可导出，有效期至 2027-02-09。包位于 %LOCALAPPDATA%\RAMBlockCache-Toolchain\Lab-V12-7df2cdc-20261211-205947。签名指纹、CAT 密码学签名及三文件哈希已核对。SignTool 确认 INF、SYS 均在 CAT 中，策略验签停在自签名根尚未受信任。测试包已生成仓库诊断入口可读取的 package.json，CAT 成员检查见包内 catalog-members.log。用户已确认宿主机回滚快照。测试证书已加入本机 Root 和 TrustedPublisher，诊断 StageOnly 全部验签通过。虚拟机已正常重启，运行时 Code Integrity 标志 0x280207，确认 TESTSIGNING 生效。在快照确认后安装 oem10.inf 并加载 Baseline。系统目录 SYS 哈希与测试包一致，C: 挂载高度 370030。修正 fltmc 单筛选器列表的列格式判断后，卸载、服务停止和重新加载均通过。证据见测试包内 load-preflight.log 与 v12-reload.log。本机 V12-read-smoke 记录 128 KiB 无缓冲读、覆盖写后无缓冲与缓冲读、重载后无缓冲读，均通过预期 SHA-256 校验。随后切换 Telemetry，对独立无缓冲写入的 512 KiB NTFS 文件做 8 轮无缓冲读取。各轮内容 SHA-256 正确，遥测增量 read_requests=0、read_hits=0、read_hit_bytes=0。源码中 ReadRequests 位于文件准入、读取过滤与 MDL 映射之后，尚未定位具体旁路条件。见 V12-read-smoke/telemetry-20261211-213743.json 和同名日志。已卸载 Telemetry 并恢复 Baseline，V12 手动启动服务正在运行。后续用 VM 专用 12.0.0.2 和 12.0.0.3 包增加旁路计数，确认失败项为 FileAlignmentInformation（open_alignment=1、read_context=64）。改用 FltGetVolumeProperties 的设备对齐掩码和扇区大小，保留原对齐检查。VM 专用 12.0.0.4 修复包 SYS 签后 SHA-256 为 FF2BF2E827DBA5C59C9AD0DDF398A9BF1FD0FC30D8AD65C76BB1374C8748BC93。同一 512 KiB 文件 8 轮哈希全部匹配，64 次请求、56 次 L1 命中、3,670,016 命中字节；文件准入 1 次，无旁路。日志见 V12-read-smoke/admission-metadata.json、volume-alignment.json 和同名 .log。随后做 4 组同机原生 Windows / V12 配对 A/B，交替顺序；每次对同一 512 KiB 文件做 8 轮 64 KiB 无缓冲读取，每轮 SHA-256 通过。V12 224/256 次命中，共 14,680,064 B。各组第 2–8 轮中位数再取中位数，原生/V12 约为吞吐 522/7,238 MiB/s、p95 151.45/12.85 µs；第 1 轮中位吞吐 393/351 MiB/s。四组热读吞吐比 10.2–16.2。测量只计块读取等待，未清空宿主缓存。证据见本机 RAMBlockCache-Toolchain/V12-AB-20261211-215547/summary.json。已恢复 Baseline，V12 保持手动启动并运行。

应用验证另做 4 组交替 A/B。Windows tar 解压同一 ZIP，每轮 8 个文件的相对路径与 SHA-256 一致；Git 对固定提交做源码搜索，每轮 730 行且输出 SHA-256 一致。原生/V12 进程耗时中位数：tar 22.75/21.44 ms，Git 59.89/59.94 ms。两个应用的 V12 遥测均为 0 准入、0 命中；本轮结果用于验证这两个应用的兼容性。已恢复 Baseline。证据见本机 RAMBlockCache-Toolchain/V12-Apps-20261211-215941/summary.json。

随后以准入计数复跑应用，tar/Git 均增加 open_options 与 read_flags，open_admitted 与命中为 0（全机计数，见 V12-AppAdmission-20261211-220534）。实现手动 src/scripts/v12_app_prewarm.py，使用只读映射和 Windows PrefetchVirtualMemory，以明确文件列表和字节预算预读。已验证预算、重复路径去重和输入哈希不变。针对已热的 ZIP 与 Git pack，预读未改善任务耗时，计入预读后中位数由 22/49 ms 增至 117/148 ms。证据见同目录 app-prewarm-comparison.json。未启用自动预读。普通缓冲与映射 I/O 的透明 L1 路径、冷启动的可重复收益仍未验证。此包用于 VM 测试，原项目固定签名流程继续使用原证书。

- **默认 L1 基线**只对符合条件的 NTFS 文件进行实验性 RAM 读缓存。需独占、只读、无缓冲、异步句柄和对齐显式偏移。普通缓冲读、映射、写入、文件变更和锁操作继续由 Windows 处理。回写、预读和磁盘 L2 当前未开放，设置变更接口返回明确的状态。
- **部署**以 `deliverables/RB-diag-v12.cmd` 为入口。用 `-StageOnly` 生成并验签，再用 `-PackageDir` 指定该目录复用同一映像。加载前校验已登记映像的完整 SHA-256 与签名包一致。构建要求固定 SDK 版本的完整 WDK，缺 Filter Manager 头或库时会明确失败。Windows 验证应从可回滚快照开始，V11 与 V12 分开运行。
- **初始化排查**通过服务键下的 DWORD `EnableTelemetry` 与 `EnableMaintenance` 独立测试，每次只开一项，对应 `-Profile Telemetry` 或 `-Profile Maintenance`。默认 `-Profile Baseline` 两项均关。低内存维护按节拍检查事件并调整有效容量，驱动的实际加载、卸载和低内存恢复仍需实测。
- **验收顺序**为包验签与实际加载、读回内容及写入后的一致性、卸载重载、最后执行性能对照。普通读、映射、Oplock、休眠恢复、断电持久性、安装与回滚仍要覆盖。

应用加速调研与下一轮 ETW、预读、透明缓存和兼容性门禁见本地 [V12 应用加速迭代路线](design/v12-application-acceleration-roadmap.md)。已完成 tar/Git 的 V12 与原生 Windows ETW 取样。已热样本中未见输入 ZIP 或 Git pack/idx 的来宾盘读。确认 V12 挂载使同一测试文件的 BypassIO 由支持变为 506，阻断者 RAMBlockCacheFlt。证据见本机 V12-ETW-20261211-222949/findings.md。跟踪已停止，Baseline 已恢复。

V12 12.0.0.5 已实现 BypassIO 兼容。INF SupportedFeatures 更新为 0xB，查询不撤销 L1，启用握手在转发前撤销该流的缓存。VM 已验证同一 ZIP 在 V12 挂载时支持 BypassIO；512 KiB 文件每组 8 轮一致，查询后 56/64 次 L1 命中，成功启用 BypassIO 后 V12 计数均为 0，重新打开普通句柄后恢复 56/64 次。现运行 Baseline，实装 SYS 哈希为 57DC479D46131B7C20C39B741FA1647996E98CBDE2E2A5AABB2583746B14BE98。证据见本机 Lab-V12-BypassIO-12.0.0.5/bypassio-verification.log。

随后验证首次打开预读。九个独立、无缓冲写入的 4 MiB ZIP 分 3 组轮换，无预读 / 即时预读 / 提前约 250 ms 时 tar 前台中位耗时 49.65 / 31.81 / 32.34 ms。即时预读总中位数 41.93 ms，三组中两组更快。来宾每轮读约 4.06 MiB，预读由 37 次应用期间读改为 6 次启动前读。9 轮解出内容哈希一致，WPR 零丢失事件且已停止。未改 V12 设置。证据见本机 V12-FirstOpen-20261211-230840/summary.json。

之后做 Git 首次搜索，整包预读虽将完整中位数由 96.56 ms 降至 92.44 ms，来宾对象库读量却由 3.94 MiB 增至 12.45 MiB；只预读 idx 为 100.58 ms，读量不变。九轮输出通过 SHA-256。解析三次无预读的 FILE I/O 逻辑偏移后得到相同的 7 段候选范围，共 4.38 MiB。随后在 src/scripts/v12_app_prewarm.py 实现 file_ranges，对齐映射、检查边界与总预算，一次提交 7 段。在九份新对象库中，无预读 / 范围 / 整包总耗时中位数为 95.82 / 88.31 / 89.32 ms，来宾对象库读量 3.94 / 4.45 / 12.45 MiB。范围组相对整包少读 64.3%，三组均快于各自无预读对照，九轮输出哈希相同。固定 pack 和提交，未启用自动预读。见 V12-GitRangePrefetch-20261211-234027/summary.json。证据见本机 V12-GitFirstOpen-20261211-231808/summary.json 和 candidate-pack-ranges.json。

12-12 全目标继续。Web 壳统一驱动版本握手与定期刷新，状态页读取同一份版本，普通 Edge 跳过 WebView2 专用玻璃区域扫描，宿主 effect 重挂载可恢复 ROI。Node 27 Alpha 与 npm 12.2.1 已就绪。实际 Edge 158 的三组配对使用模拟 RPC，首屏版本请求 2→1、浏览器玻璃扫描 9→0，首屏就绪中位数约 489→508 ms。证据见本机 RAMBlockCache-Toolchain/Web/edge-startup.json。已装 Microsoft WebView2 SDK 1.0.4370.26 并构建安装器使用的 host-native-v11，详见 native-host-build.log。桌面已把桥接启动移到可取消的后台工作线程，窗口和 WebView2 可并行创建。三组 VMware 配对使用人为延迟的回环桥接，原生窗口可见中位数 4218→94 ms，页面脚本就绪 4531→4204 ms，启动期间关闭测试正常退出。证据见本机 RAMBlockCache-Toolchain/NativeStartup/native-startup.json。

12-12 GitHub `main` 已核对为 `7df2cdc`。独立 Rust `/rb/v12/status` 已接入 FltMgr 只读协议，Web 与 WebView 共用状态页并按原值显示 64 位计数。官方 SHA-256 校验后的 Windows MSVC Rust 1.100.1 工具链已安装到本机 `RAMBlockCache-Toolchain/Rust/msvc-1.100.1`，离线协议测试 2/2，仓库桥接发布版构建通过。实际 Edge 158 用真实 Baseline 驱动确认端口关闭，Edge 与桌面 WebView2 的模拟遥测均确认从端口关闭切换至在线，并完整显示最大无符号 64 位计数。采样正路径待 Telemetry 运行确认。证据见本机 `RAMBlockCache-Toolchain/Web/v12-edge-live-baseline.json`、`v12-edge-fixture.json` 及桌面夹具的 `OBSERVED` 输出。迭代账本和公平竞品对照口径见本地 `deliverables/design/architecture-iteration-ledger.md`。

12-12 首屏构建移除全量静态 vendor 分组，按路由加载图表和表单依赖。真实 Edge 158 的六对模拟 V12 首屏中，脚本中位字节 816407→718830，首屏就绪中位数 172→175 ms，用户可见耗时未缩短。使用模拟 V11 RPC 验证 6 个既有页面均能打开，证据 `RAMBlockCache-Toolchain/Web/v12-split-ab.json`。

12-12 V11 会话、RPC 和专用控制已按已识别的驱动模式加载。Edge 159 六对模拟 V12 首屏脚本中位字节 718830→608711，就绪中位数 158→138.4 ms。对应的 V11 模拟首屏中位数 493.3→530.2 ms、脚本 738562→739359 字节，六条路由打开通过。旧版等待两段模块的开销需要继续优化，证据 `RAMBlockCache-Toolchain/Web/v12-session-ab.json` 和 `v11-session-ab.json`。

12-12 驱动状态未确认时保留只读状态页。明确 inactive 或旧版桥接返回 404 后才加载 V11 会话。Edge 159 模拟未知、HTTP 503、响应格式异常、手动恢复、上次遥测、身份未知和旧桥接 404 均通过，失联过程中无 V11 RPC。真实 Baseline 加新构建也通过，证据 `v12-capability-gate.json` 和 `v12-capability-live-baseline.json`。Web 回归 228/228。最近一次 Telemetry 联测的 UAC 取消，驱动仍为手动启动的 Baseline。

12-12 V11 首次识别后并行装载会话与当前页面，路由和预载共用导入表。六组 Edge 159 配对的页面脚本相对会话脚本启动间隔中位数 28.6→4.1 ms，V11 完整首屏 534.1→532.9 ms，完整耗时尚无明显改善。六条路由通过。确认 V12 或身份未知时未下载旧会话、首页及设置页代码。证据 `RAMBlockCache-Toolchain/Web/v11-parallel-ab.json`、`v12-capability-gate.json`。

12-12 驱动识别已上移至 HTML 应用入口，V12 与 V11 共用窗口框架，V11 识别后载入路由、动效和专用控制。Edge 159 六组配对，模拟 V12 首屏脚本 608698→371346 B、状态就绪中位数 141.45→121.3 ms，模拟 V11 状态首屏 525.8→511.25 ms，六路由和能力退化通过。保留 V11 快捷命令、Alt+1、F5、布局偏好；真实桌面 WebView2 用遥测夹具渲染端口关闭与可用并识别窗三键和玻璃区域，窗口按钮动作未在真机逐一触发。与真实 V12 Baseline 桥接联通的 Edge 检查通过。见本机 `v12-boot-ab.json`、`v11-boot-ab.json`、`v12-boot-shortcuts.json`、`v12-boot-live-baseline.json` 和桌面夹具输出。

12-12 V12 协议验证使用 Zod Mini，拒绝溢出的无符号 64 位计数。独立 Edge 配对首屏脚本 371346→338784 B，首屏 114.95→107.05 ms。与迭代前保留产物的一轮同浏览器配对得到 816407→338784 B、184.2→145.45 ms。Web 229/229。见 `v12-mini-ab.json`、`v12-cumulative-ab.json`。

12-12 HTML 提前发起状态 GET，首个 React 查询复用预载响应。Edge 159 的无额外延迟样本中 GET 开始中位数 110.55→15.55 ms，首屏 138.25→140.7 ms。人为增加 40 ms 桥接延迟时，首屏 175.65→136.4 ms。各轮首次状态网络请求仅一次，退化和快捷键复测通过。证据 `v12-probe-ab.json`、`v12-probe-delay-ab.json`、`v12-probe-shortcuts.json`。

12-12 整块回填合并复制实验已撤回。六组内存配对中 64 KiB 回填总时长中位数 46.5→46.0 ms，1 MiB 46.0→46.5 ms。候选核心 Release/ASan 68 项运行通过。保留 1 MiB 回填后按字节复核的回归与定向 `-CoreHost` 构建能力，撤回后定向 `test_bigread` 的 Release 和 ASan 均通过。证据 `V12-chunk-refill-ab/runs.json`、`v12-chunk-refill-core.log`、`v12-targeted-core-host.log`。

12-12 V12 读暂存使用 4/16/64 KiB 三档非分页池，每次配额仍按 64 KiB 保证并发上限，异步回填保存并归还到原池。WDK 构建通过。VM 专用 12.0.0.6 已签名并过目录成员验证，SYS SHA-256 `8D75CDAE298E0EA380FF18C68BB07F5E968C411274F241F2DB0BFAF4A5000543`。原有 `RB-diag-v12.ps1 -StageOnly -PackageDir` 现在可由普通权限验证，错误清单会拒绝；PowerShell 7 启动提权步骤时用系统 Windows PowerShell。包及日志位于本机 `Lab-V12-ReadStage-12.0.0.6`。本机仍运行手动启动的原 V12 12.0.0.5 Baseline，SYS SHA-256 `57DC479D46131B7C20C39B741FA1647996E98CBDE2E2A5AABB2583746B14BE98`。候选尚无真实池占用或命中延迟数据。

12-12 读验证工具新增 4/16/64 KiB 与单句柄批量提交队列深度，归档会拒绝对比不同几何、队列深度或计时口径。已用原版本 Baseline 的 512 KiB 样本验证缓冲/直读共 12 个组合，每组两轮 SHA-256 一致，并在越过 EOF 的批次失败后重新打开独占句柄成功。QD>1 延迟按请求提交至 FIFO 观察完成记，数据见本机 `V12-read-geometry-smoke`。这轮小样本用于校验测试工具与读取内容。

12-12 PrimoCache 桌面版 4.4.1 已从 Romex 官方下载，SHA-256 与官网一致，Windows Authenticode 有效，发布者 Shanghai Romex Information Technology Co., Ltd.。安装文件和验签记录位于本机 `Comparator-PrimoCache`。尚未安装对手驱动或执行性能对照。 [官方版本与摘要](https://www.romexsoftware.com/en-us/primo-cache/download.html)

12-12 V12 读取工具支持 `--poolmon`，在打开前、每轮结束后及关闭后采样 RFlt、RBs4、RBsM、RBsL，并将采样移出计时。实装 12.0.0.5 Baseline 在 4/16/64 KiB、QD3 的三组真实 SHA-256 读回中均采到 RFlt 197280 B，属于阶段快照，未取得内核命中计数。候选对照预检通过，两签名包和系统当前 SYS 哈希匹配预期，基线 INF 唯一对应 oem14.inf，候选尚不在 Driver Store。入口 `tests/e2e/run_v12_readstage_ab.ps1`，普通权限直接运行只预检，普通权限加 `-Run` 会在状态变更前拒绝。提升后才会用两版分别测试真实命中和候选池标签；回滚按候选 INF 哈希定位 Driver Store 项，只尝试移除该候选并恢复精确 Baseline。提权执行和回滚本轮未验证。样本、预检和 PoolMon 输出在本机 `V12-ReadStage-AB`。 [PoolMon 快照](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/poolmon-startup-command) · [PnPUtil](https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/pnputil-command-syntax)

12-12 `v12_app_prewarm.py` 将首个文件的 Git pack 范围计划与同一预算内的伴随文件合并为一次 PrefetchVirtualMemory 调用，`--range-plan` 支持现有实测计划。Windows 实测 pack + idx 的 8 个范围一次提交 4662532 B，相比此前分别提交的 2 次 API 调用。Git 730 行输出、pack 与 idx SHA-256 一致，第二个文件打开失败时会释放先前视图且不发起预读。现有已热样本只验证内容和调用次数。证据 `V12-ReadStage-AB/git-batched-prefetch.json`、`prefetch-cleanup.log`。 [Windows 预读 API](https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-prefetchvirtualmemory)

12-12 Rust V12 桥接采样完成后 250 ms 内复用状态快照。并发请求遇到采样立即返回带标识的 503，前端只对该响应按 125 ms 限次重试。服务启动或停止过渡报告 unknown，V11 分流只接受明确 inactive。Rust 4/4、发布构建、Web 230/230。实装 12.0.5 Baseline 上 8 组每组 12 个并发状态请求得到 81 个 200 和 15 个采样忙 503，健康检查 8/8。Edge 对真实 Baseline 和模拟繁忙恢复均通过。证据 `Web/v12-cache-edge-live.json`、`v12-live-concurrent.json`、`v12-cache-shortcuts.json`。真实 Telemetry、12.0.6 切换与回滚仍等待 UAC 授权。

12-12 应用预读入口新增 `--run`，保留子进程实参、stdout、stderr 和退出码，计时 JSON 写至 stderr。运行时预读遇到 I/O 错误仍会启动子程序。加 `--no-prefetch` 可用同一入口对照。真实 Git 验证 730 行输出与原 SHA-256 匹配，独占锁注入使预读失败后子进程仍执行且返回 7。六对已热样本中，不预读/范围预读完整耗时中位数 47.03/47.95 ms，Git 本体中位数 47.03/45.97 ms。不能据此得出冷启动收益。证据 `V12-ReadStage-AB/git-prefetch-launch.json`、`git-launcher-paired.json`，Windows CLI 参数及退出码回归 1/1。

12-12 V12 先尝试 L1 命中，再以实际引擎几何判定未命中范围能否提交完整块。无需回填时不分配上下文、不调完成回调、不排 worker。无效回填原有的高水位回收机会随之移除，实际内存压力行为待测。遥测新增 `read_no_full_block`，线消息保持 264 B，旧版保留区读取为零。核心回填在取得相关条纹写锁后复查世代，验证等待期间已完成的失效不会被旧数据恢复；仅推进世代的无锁路径仍有其原同步边界。Release/ASan 68 次全量通过，验证日志 `v12-refill-guard-core.log`。小请求验证工具通过同一读取句柄记录 Windows 的逻辑/物理扇区，本机逻辑 512 B、物理 4096 B，现有 12.0.5 上 512 B 与 4096 B 无缓冲读 SHA-256 正确，256 B 请求被拒绝。

12-12 VM 专用 12.0.0.7 构建、签名、目录验证与普通权限预检通过，SYS SHA-256 `5EF6FAB487E11EAD1B92B06D543CBD4CE4D52C976E490FE8D768CF9A2FE08EEA`。路径 `Lab-V12-RefillGuard-12.0.0.7`。12.0.6 的独立测试包保留。新的 `-CheckPartialMiss` 可用不同的 512 KiB 样本验证 512 B 路径与新增计数，已在普通权限完成预检，证据 `V12-ReadStage-AB/preflight-refillguard.log`。12.0.5 Baseline 仍在运行，实际候选加载和回滚需要 UAC。 [Windows 文件扇区信息](https://learn.microsoft.com/windows/win32/api/winbase/ns-winbase-file_storage_info)

12-12 Web 构建在最终文件落盘后为有内容哈希的 JS/CSS 生成 gzip，桥接根据 Accept-Encoding 选择压缩或原始文件，并附 Vary 与原资源 MIME。15 个 gzip 与原文件逐字节一致，dist 增加 516620 B。真实 Edge 159 六组配对使用 12.0.5 Baseline，首屏 JS/CSS 编码体积 402001→117141 B，解码体积一致，就绪中位数 112.7→109.5 ms。真实桌面 WebView2 经本机最小验证代理载入同一 Baseline，三个首屏资产均收到 gzip，编码/解码 117141/402001 B，窗三键渲染。Edge 六个 V11 路由通过模拟 RPC 验证，编码拒绝与无压缩文件回退也通过，Rust 6/6，Web 230/230。证据 `Web/v12-encoding-ab.json`、`v12-encoding-native.json`。离线安装器递归复制 dist，完整安装包未重打。 [HTTP 压缩协商](https://developer.mozilla.org/en-US/docs/Web/HTTP/Guides/Compression)

12-12 桌面第 17–19 轮完成。最小化和隐藏改为消息等待，WebView2 完成显式通知且遵守当前可见性。三组配对每个状态采样 4 秒，UI 线程周期中位数最小化 67.48→44.76 百万、隐藏 69.53→0 百万。遮挡时跳过清屏，三组配对 81.55→62.22 百万，露出后恢复 UI 线程活动。显示器重配统一释放冻结纹理，演示模式缺少快照用中性色纹理。真实 V12 Baseline WebView2 在冷启动最小化时成功载入遥测未开启页，随后恢复、切换演示模式并在最小化时正常退出。最终 EXE SHA-256 为 3713f9cff9d4383c9bffd4c963058876a24639e12ad1f40d8963602f8705720e。证据在本机 NativeIdle/native-idle.json、native-cover.json、native-idle-live.json。单显示器 VM 下物理跨屏未复现。用户将总目标改为至少 50 版，并要求 UI 全面重设计及拆分依赖、框架与库。

12-12 第 20–26 轮更新。V12 wire schema、查询和页面已拆分。共享工作区变为宽屏左侧导航和窄屏滚动导航，具备可聚焦的跳转入口，V12 摘要按真实遥测显示命中率、准确的 64 位计数和驱动配置。Edge 1440×850、320×400、模拟 WebView2 强制配色与减弱动效通过，旧六路线和 380 宽度导航通过。证据为本机 Web/console-redesign.json 和 dashboard-browser.png。V11 收益页按需加载 ECharts，六对照无采样的全页 JS 压缩传输量 434364→239649 B、就绪 527.45→531.15 ms，有采样时实际 Canvas 渲染。证据 Web/chart-split-ab.json。最终真实 V12 WebView2 首屏 119355 B。

原生 DXGI 元数据按输出原点处理，移动源/目标均参与 ROI，未知旋转和不完整元数据保守刷新，C++ 夹具十项通过。采集初始化原子交接对象并在丢失后退避重试，VM 中两个回退会话各 15 帧及资源重建通过。实际 DComp 极性接口已连通，真实 WebView2 最小化载入 V12 Baseline 后恢复，收到 dark-text 并启用 DComp 模式，演示切换和退出正常。证据 NativeIdle/native-polarity-live.json，最终宿主 SHA-256 e20c86c75d2e6935dcb702c30812380861c7f20b1916eb67bf09ba5cce80923e。现有 VM 没有成功建立 DXGI Desktop Duplication，双屏和 ACCESS_LOST 现场恢复留待支持的设备验证。

12-12 第 27 轮将清屏和 RTV 绑定移到实际绘制分支，避免静置时提交冗余 D3D 命令。可见静置 4 秒三组配对，宿主 UI 周期中位数 102.56→93.85 百万，样本有波动，证据 NativeIdle/native-clear.json。最终原生宿主哈希 c084ecb1e9a3f979c5ab84693c3bad4c05ff2b188fed02e612c670c34b817ea7，真实 WebView2 极性、恢复、演示切换和退出通过。最终 Web 回归 234/234。工具链门禁用 UTF-8 重跑后通过 V12 合同、原生光效合同及 tools/audit_sweep，本次随后完成旧版驱动构建，见下一段。

12-12 第 28–29 轮。V11 快捷面板换成 Radix 对话框，通过 Edge 在 1440/380 宽度上的键盘打开、Tab 循环、Esc 焦点返回和面板跳转。六个旧路由及 320 宽度 V12 复验通过，证据 Web/Web-command.json。最终宿主通过正常入口直接启动自己的 Rust 桥接并加载真实 Baseline，WebView2 收到 DComp 极性并渲染三个窗口键，证据 NativeIdle/native-direct.json。已从 NuGet 官方 feed 下载并核对 10.0.26100.6584 的目录摘要，部署到仓库现有工具链路径。分离驱动链接后的栈帧检查与发行一致性检查。旧版驱动 31 个源文件通过编译、链接和栈帧阶段预算，产物 210432 B，SHA-256 07f99cb193773aa9be4f9d0a9f2416251e9ac3a7bd227649995b01cb4b455185。入口栈 120 B，未发现 1400–1600 B 区间栈帧。全门禁重跑通过此前各合同和 audit_sweep，停在缺少旧版 dist/RAMBlockCache.sys 送签件的 S5。测试确认两种模式互斥。V12 12.0.0.5 Baseline 持续可读，未部署旧版未签名 SYS。

12-12 第 30–38 轮。V12 轻量解码在真实 12.0.0.5 的 Edge 六组配对中将首屏 JS/CSS 119361→102466 B、就绪 131.75→128.15 ms。V11 移除 Motion 运行依赖后，模拟旧驱动的六组首屏脚本 237484→190971 B、就绪 520.10→500.25 ms；随后把 V11 RPC 独立切到 Zod Mini，六组 191089→172618 B、497.25→489.40 ms。每轮的对照窗口独立，不能直接将时间改善相加。六路由与减弱动效验证通过，Web 240/240，证据 Web/v12-decoder-ab.json、v11-motion-ab.json、v11-wire-schemas-ab.json。宿主 ROI 复用候选节点并限制每帧 32 个可见面，圆角变化也会发送。真实 WebView2 仍由正常宿主入口启动 Rust 桥接，实际 V12 Baseline 状态、dark-text 原生极性与三键通过。证据 NativeIdle/native-direct.json。

V12 热读计数使用 CPU 槽，端口 ABI 保持 264 B；PostRead 仅复制完整的对齐回填块并保存原始读长度作完成判据。修正 core 切片最后一个对齐窗口回绕，34 项 Release 和 ASan 68 次通过、V12 13 源文件构建及静态检查通过。VM 候选目录 Lab-V12-ReadHotPath-12.0.0.8，SYS 签名后文件 SHA-256 E511554CFA2396224253F63D7692BFF47C0E4FFB1227BB6FA1D3E6079F4D9224，INF、CAT、SYS 目录与签名预检通过。读测增加共享同一句柄的 4 线程、每线程校验完整 SHA-256，实际 12.0.0.5 的普通直接读和 BypassIO 模式均通过。3 对基线 64 KiB 热读对照约 584/603 MiB/s，未启用遥测，不能据此归因到 L1 命中或候选。A/B 入口可在一次授权的换件窗口验证共享句柄、BypassIO 查询/启用/再次打开，并按哈希恢复原 .5。当前 .5 仍手动运行，候选未入 Driver Store。证据 V12-ReadStage-AB/preflight-hotpath.log、reader-concurrent.json、reader-concurrent-bypass.json 和 bypass-and-l1-baseline.json。

12-12 第 39–40 轮。原生宿主改用独立 /api/ready，在旧桥接返回 404 时回到 /api/health。真实运行 .5 的 VM 上各 40 次本机请求，中位 969.6→654.8 µs，p95 16.17→15.01 ms；此数据只衡量桥接接口。新版宿主 SHA-256 9ae98ece716663cc9b7392f8fe45e365a31d21bc3dd2640ef56b11eaf0cbf6b5，真实 WebView2 与新旧 Rust 桥接均加载状态页并显示原生玻璃与三键。Rust 关停在应答后唤醒 accept，原版未收到后续连接时 0.9 秒仍运行，修复版约 3.9 ms 干净退出，Rust 6/6 及发布构建通过。证据 NativeIdle/native-ready-timing.json、native-new-ready.json、native-legacy-ready.json、bridge-shutdown-before.json 和 bridge-shutdown-after.json。

12-12 第 41–50 轮完成本地源码及相关验证。Brotli 将相同首屏 JS/CSS 102664→96280 B，Edge 就绪 112.40→116.35 ms，真实 WebView2 正常入口收到 br 与原生极性 light-text。拆 V11 弹层后首屏脚本压缩量 172618→153663 B，六对照模拟就绪 485.75→493.50 ms，键盘 Esc/焦点回返通过。诊断原生数值时间格式使诊断分包 Brotli 23864→17571 B。旧版视觉 CSS 独立加载，V12 主样式 Brotli 12823→12618 B，真实 Edge 检查只有 V11 请求对应旧版样式。静态 HTML 首帧在 400 ms 受控入口脚本延迟下首次内容 596→60 ms，完整就绪约 887/894 ms。真实 Edge 用模拟 V11 写入界面草稿 2048，状态探测 503 时表单不可见，恢复 404 后草稿仍为 2048，捕获零设置写入。会话退场取消待确认动作并区分缓存的不可用状态。前端 248/248。证据 Web/v12-brotli-ab.json、v11-lazy-overlays-ab.json、Web-lazy-command.json、v12-html-first-paint.json、final-ui-gates.json 和 NativeIdle/native-brotli-direct.json。

读核心消除上界进位溢出，尾部扇区与跨 chunk 的冷缺失和热命中通过，68 次 Release/ASan 全通过。V12 13 个源文件构建和静态验证通过，未签名产物 SHA-256 301948996394ed8e001f1fbd4b6944f4e8af487d62342d390e96bc96c1a56。回填内复用查找的候选没有收益，已恢复原查找。Git 预读用有界共享映射，只将计划范围提交给系统，同包与索引由八次映射降到两次。不同检索词 rb_read_try_cache 的已热六轮交替执行 SHA-256 一致，完整耗时无预读 50.06 ms、旧范围 54.51 ms、新范围 51.93 ms。证据 V12-ReadStage-AB/git-prefetch-view-holdout.json。当前实装仍是 .5，已准备 .8 供原先预约的 UAC 对照，PrimoCache 安装包已校验且竞品驱动未装。

### 第 50 轮后的源码审计

已运行静态扫描的 30 类检查，得到 46 条中等级和 54 条低等级待核实项，扫描器标记的高等级项为零。另对六个核心 C 编译单元进行 MSVC `/W4` 复核，零警告。扫描结果存于本机 `RAMBlockCache-Toolchain/DeepAudit/static-sweep-r50.json`，修复后复扫存于 `static-sweep-final.json`。

离线打包默认从正确仓库根定位 `dist/RAMBlockCache.sys`，缺少发布驱动或签名无效时在动输出目录前退出。隔离夹具验证默认路径、拒绝未签名构建和保留旧输出三项。安装端对缺失签名与哈希不匹配直接失败，元数据 INF 由原生安装引擎负责，原生引擎失败时终止。PowerShell 解析和安装静态契约通过。证据 `DeepAudit/offline-package-preflight.json`，已安装的驱动未变更。

V11 稀疏块淘汰时只把全部子块有效的干净块交给 L2。用例于修复前在 Release 和 ASan 都失败，修复后验证稀疏块实际淘汰、完整块仍转交，核心全量 68 次通过。随后复现混合子块回滚回读失败时丢掉较新的整子块写入，修复为仅当前恢复的所有者可解除恢复标记，并且只在数据代仍匹配时处理回读结果。回归验证较新写入保持可读、无错误丢失记账并能刷盘。相关重叠部分写入的字节一致性仍需专项验证。两版 WDK 构建通过，新产物均未签名或部署。证据 `DeepAudit/evict-sparse-fixed.log`、`rollback-before.log`、`rollback-fixed.log` 和 `postaudit-v11-build.log`、`postaudit-v12-build.log`。

更新导致旧页面资源失效时，只有能成功记录本次尝试才自动刷新，且短时间内只尝试一次。等待窗口或存储不可写时仍可点按钮手动刷新。实际 Edge 拦截旧设置页模块请求，存储拒绝写入时自动刷新零次，存储可用时自动刷新一次，两个场景均验证按钮能手动刷新。前端 250/250，生产构建通过。证据 `DeepAudit/web-stale-chunk.log`、`web-production-build.log`、`stale-chunk-edge.json`。

安装器遇到 5199 的外来监听时保留其进程并报告 PID，健康检查同时核对回环监听进程的映像路径。隔离夹具验证非回环无关接口、预期守护进程和外来通配监听三种情况，通过 3/3，未在本机执行安装。证据 `DeepAudit/installer-bridge-ownership.json`。后续审计跟进 A/B 中断后的恢复确认，以及 V11 设置保存跨越会话中断的场景。

两项核心数据完整性修复合并后，34 项核心宿主各跑 Release 和 ASan，共 68 次全部通过，证据 `DeepAudit/final-core-regression.log`。V12 13 源文件静态契约通过。VM 当前驱动仍为手动运行的 12.0.0.5，实际驱动文件 SHA-256 为 `57DC479D46131B7C20C39B741FA1647996E98CBDE2E2A5AABB2583746B14BE98`。

V11 设置回归用实际 Edge 和受控 RPC 复现。旧代码在首个配置写请求悬而未决、探测 503 后恢复的情况下补发一次开机策略写入，并报保存成功。修复后的配置保存只负责引擎配置，开机开关即时保存自己的设置。自请求开始记录页面隐藏、探测错误或 V11 握手离线，失去该会话时停止后续步骤，并保留草稿和准确的写入确认状态。新版对照为中断补发零次、正常保存补发零次、独立开关写一次且新值保留、草稿 2048 保留。前端全量 254/254、生产构建通过。证据 `DeepAudit/settings-session-edge-before.json`、`settings-session-edge-final.json`、`settings-session-web-tests.log`。普通权限核对 .5 签名包唯一是 `oem14.inf`，.8 尚未暂存，遥测和维护注册表值均不存在。

版本握手失败时，统计轮询成功仍保留离线和握手错误。实际 Edge 先收到两次有效统计，状态仍为未连接，设置应用禁用。恢复握手后模拟确认分包加载失败，两次点击均取消，未发出设置写请求，有手动刷新入口。证据 `DeepAudit/legacy-connection-dialog-edge.json`。

V12 A/B 换件改为先在 ProgramData 受保护目录保存两套已验签的包和待恢复记录，再卸载基线。记录保留实际 SYS、INF、CAT 哈希、基线 OEM 身份和两个配置值的存在状态，单机文件锁覆盖运行和恢复。`-RecoveryStatus` 只读检查，`-Recover` 从实际驱动和 Driver Store 状态续作。未知 SYS、重复 OEM、包变更及仍在运行的换件工具会保留事务并拒绝删除。恢复必须重新加载、确认挂载、核对基线哈希和原始配置值，再归档记录。注入基线加载失败后，第二次恢复成功且不重复删除候选。Windows PowerShell 5.1 和 PowerShell 7 的隔离用例通过。真实 .5/.8 文件验签、八个夹具长度及状态预检通过，当前无待恢复事务。证据 `DeepAudit/v12-recovery-fixtures.log`、`v12-recovery-fixtures-ps51.log`、`recovery-preflight.log`。实际提权换件及回滚仍待联测。一次先 .5 后 .8 的运行用于验证缓存命中、暂存池、并发与 BypassIO。性能结论需要同条件多次交替顺序配对。

读盘等待与 BypassIO 协商改用 15 秒有界等待，逾时发起取消并等完成后再释放缓冲。A/B 运行器对自己启动的每个测例默认设 180 秒，超时停止该进程，并等待退出；恢复发现读盘子进程仍运行时保留事务。两代 PowerShell 的真实子进程演练通过，覆盖空格、尾部反斜杠参数以及超时。对照报告校验每轮实际摘要、轮次数、有限计时数值及存储扇区信息的可比性。Python 5 项通过，实际 .5 使用共享句柄四线程、每线程 QD4。每个线程完整读取 512 KiB 测试文件两次，均返回预期 SHA-256，BypassIO 查询也通过。证据 `DeepAudit/benchmark-watchdog-0.log`、`benchmark-watchdog-1.log`、`bounded-io-tests.log`、`bounded-io-live.json` 和 `bounded-io-compare-smoke.json`。真实验证未启用驱动遥测，不能据这些数据归因缓存命中或速度提升。

写入边界审计。构造请求跨越最后一个完整子块并停在 `UINT64_MAX`，旧版把最后一个部分子块也标为已加载和脏。整 chunk 写入遇到中间 32 KiB 排除区时，旧版把整块写入缓存。Release 和 ASan 均复现。修复按剩余长度推进写入和失效，最后部分块只返回可表示的直写范围，截断使用差值判断末尾 chunk。脏位快照先校验容量再收窄，负容量不采集，失效不采信负长度快照。整 chunk 快路用一次区间搜索检查全部子块起点，并保留逐子块排除语义。WDK 两版构建通过、V11 栈帧预算和 V12 13 源文件静态契约通过。V12 未签名映像哈希与上轮相同，V11 新未签名映像使用 `868c7e33c9724b4d080b557d704171c3ec9d22019c2bba2cafcab36552bf230d`。证据 `DeepAudit/final-write-before.log`、`write-boundary-driver.log`、`write-boundary-minifilter.log`。

上述写入修复合并后，34 个核心宿主的 Release 和 ASan 共 68 次执行通过。两组针对性用例确认末尾不触发整块补读、失效能结束、截断移除末尾缓存、无效快照不会抵消丢失记账，以及 64 KiB 请求只有排除的中间 32 KiB 直写且最终盘面逐字节一致。复扫为 46 条中等级和 54 条低等级待核实项。证据 `DeepAudit/write-boundary-core.log`、`write-boundary-static.json`。未更改 VM 当前 .5 驱动或配置，仍无挂起恢复事务。

控制台外观状态移到驱动模式切换之外，由活动页面和恢复页共同使用。旧代码单测复现从恢复页切到护眼后返回旧页面会回到均衡。修复后，真实 Windows WebView2 用受控驱动响应走 404→503→404，恢复页面切换后保持护眼，DOM、持久化和宿主 IPC 一致，仅发送 0.68 一次。快捷命令再切通透后发送 0.15，桌面三键仍在。浏览器隐藏宿主专用的玻璃命令，真实 Edge 确认紧凑布局和海蓝主题重载后保留。前端 255/255，生产构建通过。证据 `DeepAudit/appearance-before.log`、`appearance-webview.json`、`appearance-edge.json` 和 `appearance-web-tests.log`。实际 .5 驱动仅用于宿主正常启动握手，旧版失联路径通过夹具复现。

当前 .8 Baseline VM 内，同数据普通无缓冲读（先执行 BypassIO QUERY）与成功启用 BypassIO 的直读做交替顺序配对。512 KiB 六对重复性对照的 4 KiB 吞吐比范围 0.70–1.51；切换模式后，4 KiB 与 64 KiB 的六对热读吞吐比中位数分别 1.73 和 4.85。独立生成两份内容相同的 8 MiB 文件复测，每种请求粒度各八对，逐轮校验 SHA-256。4 KiB 四线程 QD4 的普通/启用热读吞吐中位数分别为 245.94/112.92 MiB/s，逐对比值中位数 2.38，范围 0.87–2.87；p95 分别 345.65/596.55 µs。64 KiB 单线程 QD2 分别为 3341.86/709.31 MiB/s，逐对比值中位数 4.81，范围 4.20–5.09；p95 分别 39.20/232.40 µs。PoolMon 另外采样，两个模式均未见 RBsL 分配总数增加，实装未开启遥测，以上结论限于读取路径按此口径对比。历史 .5/.8 相同几何试跑热读为 114.82/108.83 MiB/s，分不同时间独立执行，无法判断版本提速。证据 `DeepAudit/v12-8-mode-paired.json`、`v12-8-mode-holdout.json`、`v12-8-holdout-pool-query.json`、`v12-8-holdout-pool-enable.json`、`v12-5-vs-8-historical-smoke.json`。

下一候选代码把卸载和低内存的两个共享标志从 CAS 读取改为 WDK acquire load，保留流状态原子检查及各阶段准入检查。实际 x64 反汇编中每次准入的 locked cmpxchg 数从 3 降到 1。V12 WDK 13 源文件构建、静态契约通过，未签名候选 SHA-256 `2250b58ef67045c133515dea41cae09579e4de78b2a3b43ebbc8d4b9446472bb`。其实际 CPU/吞吐收益需另行比对。VM 仍运行原签名 .8，恢复记录无冲突。证据 `DeepAudit/read-flags-disassembly.json`、`read-flags-build.log`。

### Windows 读性能对照

`tests/e2e/v12_read_benchmark.py` 对已有文件只读，每轮校验完整 SHA-256，记录首轮和热读吞吐以及 p95 延迟。请使用同一台机器、同一个非稀疏且 64 KiB 对齐的 NTFS 测试文件，以及同样的缓存预算。分别记录原生 Windows、V12 和 PrimoCache。原生 Windows 和竞品测量时卸载 V12，V12 测量时停用竞品。无缓冲测试文件应预先准备，避免在同一次启动中通过缓冲方式先读取文件，导致 Windows 已建立数据映射而 V12 旁路。各轮加载前将缓存恢复至等同起点，首轮读耗时只有在起点可证实时才可解释为冷读。

```powershell
python tests/e2e/v12_read_benchmark.py run D:\bench\fixture.bin --label Windows --mode direct --sha256 <预先记录的 SHA256> > windows.json
python tests/e2e/v12_read_benchmark.py run D:\bench\fixture.bin --label V12 --mode direct --sha256 <预先记录的 SHA256> --require-hit > v12.json
python tests/e2e/v12_read_benchmark.py run D:\bench\fixture.bin --label PrimoCache --mode direct --sha256 <预先记录的 SHA256> > primocache.json
python tests/e2e/v12_read_benchmark.py compare windows.json v12.json primocache.json
```

V12 的 `--require-hit` 需要启用遥测，并在同一轮报告驱动实际命中。另用 `--mode buffered` 对照普通缓冲读，并单独记录真实应用启动、内存开销和宿主磁盘读写量。磁盘寿命指标使用同负载的宿主写入量，分别覆盖磁盘 L2、回写及临时文件迁移。功能对比需验证竞品也支持的 RAM 缓存、SSD 二级缓存和延迟写，以及兼容性和故障恢复。当前无 Windows 动态证据或竞品实测成绩。Linux 下 V12 门禁及其反例、PowerShell 语法、WDK 查找逻辑模拟、核心 C 语法和基准报告比对均通过。完整门禁停在需要 Windows 编译产物的 V11 栈帧检查。

---

## §0.4 2026-12-10 交接快照

> **最新状态 = 2026-12-10 23:10**
>
> **V12 minifilter 已能编译、签名、挂载（B0），但 `DriverEntry` 后半段有三处会导致整机挂死，
> 正用 `#if` 逐段排除；V11（卷过滤）已卸载但驱动文件仍在，可随时回滚。**
>
> 关键进展（12-06 当天完成）：
> - **V12 首次编译成功**（13 个源文件全 `[ok]`）
> - **首次签名成功**（`.sys` + `.cat` 均 `Valid`，`signtool verify /pa` 零错误）
> - **首次挂载成功**（`fltmc load exit=0`，5 个实例，altitude 370030，系统正常）
> - **挂死点二分定位**：`PsCreateSystemThread` 已确认是元凶（B1 卡死、关机都关不掉）；
>   `L2Init + PortInit` 组合（B2）也卡，但两者逐行审查都不像阻塞 —— **B2a（仅 L2Init）待测**

---

## §1 当前任务与进度

### 1.1 两条产品线

| | V11（`src/driver`） | V12（`src/minifilter`） |
|---|---|---|
| 形态 | **卷过滤**（`UpperFilters`） | **FltMgr minifilter** |
| 状态 | ✅ **可用，5.54x 实测**（`SyncReadFill=1` + `NO_BUFFERING` 读，64 MB 命中零下盘） | ⚠️ **能编译能挂载，初始化有挂死** |
| 当前部署 | **已卸载**（12-06 17:00），`RAMBlockCache.sys` 仍在 `System32\drivers` | `RAMBlockCacheFlt.sys` 在 `System32\drivers`，服务 `Stopped` |
| 回滚 | `deliverables\RB-deploy-306.cmd` | — |

**V11 与 V12 必须二选一**（重复缓存 + 失效协议不互通）。`RB-install-v12.cmd` 有门禁拦这个。

### 1.2 本轮子任务

| # | 任务 | 状态 | 判据 |
|---|---|---|---|
| 1 | V12 编译 | **done** | `BUILD OK`，产出 `RAMBlockCacheFlt.sys` |
| 2 | V12 签名 | **done** | `signtool verify /pa` 两个文件都过 |
| 3 | 生成 `.cat` | **done** | `Inf2Cat` 产出 1,096 B |
| 4 | 装驱动包 | **done** | `pnputil exit=0`，服务注册成功（`oem27.inf`） |
| 5 | **加载** | **部分完成** | **B0 挂载成功（5 实例 / 370030）**；B1/B2 挂死 |
| 6 | 定位挂死点 | **进行中** | 二分：B0 ✅ / B1 ❌ / B2 ❌ / **B2a 待测** |
| 7 | 加速验证 | **todo** | 普通 `ReadFile` 装/不装 V12 的前后耗时对比 |

---

## §2 下一步（可直接执行）

### 2.1 当前待测版本：B2a

**`DriverEntry` 的三处开关状态**（`src/minifilter/rb_flt_main.c`）：

```
271: #if 1   → RbFltL2Init           开
287: #if 0   → RbFltPortInit         关
303: #if 0   → PsCreateSystemThread  关
```

**产物**（已编译、`.cat` 已按新哈希重生成、未加载）：

| 文件 | 大小 | SHA256 前 16 位 |
|---|---|---|
| `RAMBlockCacheFlt.sys` | **51,712 B** | **`9D2E1571E406CD53`** |
| `ramblockcacheflt.cat` | 1,096 B | `F7C66F60FD1A27F0` |

**第一条命令**（双击，一次 UAC）：

```
.\deliverables\RB-diag-v12.cmd
```

**预期**：banner 显示 `V12 B2a diagnostic -- L2Init only, no port, no thread`；
`fltmc load exit = 0`；`fltmc filters` 出现 `RAMBlockCacheFlt  5  370030`。

**判读**：
- **不卡** ⇒ `L2Init` 干净 ⇒ **`PortInit` 是 B2 挂死元凶**（虽代码看不出）⇒ 单独修 `PortInit`
- **卡死** ⇒ **`L2Init` 是元凶**（2 MB 非分页池分配有问题）⇒ 做「最小化 L2Init」再测

### 2.2 卡死应急

**直接长按电源键硬关机**（已验证：卡死不产生 dump，等待无效）。

### 2.3 若不想再折腾初始化

**用 B0 先做加速验证**（B0 已证明能挂载，核心 `PreRead → FLT_PREOP_COMPLETE` 路径完整）：

```
① 271/287/303 三处全改 #if 0 → 编译 → 签名 → 装 → load
② 用户态读写对比：装/不装 V12，读同一个 >100 MB 文件
```

**不依赖 L2Init / PortInit / 刷脏线程**，直接回答「V12 到底加速不加速」。

---

## §3 已验证的事实

### 3.1 V12 构建与签名（12-06）

| 项 | 值 | 证据来源 |
|---|---|---|
| 编译 | **BUILD OK**，13 源文件全 `[ok]` | `build\build.ps1 -Target minifilter` |
| 完整版 `.sys` | 56,544 B / `392B09CEA52DC298` | `certutil -hashfile` |
| B0 `.sys` | 50,688 B / `91145e6e369fd68a` | 同上 |
| B1 `.sys` | 52,224 B / `9361c7c3…` | 同上 |
| B2 `.sys` | 53,760 B / `99e319cd…` | 同上 |
| **B2a `.sys`** | **51,712 B / `9d2e1571e406cd53`** | 同上 |
| `.cat` | 1,096 B / `F7C66F60FD1A27F0` | `Inf2Cat` |
| 签名状态 | `.sys` = **Valid**，`.cat` = **Valid** | `Get-AuthenticodeSignature` |
| `signtool verify /pa` | **Number of errors: 0** | 脚本输出 |
| 证书 | `CN=RAMBoostFS Root` / thumb `DF1A0ADA2F2CD6E5778EA937C079CB0A035BA431` / `LocalMachine\My` / `NotAfter 2126-10-10` | `Get-ChildItem Cert:\LocalMachine\My` |
| 部署位置 | `C:\Windows\System32\drivers\RAMBlockCacheFlt.sys` | `Test-Path` |
| OEM 包 | `oem27.inf` | `pnputil` 输出 |
| 服务注册 | `Type=2` FSFilter / `Start=3` / `ErrorControl=1` / `Altitude=370030` / `Flags=0` | 注册表 |

### 3.2 二分法实测（每次都是真机）

| 版本 | 内容 | 结果 | 证据 |
|---|---|---|---|
| **B0** | `FltRegisterFilter` + `FltStartFiltering` | ✅ **挂载成功** | `fltmc load exit=0`；`fltmc filters` 显示 `RAMBlockCacheFlt 5 370030`；系统正常 |
| **B1** | B0 + `PsCreateSystemThread` | ❌ **卡死** | 整机无响应，关机都关不掉，只能强断电 |
| **B2** | B0 + `L2Init` + `PortInit` | ❌ **卡死** | 同上 |
| **B2a** | B0 + `L2Init` only | **待测** | — |

**含义**：`FltRegisterFilter` / `FltStartFiltering` / `RbFltInstanceSetup`（5 卷）/ `RbFltOpenLowMemEvent` / `rb_engine_create` **全部干净**。

### 3.3 已排除的嫌疑（逐行审查）

| 嫌疑 | 排除依据 |
|---|---|
| `rb_engine_create` 预分配 2 GB | `cache.c:242` 只分配 `sizeof(rb_engine)` + 6 处锁初始化，`cfg.max_bytes` 只是配置值 |
| `CORE_MALLOC_LOCK` 死锁 | `cache_internal.h:41` 内核态展开为 `ExAllocatePool2`，无全局锁 |
| `RbFltInstanceSetup` | 只做 `FltAllocateContext` + 字段赋值 + `FltSetInstanceContext` |
| `L2Init` 的 2 MB 分配 | `RB_FLT_L2_ENTRY` 仅 32 字节（三个 `ULONG64` + 两个 `ULONG`），`32×65536 = 2 MB` |
| `L2Init` 的文件 IO | `DriverEntry` 传 `ContainerPath = NULL`，`l2.c:144` 立即返回，`ZwCreateFile` 不执行 |
| `PortInit` 三个调用 | `FltBuildDefaultSecurityDescriptor` + `FltCreateCommunicationPort` + `FltFreeSecurityDescriptor`，纯对象操作 |

**所以 B1 的挂死已确认（线程）；B2/B2a 的挂死当前无法用代码解释 —— 这是最大未知。**

---

## §4 本轮发现

### 4.1 上游 V12.2.0 的 8 类臆造/错名 API（已修，标 `[FIX 2026-12-06 338-compile]`）

| # | 上游写的 | 真实名字 | 位置 |
|---|---|---|---|
| 1 | `rb_engine_stats` | `rb_engine_get_stats`（`cache.h:138`） | `main.c:72`、`port.c:62` |
| 2 | `rb_engine_cfg` | `rb_config`（`cache.h:73`） | `main.c:219` |
| 3 | `ecfg.cb_ctx` | `ecfg.user_ctx`（`cache.h:85`） | `main.c:245` |
| 4 | `rb_engine_set_budget` | **不存在** → 改 `rb_engine_flush(eng,1)` | `main.c:74/80`、`port.c:123` |
| 5 | `FLTFL_CALLBACK_DATA_PAGING_IO` | **不存在** → 只判 `IrpFlags` | `io.c:122/300` |
| 6 | `rb_stream_invalidate` | `rb_stream_invalidate_range`（`cache.h:237`） | `io.c:346/383` |
| 7 | `rb_stream_view_begin/end` | `rb_stream_set_view_mutating(s,1/0)`（`cache_read.c:298`） | `ctx.c:296/321` |
| 8 | `RB_VERSION_PACKED` | **不存在** → 手工 `(MAJOR<<24)\|(MINOR<<16)\|(PATCH<<8)` | `port.c:82` |

### 4.2 结构性障碍（已修）

| 问题 | 原因 | 修法 |
|---|---|---|
| `PsTerminateSystemThread` 不可用 | `fltKernel.h → ntifs.h` 定义 `_NTIFS_`，`ntddk.h:21` 整块跳过（连带 `#include <wdm.h>`），该函数只在 `wdm.h` | **删掉**（线程函数返回即退出） |
| `RbFeatOnEvict` 未解析 | `cache.c:628` 空桩带 `!defined(RB_KERNEL_BUILD)` 守卫，minifilter 有此宏 | `rb_flt_main.c` 提供等价空桩 |
| `FLTAPI` 未展开 | `fltUserStructures.h:27` 的 `#if FLT_MGR_BASELINE` 依赖 `NTDDI_VERSION` | manifest 加 **`NTDDI_VERSION=0x0A000008`**（**数值而非宏** —— `sdkddkver.h` 也被 `_NTIFS_` 跳过） |
| **`PortInit` 断开回调双重关闭** | `RbFltPortDisconnect` 调 `FltCloseClientPort`，但这是**客户端**侧 API；服务端回调再关 = UAF | 只清 `g_RbFlt.ClientPort = NULL`（`FIX 2026-12-06 340-portinit`） |

### 4.3 我自己引入的 bug（三次同类）

| bug | 后果 | 教训 |
|---|---|---|
| 改 `set_budget` 时 `Edit` 的 `new_string` **多写一个 `}`** | `ThreadStart` 在 `:94` 提前闭合，`:100` 的 `return;` 落到全局 → `C2059` | **替换「函数体+注释」必须回读确认 `}` 配对**；编译错误位置 ≠ 根因位置 |
| `.cmd` 的 `if defined X set "VAR=a;b"` | 分号被当命令分隔符 → `\Windows` 成独立命令 | `.cmd` 的 `set` 在 `if` 后**不能含分号** |
| `.cmd` 的 `if/else` 块内 `echo` 含裸 `(` `)` | 破坏块括号配对 → 块提前结束，后续语句被当多余词 | **块内 `echo` 一律用 `[` `]`** |

### 4.4 环境侧发现

| 发现 | 说明 |
|---|---|
| **NuGet 的 WDK 包被裁剪** | `.nuget\packages\microsoft.windows.wdk.x64\…\km\` 只有 `fltKernel.h` / `fltsafe.h`，**缺 `fltUserStructures.h`**（全包 0 命中）→ 必须装**完整 WDK** |
| **`Inf2Cat` 只在 `x86` 子目录** | `bin\10.0.26100.0\x86\Inf2Cat.exe`；`x64` 下没有 |
| **`InfVerif` 在此 WDK 不存在** | 全盘 `find` 0 命中（`winget` 版本不含） |
| **`signtool` 不在 PATH** | 必须用绝对路径 `…\x64\signtool.exe` |
| **签名必须提权** | 私钥在 `LocalMachine\My`，非提升进程读不到 → `signtool` 报 "No certificates found"，托管 API 报 "no provider" |
| **`Inf2Cat` 要求 `.sys` 与 `.inf` 同目录** | 否则报 `22.9.1: … .sys … is missing` |
| **本机有 360 的三个 minifilter** | `360AntiSteal 402120` / `360Box64 382310` / `360FsFlt 382300`（R9 场景） |

---

## §5 红线与禁止项

| # | 红线 | 原因 |
|---|---|---|
| **R1** | **不提交 git，除非用户明确说提交** | 用户长期指令 |
| **R2** | **绝不部署未签名 `.sys`** | `BOOT_START` + `UpperFilters` → 0x7B 启动循环 |
| **R3** | 默认直写 `Features\Flags=0` | 数据安全默认值 |
| **R4** | **WBCOAL 不得启用** | 未完成真机验收 |
| **R5** | **L2 与 WBCOAL 不可同时为 1** | 驱动侧强制互斥 |
| **R6** | BlockSize 白名单 `4K/8K/16K/32K/64K`，**131072 永久禁用** | 11-03 事故 |
| **R7** | **没有触发证据不算验证** | 禁止"应该没问题" |
| **R8** | 一次部署**只弹一次 UAC**，只重启一次 | 用户体验 |
| **R9** | **杀软（360）在场不开回写** | I47 双条件 |
| **R10** | 改共享代码前先看调用方，**不扩大范围** | 最小改动 |
| **R11（新）** | **V11 与 V12 必须二选一** | 重复缓存 + 失效协议不互通 |
| **R12（新）** | **`L2Init` / `PortInit` / 刷脏线程未全部修好前，不要同时打开** | 已确认会挂死，必须逐个加回 |
| **R13（新）** | **`.cmd` 块内 `echo` 禁用裸 `(` `)`；块内 `set` 禁用分号** | 已踩 3 次 |

---

## §6 环境与工具链

### 6.1 路径

```
仓库            以 git rev-parse --show-toplevel 的输出为准
构建入口        build\build.ps1（-Target driver|minifilter|core|core-asan|gates|…）
V11 产物        src\driver\x64\Release\RAMBlockCache.sys
V12 产物        src\minifilter\x64\Release\RAMBlockCacheFlt.sys
                + src\minifilter\RAMBlockCacheFlt.sys（Inf2Cat 用副本，必须同步）
                + src\minifilter\ramblockcacheflt.cat
MSVC            C:\Program1\VC\Tools\MSVC\14.44.35207        ← 注意是 Program1
Windows SDK     C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0
完整 WDK        …\Windows Kits\10\Include\10.0.26100.0\km
NuGet WDK       .nuget\packages\microsoft.windows.wdk.x64\10.0.26100.6584\c
signtool        …\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe
Inf2Cat         …\Windows Kits\10\bin\10.0.26100.0\x86\Inf2Cat.exe
pwsh            C:\Program Files\PowerShell\7\pwsh.exe
```

### 6.2 部署脚本（`deliverables\`）

| 脚本 | 用途 |
|---|---|
| **`RB-install-wdk.cmd`** | 装完整 WDK（`winget install Microsoft.WindowsWDK.10.0.26100`，自提权） |
| **`RB-sign-v12.cmd`** | 签 `.sys` + `.cat`（从 `LocalMachine\My` 取私钥，**必须提权**） |
| **`RB-uninstall-v11.cmd`** | 卸 V11（`sc delete` + 从 `UpperFilters` 剥 `RAMBlockCache`，保留 `volsnap`） |
| **`RB-install-v12.cmd`** | 装 V12（三道门禁：V11 已删 / 签名有效 / `testsigning` 开） |
| **`RB-load-v12.cmd`** | 只加载 + 抓错误（五步 + 错误码对照） |
| **`RB-diag-v12.cmd`** | **二分之一轮完整跑**（签名 → `pnputil` → 确认 → `fltmc load` → 抓事件） |
| `RB-deploy-306.cmd` | **回滚装 V11** |

**全部纯 ASCII / CRLF / 块内无裸括号。**

### 6.3 已知坑

| 坑 | 现象 | 处理 |
|---|---|---|
| **`C:\Program1`** | `msvcRoot` 是 `C:\Program1\VC\Tools\MSVC\14.44.35207` | 真实存在的目录，不是笔误 |
| **`PSModulePath` 污染** | `.cmd` 里调 `powershell -Command` 继承 pwsh 7 模块路径，5.1 找不到 `Get-FileHash` | 验证改用 `certutil -hashfile` 或 `signtool verify` |
| **`.cmd` 分号** | `set "VAR=a;b"` 在 `if` 后被当多条命令 | 拆成两个 `set`，或用延迟展开 |
| **`.cmd` 块内括号** | `echo … (x86) …` 在 `if (…)` 块内破坏配对 | 用 `[` `]` 替 |
| **`fltmc filters` 需提权** | 非管理员报 `0x80070005` | 脚本内已提权 |
| **卡死无 dump** | 挂死不触发蓝屏，`Minidump` 无新文件 | 只能强断电 |

### 6.4 轮询与守护

**`o9_watch.ps1`**（在 `C:\Users\Public\o9\`，**不在仓库**）—— 已过期（自动化 `d7ac4ec2-…` 于 `validUntil=2026-11-16` 失效），**当前无人看守**。

---

## §7 未闭环项

### 7.1 阻塞级

| # | 项 | 状态 | 下一条动作 |
|---|---|---|---|
| **1** | **B2a 未测** | **待测** | 跑 `RB-diag-v12.cmd`，看卡不卡 |
| **2** | **`L2Init` / `PortInit` 谁挂死** | **未知** | 靠 B2a 区分 |
| **3** | **刷脏线程挂死根因** | **已确认元凶，未定位到行** | 可疑点：`KeWaitForMultipleObjects(nWaits=3, …, WaitBlockArray=NULL)` —— `NULL` 时 `Count` 上限 `THREAD_WAIT_OBJECTS`（=3），正好卡边界 |

### 7.2 功能级（不阻塞加载）

| # | 项 | 影响 |
|---|---|---|
| 4 | 控制面端口未通（`PortInit` 关） | 用户态 `GET_STATS` / `SET_CONFIG` / `SHRINK` 不可用 |
| 5 | 定时刷脏未通（线程关） | **直写模式下冗余**（`Flags=0` 不产生脏块），`PreFlush` + `InstanceTeardownStart` 仍能刷 |
| 6 | L2 未启用（`ContainerPath=NULL`） | 只在内存建索引，不持久化 |

### 7.3 验证级（从未做过）

| # | 项 | 说明 |
|---|---|---|
| **7** | **V12 是否真能加速普通 `ReadFile`** | **V12 存在的唯一理由，至今零证据** |
| 8 | `FLT_PREOP_COMPLETE` 能否绕过 `Cc` 的 APC 排队边界 | V11 卡在这里（`SyncReadFill=2` 崩 5 轮），V12 的理论优势 |
| 9 | `mmap` / Oplock 交互 | 完全未测 |
| 10 | `.inf` 结构合规性 | `InfVerif` 不可用，只靠 `pnputil` 兜底 |

---

## §8 清理清单（**仅扫描，未删除任何文件**）

### 8.1 `deliverables\` 旧归档（约 **434 MB**）

| 项 | 体积 | 内容 |
|---|---|---|
| `recovery-candidate-2026-10-29/` | **70 MB** | 10-29 恢复候选目录 |
| `recovery-candidate-2026-10-26/` | **70 MB** | 10-26 恢复候选目录 |
| `RAMBlockCache-RecoveryCandidate-2026-10-29.zip` | **64 MB** | 同上，zip |
| `RAMBlockCache-RecoveryCandidate-2026-10-26.zip` | **64 MB** | 同上，zip |
| `recovery-candidate-net10-20261031/` | **63 MB** | 10-31 net10 候选 |
| `RAMBlockCache-RecoveryCandidate-net10-20261031.tar.gz` | **57 MB** | 同上，tar.gz |
| `c-plan-baseline/` | **31 MB** | C 方案基线 |
| `ui-recovery-2026-10-26/` | **9 MB** | 旧 UI 恢复 |
| `RAMBlockCache-V10.4.3-build19-src-2026-11-16.zip` | **6 MB** | 11-16 旧源码快照 |

**判断**：都是 10 月底的恢复候选，`341-handover` 与 `dist\` 已覆盖当前状态。

### 8.2 构建产物（可随时重建）

| 项 | 体积 |
|---|---|
| `src/ui/installer/RAMBlockCache.Setup/obj/` | **123 MB** |
| 各处 `obj/` 合计 | ~130 MB |
| `tests/*/build/` | 待查 |

### 8.3 不建议删

| 项 | 体积 | 原因 |
|---|---|---|
| `src/ui/installer/` | **774 MB** | 含安装器 payload，删了要重新打包 |
| `src/ui/web/` | **521 MB** | 主要是 `node_modules`，删了 `npm install` 可恢复 |
| `.nuget/` | **355 MB** | 构建依赖，删了要重新还原 |

**注意**：`src/ui/installer/…/Assets/payload/RAMBlockCache.sys` 是 **11-10 陈旧件**
（186,080 B / `66d37ada…`），**重新打包会装回旧驱动** —— 已知隐患（见 `337`）。

### 8.4 状态

**本节只是扫描结果。按 `personal_files_safety` 要求，未执行任何删除操作，等待用户逐项确认。**
