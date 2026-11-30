# HANDOVER-CURRENT — 活交接（任何时刻都是当前真相）

> 本文件是**活文件**：每完成一个可验证步骤就原地更新，不攒到最后。
> 上下文被压缩时，接手人只读本文件 + `AGENTS.md` 即可继续，无需历史对话。
>
> ---
>
> ## 🟢 11-30 01:1x —— Setup **重新打包+签名完成**（修 2 缺陷 + 加 payload 签名闸）；`e5376f50…` / 279,057,752 B / **Valid**
>
> **交付物**：`dist\RAMBlockCache-Setup.exe`
> - **279,057,752 B** / sha256 **`e5376f50b08f383eb5df60e4d135cf4bfaf2d0e7cb966be1358ec25fd3039764`**
> - 签名 **Valid** / `CN=RAMBoostFS Root`（自签测试链，证书至 2126；无时间戳）
> - 内置驱动 `82b2a89b…` / 210,248 B（与 `dist`/`System32` 部署锚点一致，未被污染）
> - payload 四件全部 **Valid**：`ramboostsetup` 187,104 / `ramboostctl` 214,752 /
>   `rbfeatctl` 163,040 / `RAMBlockCache.sys` 210,248
>
> ### 修掉的两个缺陷（用户点名）
> **① GUI 预检不查 Secure Boot**（用户只看到「引擎退出码 1」）
> `InstallerViewModel.cs` precheck 新增第 ④ 项：读
> `HKLM\SYSTEM\CurrentControlSet\Control\SecureBoot\State\UEFISecureBootEnabled`，为 1 直接判
> 「环境检查未通过」+ BIOS 关闭指引，**在安装开始前拦截**（依据 `ramboostsetup.c:439` 会 abort 并
> return 1）。同时修掉误导文案：原 `FixSteps` 无论何因都写「请清理目标盘空间」→ 改为按项提示。
>
> **② 引擎版本串硬编码 `V10.2`**
> `ramboostsetup.c:49` 加 `#include "../common/version.h"`（**不动 manifest**，避开 Gate16），
> `:979` 改为 `%hs (machine %hs)` ← `RB_RELEASE_STRING` / `RB_VERSION_STRING`
> ⇒ 打印 `== RAMBlockCache installer V10.5.0 Build 19 (machine 10.4.1.19) ==`。
> 二进制验证：`V10.2` 计数 **0**，`installer %hs` 计数 1。
>
> ### 加的一道闸（防再犯）
> `build_setup.ps1` 新增 **payload 签名闸**：刷新 payload 后、publish 前逐个校验 `.exe/.sys` 的
> Authenticode 状态，任一非 Valid 即 `throw` 并提示正确顺序；逃生口 `-AllowUnsignedPayload`（大声告警）。
> **起因**：11-29 首版包（`f836dca4…`）内嵌的 `ramboostsetup.exe` 是 **184,832 B / NotSigned** ——
> 我先打包后签名，payload 抓到未签名引擎。**这是同一顺序错误第二次发生**（上一轮刚总结过）。
> 本次输出：`[ok] payload signature gate: 4 binaries all Valid`。
>
> ### 顺序（写死，别再犯）
> **编译 → 签用户态 exe → build_setup（payload 取已签件）→ 签 Setup 外壳**
>
> ### 验证
> `src\setup` 与 `payload` 引擎哈希一致 `b4066af6…`；C# `dotnet build` 0 警告 0 错误；
> C `build.ps1 -Target setup` BUILD OK；**全门禁 ALL GATES PASS**；`README.md:16` 锚点已同步。
> 提交 `cef1420` 已推 `origin/main`，local==remote、工作树 0 项。
>
> ### 给目标机（安装失败那台）的处置
> 用**这个新包**重装。若仍失败，跑的诊断包 `deliverables\RB-install-diag.cmd`（+同目录 `.ps1`）
> 会直接给出 Secure Boot / testsigning / 360 / 残留服务 / setup 日志尾部的判定。
> 新版 GUI 预检现在会**在安装前**拦下 Secure Boot 场景。
>
> ---
>
> ## 🟢 11-29 01:2x —— Setup 流程审计完成：唯一遗漏已修；**1 个提交待推送**（网络 502）
>
> **审计结论**：Setup 打包/安装链完整、无阻断问题。逐项实测通过：13 嵌入资源齐全、
> Gate11 PASS、payload 驱动 `82b2a89b…` = README 渲染值 = 部署锚点、看门脚本与回滚件
> 与仓库逐字节一致、根证书自动导入（`:381` 验签失败重试）、testsigning 自动开启+3 次重试、
> 重启由用户点按钮（R8）、INF 明确"不可安装"防绕过验签、src 与 payload 的 exe 哈希一致
> （签名幂等，第二次签不累积）、Setup 内嵌版本 `10.4.1.19` 正确。
>
> **唯一遗漏 = `sign_all.cmd` 版本号打印 bug（已修，本地提交 `e84f546` 待推送）**
> 根因：`findstr /b "#define RB_VERSION_MAJOR "` 在 `for /f ('...')` 内**尾空格被二次解析破坏**，
> 四个变量全取到 `version.h:25` 的 `RB_WSTR(RB_STR(RB_VERSION_MAJOR))`，打印成
> `RB_WSTR(...)`×4。用真实 cmd 探针复现（四个变量全同值）后才定位，非猜测。
> 修法：改 `findstr /r /c:"^#define RB_VERSION_MAJOR [0-9][0-9]*"`（`/c:` 保护空格 + 数字锚定）。
> 逐字探针验证 `10.4.1.19 / PASS`；`check_ps_syntax` `cmd_files=56 fail=0`。
> **影响仅限打印**，签名/哈希/安装链均不受影响。
>
> **待办（下次会话第一件事）**：网络恢复后 `git push origin main` 推送 `e84f546`。
> 当前 local `e84f546` / `ahead/behind=0 1`。推送失败是沙箱代理 `127.0.0.1:55538`
> 返回 502 / schannel 断连，**非代码问题**，已重试 2 次不再重试。
>
> ---
>
> ## 🟢 11-29 01:1x —— Setup 安装包**已打包 + 已签名 + 已推送**（交付可分发件）
>
> **交付物**：`dist\RAMBlockCache-Setup.exe`
> - **279,053,656 B** / sha256 `5176ad06ad22f48539f6b2e49dcc7ffebfb9995daf45b2f86dc73b84e32cab5c`
> - 签名 **Valid** / `CN=RAMBoostFS Root, O=RAMBoostFS, C=CN`；self-contained（.NET 8 运行时内嵌）、
>   Node 27 便携版内嵌，双击即装
> - **内置驱动 = `82b2a89b…`**（与 `dist`/`System32` 部署锚点一致）；G8 新鲜度闸 PASS
>   （dist sys `11-22 02:46Z` > 最新源码 `rblog.c 11-21 15:11Z`）—— 未用 `-AllowStaleSys`
>
> ### 打包/签名链修掉的三个真缺陷（都在 `src\sign_all.cmd` + `build_setup.ps1`）
> 1. **`build_setup.ps1:235` 锚点正则只认双引号**，而 `deploy.ps1:42` 用单引号写 hash ⇒ 匹配为空 ⇒
>    首次打包在渲染 README 时失败。已改 `['"]?` 兼容两种引号。我自己写错过两次 PS 字符串转义
>    （ParseFile 2→5 error），最终用单引号 PS 串规避歧义。
> 2. **`sign_all.cmd:53` INSTALLER 路径** `%ROOT%dist\...`（ROOT=`src\`）⇒ 永远 skip；
>    改为 `%ROOT%\..\dist\...`。
> 3. **`sign_all.cmd:73` verify 用 `/all`** ⇒ 自签根 "root not trusted" **假阴性**；
>    改为 `/pa`（与 `sign_driver.ps1:289` 成功范式一致）。实测 `/pa` 同件 `Verified:1 / rc=0`。
>    另修 controller 路径 `net8.0-windows\publish` → `net10.0-windows\win-x64\publish`。
> 修复后一次 UAC 六目标全签、`SIGN_ALL_DONE`、零 skip。
>
> ### 顺序教训（重要）
> 必须 **签用户态 exe → 重新打包（payload 取已签名件）→ 签 Setup 外壳**。
> 我第一次先打包后签名 ⇒ Setup 内嵌的是未签名 exe；重打包后 payload 四组件（驱动/两 CLI/setup engine）
> 签名全 **Valid**，且内置驱动哈希未被签名外壳污染。
>
> ### 签名产物（全 Valid）
> driver `.sys` / controller / `ramboostctl` / `rbfeatctl` / `ramboostsetup` / `Setup.exe`。
> `README.md:16` Setup 哈希锚点 `bba5b573…` → `5176ad06…`（此前门禁精确抓到漂移）。
>
> ### 提交
> `b7a6131`（build 正则修复）→ `1dde2dd`（交接收尾段）→ `9ab8279`（打包签名交付），
> 均已推 `origin/main`，local==remote、工作树 0 项。全门禁 `ALL GATES PASS`。
>
> ### 尚未做（待用户）
> 双击 `RB-7f-cleanup.cmd` 恢复测试态（detach D + FilterArmed=0）——与打包交付无关，独立待办。
>
> ---
>
> ## 🟢 11-28 23:3x —— 收尾完成（推送 + 巡检续期 + 收尾脚本就位）；待用户双击执行收尾
>
> ### 已做（我独立完成）
> 1. **提交推送**：`c078b26` `test(0x7f): 提权观测 + 首次有效低 IO 负载（未复现）+ 收尾脚本`
>    → `origin/main`，local==remote、`ahead/behind=0 0`、工作树 clean。7 文件 / +611 −3。
> 2. **巡检续期**：自动化 `d7ac4ec2-…` 的 `validUntil` 从 `2026-11-16` 续到 **2026-12-12**，
>    每日 09:30，`nextRunAt` 已排。prompt 加 `-ZeroAttachedExpected` 与状态说明。
> 3. **巡检脚本加反向门**（**在 `C:\Users\Public\o9\o9_watch.ps1`，不在仓库、无法提交**）：
>    新增 `[switch]$ZeroAttachedExpected`；开启时判据改为 `att.Count -eq 0`（零附加才 PASS，
>    **任何卷 attach 反而 FAIL**=配置漂移反向门）。**默认语义完全不变**（开关关闭时与原版逐字一致）。
>    sha256 `af54061e…` → **`79f9e3e65a9a5d8a0173ffe23c885b1244e765cfb4b452698029240ac7ba65a5`**
>    （13,832 B）。离线正反例 **6/6** 通过；真实巡检实测反向门有牙（D attached 时 `[FAIL] F/D attached`，
>    `RESULT: FAIL=3`）。**改动理由**：测试后须恢复部署默认（AutoAttach=0 / ResumeLetters 空 / 零卷加速），
>    而旧判据硬期望 D attached ⇒ 会永久假红。
> 4. **收尾脚本就绪**（**未执行**）：`deliverables/RB-7f-cleanup.ps1` + `.cmd` —
>    detach D + `FilterArmed` 恢复 0，幂等、fail-closed；非提权 `-NoElevate` 实测 **exit 4 且注册表未动**。
>    已提交推送。
>
> ### 需要用户双击（唯一剩余动作）
> `deliverables\RB-7f-cleanup.cmd` → 一次 UAC → 预期 `[PASS] test-state restored`：
> `D:` 不再 attached、`FilterArmed=0`、`DeploySeq/Ack` 仍 62/62、Flags/WriteBack 不变。
> **跑完再跑一次巡检**（`o9_watch.ps1 -ZeroAttachedExpected`）应为 `FAIL=0` —— 这是收尾成功的闭环证据。
>
> ### 一处自我更正（重要）
> 我之前多次说「安装器 payload 是 11-10 旧件，重新打包会装回旧驱动」—— **错**。
> `build_setup.ps1:131` 在打包时**自动从 `dist\RAMBlockCache.sys` 复制**到 payload，且有 G8 防陈旧闸
> （`:183-192`，dist sys 必须不早于源码）。目录里 186,080 B / `66d37ada…` 是上次打包的**残留产物**，
> **不是构建输入**；`payload/` 被 `.gitignore:74` 排除、本就不入库。走 `build_setup.ps1` 打包会自动刷新。
> 属「结论碰巧对、理由错」型缺陷，已更正，未擅自改该目录。
>
> ---
>
> ## 🟢 11-28 23:1x —— **`0x7F` 首次有效测试完成**：attach 生效、`P4=100%`、`crash=False`（未复现，非已修复）
>
> **结论**：第二次负载（23:08:20）**第一次真正走到了被测路径**。`P4=PASS` 且 `crash=False`。
> `rc=3` 仅因 `P5=False` = 武装 FilterArmed=1 与判据要求 0 的**预期冲突**，非缺陷。
>
> ### 有效性的硬证据（逐条读日志 `RB-write-load_20261128_230820.log`）
> | 判据 | 实测 | 证据 |
> |---|---|---|
> | attach 成功 | `D: attached=1(热开关) bound=1(已绑定) ... writeMode=跟随全局(2)` | `:178` |
> | D 进数据路径 | `D: accelerated (none)`（首跑是 `bypass (user-disabled)`） | `:286` vs 首跑 `:272` |
> | **P4 流量穿过过滤器** | `dWrite=0.50 GB vs expected 0.50 GB (ratio 100%)`，写请求 `4→644`（delta 640），两轮各 100% | `:491/:497/:498` |
> | P1/P2/P3 | 全 PASS：无新 dump、VDL 逐轮断言、簇释放 | TERMINAL |
> | 崩溃 | dump 5 份未变、boot 未变、`1001/41/6008`=0、驱动 Running | 当场复核 |
>
> **口径**：可写「**Verifier 全开 + 低 IO（128 MB×2）+ D 已 attach 且写流量 100% 穿过过滤器的条件下，
> 未复现 0x7F**」。**不得**写「0x7F 已修复」—— 原始触发负载（删 901 MB + 同量级复制×2 轮写）仍未跑。
>
> ### 又抓到并修掉一个判据假阳性（重要）
> `ATTACH-FIRST` 的回读 `vols` 输出在 23:08 那次是**空的**（CLI 瞬时失败），
> 而旧判据 `if ($dLine -match 'bypass')` 对空字符串不匹配 ⇒ **假放行**。
> 本次结果碰巧对（P4 独立证明流量），但判据本身有洞。
> 已改为：用 attach 命令**自带输出**（`D: attached=1 ... bound=1`）判定，要求
> `attached=1 AND bound=1 AND not bypass`，**空/bypass/未绑定全 fail-closed**。
> 离线单测 5/5 通过（含 23:08 空输出反例）；`ParseFile` 0 error、门禁 `fail=0`。
> **教训**：回读判据必须把「空结果」也判失败，否则「没读到」会被当成「没问题」—— 与
> 「空匹配集不得判 PASS」同源。
>
> ### 遗留状态（需收拾）
> - `FilterArmed=1`（测试武装态，常态应为 0）—— 需评估恢复。
> - `ResumeLetters=D`（attach 副作用）—— 测试后可在提权下 `ramboostctl detach D` 恢复。
> - 未提交、未重启、未改 Flags/Verifier/UpperFilters。
>
> ---
>
> ## 🟢 11-28 23:0x —— 修正方案已就位（`-AttachFirst`）：attach D 后再跑，**未执行**（本节已被上方 23:1x 取代）
>
> 用户拍板「要，继续」。已在提权会话内、`-ArmFirst` 之后、负载之前插入 **`ramboostctl attach D read=1 write=1 wm=2`**
> + 回读 `vols` 确认 D 不再 bypass（否则 `Fail-Early`）。启动器已把 `-AttachFirst` 传进去。
>
> | 文件 | 状态 |
> |---|---|
> | `RB-write-load.ps1` | 加 `-AttachFirst`（90,176 B / BOM+CRLF / `ParseFile` 0 error） |
> | `RB-7f-armed-load.cmd` | 传 `-AttachFirst` + 更新说明（4,952 B / ASCII 无 BOM / sha256 `a112f68c…`） |
>
> **验证**：`ParseFile` 0 error、`check_ps_syntax` `cmd_files=55 fail=0`、DryRun 三开关正确、
> .cmd 无括号地雷。又一次踩到同样的坑：`$ArmFirst` 行末无逗号直接插 `$AttachFirst` ⇒ 2 error，已修。
>
> **关键**：这次 D 会真正进数据路径，`P4` 才有判据意义，0x7F 路径才被走到。
> `attach` 副作用 = 写 `ResumeLetters`（测试后可 `detach D` 恢复）。**未采用 `AutoAttach=1`**（R10）。
> `FilterArmed` 现为 **1**（首跑遗留的武装态），跑完后需评估恢复 0。
>
> 双击 `deliverables\RB-7f-armed-load.cmd` → UAC → 回传日志的
> `ATTACH-FIRST` / `TERMINAL` 行。**若仍 `D: bypass` = fail-closed，不会白跑。**
>
> ---
>
> ## 🟢 11-28 22:4x —— `0x7F` 负载**首跑无效**：D: 全程 bypass（未 attach），P4/P5 FAIL 是判据前提不成立，**不是驱动缺陷、也不是「未复现」**
>
> **一句话结论**：负载跑完 `crash=False`，但 **`P4=FAIL` / `P5=FAIL` / `rc=3`**。逐行读日志后确认：
> **测试期间 D: 的状态一直是 `bypass (user-disabled)`**，写流量根本没进驱动数据路径 ⇒
> **0x7F 的被测路径从未执行**。所以这次**连「未复现」都不配称**，只能叫「**没测到**」（R7）。
> 这个判断来自日志 `:265-272 / :326-334 / :402-410` 的 `rbfeatctl vols` 三次快照，不是推断。
>
> ### 完整因果链（逐环有证据）
> | 环节 | 证据 |
> |---|---|
> | `AutoAttach=0` 且 `ResumeLetters=`（空） | 注册表当场实测 ⇒ 开机无任何卷自动 attach |
> | attach 只有两条路 | `rbattach.c:683-687`：`AutoAttach=1` 全挂 / `ResumeOnBoot=1`+`ResumeLetters` 非空 恢复。当前两条都不成立 |
> | 8 卷全部 bypass | 日志三次 `vols` 快照：`C:` = system-volume-default-excluded，其余（含 **D:**）= `user-disabled` |
> | `user-disabled` 实为 `!IsAttached` | `rbfeat.c:960-961`：`else if (!e->IsAttached) { state=0; reason=2; }` —— **标签误导**，不是「用户手动关闭」 |
> | 写计数恒 0 | pre/post 写请求 / 写字节 全 `0.00 GB`，`dWrite=0` ⇒ `P4=FAIL`（`rbfeat.c:919` 的无条件 miss 计数同样没动） |
> | 无崩溃 | dump 5 份未变、`1001/41/6008`=0、boot 未变 ⇒ **此次无害**，但也没测到 |
>
> ### P5=FAIL 是保护动作与判据的冲突（不是缺陷）
> P5 判据要求 `FilterArmed=0`；`-ArmFirst` 故意写成了 **1**（日志 `:173` `FilterArmed 0 -> 1`）。
> ⇒ P5=False 是**预期内冲突**。当前 `FilterArmed=1`（武装态保留），需事后评估是否恢复 0。
>
> ### 这次做对了什么
> - **P1/P2/P3 全 PASS**：写/复制/删除/整卷 flush 的字节确实到了卷（VDL 断言）、簇确实释放、
>   `fsutil volume flush D:` 成功 —— 低 IO 负载本身执行正确。
> - **武装生效**：`ARM-FIRST FilterArmed 0 -> 1`；Seq/Ack 仍 62/62，BootFailCount=0。
> - 零配置面漂移（除武装一项）、零 dump、未重启、未提交。
>
> ### 修正方案（需用户拍板，未执行）
> 在提权会话内、负载前加一步 **`ramboostctl attach D read=1 write=1 wm=2`**（运行时附加、免重启、
> 默认直写）。理由：让 D 真正进数据路径，P4 才有判据意义，0x7F 路径才被走到。
> **不采用 `AutoAttach=1`**（会挂全部卷，违反 R10 最小变更）。
> attach 副作用 = 写入 `ResumeLetters`（记为上次加速卷），测试后可 `detach D` 恢复。
>
> ---
>
> ## 🟢 11-28 22:3x —— `0x7F` 低 IO 负载方案已就位（未执行）；武装保护 + 128 MB×2 轮（本节已被上方 22:4x 结果取代，保留供追溯）
>
> **一句话状态**：用户拍板跑 `0x7F` 长时负载但**控制硬盘 IO 量**，并选「先设保护」。已备好
> `deliverables/RB-7f-armed-load.cmd`（双击 → 一次 UAC）+ `RB-write-load.ps1` 的 `-ArmFirst`
> 开关。**尚未执行、尚未武装、尚未写盘**。等用户双击。
>
> ### 为什么必须「先武装」（关键风险，已推演验证）
> 当前 `FilterArmed=0` 且 `DeploySeq==DeployAck==62` = **已确认健康态**。蓝屏后：
> - `boot_guard.ps1:48-49`：armed=0 + seq==ack ⇒ **不剥 UpperFilters**
> - `rbdriver.c:438` self-disable 需 armed=1 ⇒ **不触发**
> - ⇒ 驱动原样重载，**可能连续蓝屏**（裸奔）。
>
> 推演两种情形（崩溃后 healthy=0/ticket=0/clean=0）：
> ```
> armed=0: driver fails+1, self_disable=0, boot_guard=no-strip   ← 危险
> armed=1: driver fails+1, self_disable=1, boot_guard=STRIP      ← 双保险
> ```
> `-ArmFirst` **只写 `FilterArmed=1` 一项**，不碰 Seq/Ack/FailCount/Flags/Verifier/UpperFilters
> ⇒ 变更面最小；崩一次即 self-disable + 剥过滤器，不会启动循环。
>
> ### IO 预算（用户指定「控制读写量」）
> 默认 900 MB×2（≈3.6 GB）→ 本方案 **128 MB×2 轮，峰值 256 MB 在盘，约 512 MB 写入**。
> 保留 write/copy/delete/整卷 flush **全部元数据 churn**（0x7F 触发靠操作类型不是字节数）。
>
> ### 交付物与验证（全部实跑）
> | 文件 | 状态 |
> |---|---|
> | `deliverables/RB-write-load.ps1` | 加 `-ArmFirst`（+20 行 / 88,599 B / BOM+CRLF 保留 / sha256 `5ee9192c…`） |
> | `deliverables/RB-7f-armed-load.cmd` | 新建（4,548 B / ASCII 无 BOM / 92 CRLF / sha256 `903b00c2…`） |
> - `[Parser]::ParseFile` = **0 error**；`check_ps_syntax` `cmd_files` 54→**55**、`fail=0` ✅
> - **DryRun 正反例**：`-DryRun -ArmFirst -SizeMB 128` 打印正确 PLAN、`FilterArmed` 保持 0 ✅
> - **反例 fail-closed**：`-ArmFirst -NoElevate`（非提权）⇒ `[ABORT]` / **rc=4** / 未写 FilterArmed ✅
> - **启动器逐字探针**：同目录实跑完整控制流、rc 正确传播、**无括号语法错** ✅
> - 编码Hook教训复现：param 块行尾注释后插新参数缺逗号 ⇒ 首次 ParseFile 2 error，
>   已改为注释上移 + `$NoElevate,`。**门禁绿 ≠ 能跑**，这次靠 ParseFile 抓出来。
>
> ### 执行与判读
> 双击 `deliverables\RB-7f-armed-load.cmd` → UAC 一次 → 回报终端输出 + durable log
> （`%TEMP%\RB-write-load_*.log` 的 `TERMINAL`/`RUNABORTED`/`ARM-FIRST` 行）。
> 退出码 `0=PASS / 5=INCONCLUSIVE / 3=FAIL / 4=RUNABORTED / 1=UAC拒绝`。
> **崩溃后不要反复重启**，取 dump 后 WinRE 跑 `src\scripts\offline_rollback.cmd`。
> `PASS` 只证明「该低 IO 负载形状下未复现」，**不是**「0x7F 已修复」。
>
> ### 下一步
> 1. 用户双击执行 → 回传日志 → 判读。
> 2. 事后评估是否恢复 `FilterArmed=0`（测试态武装不是常态）。
> 3. 另两项待拍板：刷新安装器 payload（11-10 旧件）、重建 09:30 巡检（已过期 12 天）。
>
> ---
>
> ## 🟢 11-28 22:0x —— 提权观测完成：`PASS=15 / FAIL=0 / NO-CHANNEL=7`（两项权限型 NO-CHANNEL 已消除）
>
> **一句话状态**：双击提权启动器 `deliverables/RB-b2-observe-elevated.cmd`（一次 UAC）跑通观测脚本，
> 结果 **`PASS=15 / FAIL=0 / NO-CHANNEL=7`**（`RB-b2-postboot-20261128-220600.txt`）。
> 与我独立复核的逐条计数一致（自己数报告行：`[PASS]`15 / `[FAIL]`0 / `[NO-CHANNEL]`7）。
> **零配置变更、未动 `Flags`、未重启、未重签、未部署、未提交**。
>
> ### 本次提权真正消掉的两项（都是纯权限问题，不是功能问题）
> | 项 | 非提权（11-22） | 提权（11-28） | 判据依据 |
> |---|---|---|---|
> | `B-6` 上次退出非异常 | NO-CHANNEL（`ramboostctl status` 返 `0x5`） | **PASS**：未出现安全模式提示 | `ramboostctl status` 退出码 **0** |
> | `R-1b` 驱动内存特性位为 0 | NO-CHANNEL（`rbfeatctl stats` 打不开设备） | **PASS**：`flags=0x0` | `rbfeatctl stats` 退出码 **0** |
>
> **关键**：`R-1b` 读的是**驱动内存里的 flags**（`stats` 输出 `flags=0x0`），不是注册表副本 —— 这是比 `R-1` 更硬的一层证据，两者独立且一致。
>
> ### 环境基线（11-28 21:39 引导，非 11-22 那次）
> `DeploySeq=62 / DeployAck=62` / `BootFailCount=0` / `LastBootHealthy=1` / `FilterArmed=0` / `BootReachedUser=1` /
> `Features\Flags=0` / `WriteBack=0` / `CachePagingIo=0` / `BlockSize=4096` / `UpperFilters=volsnap, RAMBlockCache` /
> 附加卷数 **8** / Verifier `1182139` 在岗 / 本次引导新增 dmp **0**、`1001/41/6008` **0 条**。
> `BootSeq` 仍 **15**（不可作判据，见下方说明）。
>
> ### 剩余 7 项 NO-CHANNEL 的性质（全部"无观测通道"，开 Flags 也解不了）
> `P0-1` / `P0-5` / `P0-6` / `P1-1` / `P1-2` / `P1-3` / `P2-6t`。
> 其中只有 `P0-6`/`P1-1` 与 `Flags` 有关（且开了也不构成验证）；其余 5 项缺的是用户态出口或主机侧负载。
> **一项都不构成通过** —— 报告末尾 R7 口径原文照录。
>
> ### 独立复核抓到的一次自己的假反例（留档，别重犯）
> 我用粗扫复核 `P2-6`（rblog 锁区间无变长拷贝）时，在 `rblog.c` 命中 4 处 `RtlStringCchCopyW`，
> 一度以为脚本的 PASS 是假阳性。逐行读源码后确认**我错了**：`:43`/`:63`/`:125` 三处在**注释**里
> （描述"原实现"），`:51` 在**锁外**（真 `KeAcquireSpinLock` 在 `:55`），锁区间 `:55-69` 内只有 `:67`
> 的 `RtlCopyMemory` 定长搬运。**脚本的 PASS 成立，我的反例是伪反例**。
> 教训：扫描"锁区间"这类区间判据时，**注释里的关键字会造成假命中**，必须先剔注释再判 —— 与
> `check_sup01_tables.py`、`^\s*\|` 那两条同源。**伪反例不得写进缺陷台账**。
>
> ### 启动器验证（两个分支都实跑，非声明）
> `RB-b2-observe-elevated.cmd`（2,132 B / ASCII 无 BOM / 49 CRLF / sha256 `3439876f…`）：
> - 编码门禁 `check_ps_syntax`：`cmd_files` 53→54、`fail=0` ✅
> - 非提权分支：逐字探针实跑 → `NOT ELEVATED` + `exit /b 0`、**未继续跑观测脚本** ✅
> - 提权分支：forcing-gate 探针实跑 → 正确调用观测脚本、`-NoReport` 生效、**无新报告落盘** ✅
> - **修掉一个真 bug**：初版 `echo ... (one prompt) ...` 位于 `if (...)` 块内，cmd 解析括号报
>   「此时不应有 ...。」`rc=255`，非提权分支根本走不到 UAC。三处带括号 echo 已全改为无括号文本。
>   `check_ps_syntax` 只查编码/BOM，**不查这类 cmd 语法**，门禁绿 ≠ 能跑。
>
> ### 下一步（按建议顺序，均需用户拍板）
> 1. **`0x7F` 长时密集写负载观测** —— 唯一判定路径；原始触发负载（删除 901 MB + 同量级复制 ×2 轮）从未跑过。
> 2. **刷新安装器 payload**：`src/ui/installer/.../Assets/payload/RAMBlockCache.sys` 仍是 11-10 旧件
>    （186,080 B / `66d37ada…`），`dist` 是 210,248 B / `82b2a89b…` ⇒ **重新打包会装回旧驱动**。
> 3. **重建观察期巡检**：旧自动化 `validUntil=2026-11-16` 已过 12 天，现无人看守。
>
> `0x7F` 口径仍为**「未复现」**，不是「已修复」。
>
> ---
>
> ## 🟡 11-24 22:3x —— 全量代码 + 交接册 **已推送**；50 小时长时观测**零崩溃**；9 项 NO-CHANNEL 归因已更正（本节已被上方 11-28 取代，保留供追溯）
>
> **一句话状态**：本批已 `commit` 并推送到 `origin/main`。部署件 `82b2a89b…` / 210,248 B 在本次引导已连续跑 **50.2 小时**（`2026-11-22 14:20:54` 起，**零重启**），**新增 minidump = 0**、`1001/41/6008` = 0 条。**`0x7F` 仍是「未复现」**。九项 NO-CHANNEL 的归因已逐项更正：**只有 2 项与 `Flags` 有关**（`P0-6`/`P1-1`），其余 7 项缺的是用户态出口或主机侧负载，不是配置开关。
>
> **本轮的快照交接册 = `deliverables/306-handover-2026-11-24.md`**（接手先读它，再回到本文）。R1「只 add 不 commit」已被用户本轮指令显式覆盖。
>
> ### 长时观测（本文件新增，之前没有这一项）
> | 项 | 实测 |
> |---|---|
> | 本次引导 | `2026-11-22T14:20:54+08:00` |
> | 写作时 uptime | **2 天 8 小时 11 分**（50.2 h） |
> | 新增 minidump | **0**（最近一份仍 `2026-11-20 01:47:59`，属修复前） |
> | `1001`/`41`/`6008` | **0 条** |
> | System Error/Critical | 8 条，全为第三方（`PRI-Driver`×3 / `RacMan`×3 / `Downloaded Maps Manager` / Firewall），**无一条指向本驱动** |
> | `MEMORY.DMP` | 2.97 GB，mtime `2026-11-20 01:47:40` ⇒ **历史遗留**，非本次引导 |
>
> **能说**：「Verifier 全开下新镜像连续 50 小时未复现 `0x7F`」。**不能说**：「`0x7F` 已修复」—— 原始触发负载（删除 901 MB + 同量级复制 ×2 轮）这 50 小时没跑过。
>
> ### 三处旧说法被推翻（含我自己说错的两句）
> 1. **「开 `Flags` 位让 9 项 NO-CHANNEL 变可测」—— 错。** 逐项对位后只有 `P0-6`（需 `HOT`）与 `P1-1`（需 `THERMAL`）与 `Flags` 有关，其余 7 项无关；且开位会把 `R-1b`（判据就是 `flags=0`）从 NO-CHANNEL 推成 **FAIL**，净收益为负。
> 2. **「开位需要又一次重启」—— 错。** `rbfeatctl flags on <NAME>` 写完注册表自己发 `RB2_IOCTL_REFRESH`（`rbfeatctl.c:295-298`），`REFRESH` 只做 `Rb2ReloadFlags + RbL2LazyOpen`、**不重启 tick**（`rbfeat.c:792`/`:858`）⇒ `HOT`/`THERMAL`/`ETW`/`PREFETCH` 是**纯热载**。前提是管理员（`OpenDev` 对普通用户返 `0x5`）。
> 3. **「09:30 巡检会报红」—— 顾虑已失效。** 巡检脚本真实位置 `C:\Users\Public\o9\o9_watch.ps1`（12,910 B / mtime 11-13 11:38 / `af54061e…`），判据 `:117-119` 是硬门禁（`watch-20261115-094106.txt:9` 实证 `[FAIL] Features Flags=0 -> Flags=4`）；但自动化 `d7ac4ec2-…` 的 `validUntil=2026-11-16` 已过，`watch\` 末条产物停在 `watch-20261115-094106.txt` ⇒ **已自然停止**。代价换位：**现在没有任何自动巡检在看着这台机器**。
>
> ### 另两条新查实
> - **`MEMGUARD` 是假成功入口**：`rbfeat.c:595-598` 无条件剥离 `RB2F_MEMGUARD`（零消费），但 `rbfeatctl flags on MEMGUARD` **照样返回 0**。判据只能用 `stats` 回读 `flags`。
> - **安装器 payload 是陈旧件**：`src/ui/installer/RAMBlockCache.Setup/Assets/payload/RAMBlockCache.sys` = 186,080 B / `66d37ada…` / mtime **11-10 13:49**，而 `dist` = 210,248 B / `82b2a89b…` / 11-22 10:46。⇒ **用 Setup 重新打包会装回 11-10 的旧驱动**。该文件未被 git 跟踪。
>
> ### 待拍板（按建议顺序）
> 1. **管理员重跑观测脚本**（一次 UAC、零配置、不重启）⇒ `B-6`/`R-1b` 变有判据，`PASS` 13→15。**当前还没有提权启动器，需新写一个自提权 `.cmd`。**
> 2. **写只读盘温探针**（同 `IOCTL_STORAGE_QUERY_PROPERTY` + 同 GUID）—— `P1-1` 可不可测**仍未定**：`Get-StorageReliabilityCounter` 两盘全空、`ATAPISmartData` 拒绝访问，但驱动走的是另一条路径，**空结果不得判「不可测」**。
> 3. **重建观察期巡检**（旧的已过期 6 天，现在无人看守）。
> 4. **刷新安装器 payload**，否则安装包装回旧件。
> 5. **`0x7F` 长时密集写负载观测** —— 这是 `0x7F` 判定的唯一路径。
>
> ### 红线复核（当初实测，全守住）
> `Features\Flags=0`（真实路径）/ `WriteBack=0` / `CachePagingIo=0` / `BlockSize=4096` / `UpperFilters = volsnap, RAMBlockCache` / Verifier `1182139` 在岗。**未改配置、未重签、未再部署、未重启**。
>
> ---
>
> ## 🟡 11-22 14:3x —— batch-2 **重启完成**：新镜像已进内核并跑通宽限，`OVERALL: PARTIAL(9 NO-CHANNEL)` / **FAIL=0**（本节已被上方 11-24 取代，保留供追溯）

> **一句话状态**：本批首次引导**成功**。A 级判据 4/4 全过，`BootFailCount=0`，无新 dump，Verifier 无违规。**`0x7F` 口径仍是「未复现」，不是「已修复」** —— 本批含 `rbctl.c` 外的 10 项，`0x7F` 根因（`RbDispatchDeviceControl` 栈帧）属另一批次（298/299），判定要等长时负载观测。
>
> ### A 级判据（我独立实测，非采信脚本输出）
> | # | 判据 | 实测 | 判定 |
> |---|---|---|---|
> | A1 | `DeployAck` 0→62（`rbdriver.c:421` 一次性消费宽限） | `DeploySeq=62 / DeployAck=62` | **PASS** |
> | A2 | 驱动 `Running` 且 `UpperFilters` 含 `RAMBlockCache` | `State=Running Started=True` / `volsnap, RAMBlockCache` | **PASS** |
> | A3 | `boot_time > sys32 mtime`（本次加载的是新件） | boot `2026-11-22T06:20:54Z` > mtime `2026-11-22T02:46:34Z` | **PASS** |
> | A4 | `BootFailCount=0` | 0 | **PASS** |
>
> **A1 是本批最硬的证据**：`DeployAck` 被驱动写成 62，只能由 `RbBootFailLoad` 的宽限分支（`rbdriver.c:418-421`）产生 ⇒ **新机器码确实执行了**，不是「文件换了但跑的还是旧映像」。
>
> ### B 级（已满足，但不能单独定论）
> `FilterArmed` 1→**0**、`LastBootHealthy` 0→**1**、`BootReachedUser`=**1** ⇒ `logon_disarm` 与 `boot_guard` 两个计划任务**都真的运行了**。这同时**反证**：`System32\Tasks` 里那两个任务（3,520 / 3,532 B）是有效的，`LastWriteTime=11-08` 的疑虑彻底排除。
>
> ### 观测矩阵结果（22 条）
> `PASS=13 / FAIL=0 / NO-CHANNEL=9` ⇒ `OVERALL: PARTIAL`（`RB-b2-postboot-20261122-143004.txt`，EXIT=2）
> 9 项 NO-CHANNEL **全部因为 `Flags=0`** —— HOT / THERMAL / L2 三条路径不执行，不是「测了没过」。**一项都不构成通过**。
> 唯一可判的两项静态判据 `P1-8`（`core` 无裸 `Interlocked`）与 `P2-6`（`rblog.c` 锁区间无 `RtlStringCchCopyW`）PASS，但**只证明源码状态，不证明已部署机器码**；要与 `IMG-1`（`82b2a89b…` 钉死）合并读才成立。
>
> ### 本轮抓到的两个真缺陷（都在 QA 的观测脚本里，已修）
> 1. **`Features` 路径写错**：脚本读 `Parameters\Features`（不存在），而驱动 `rbfeat.c:26 RB2_SVC` + `Rb2Query(:107-121)` 拼出的是 **`Services\RAMBlockCache\Features`**。于是 `R-1` 恒走「整键缺失 ⇒ 缺省 0」分支 —— **结论碰巧对（Flags 确实是 0），理由是错的**。已改为真实路径并实测 `Flags=0` 走正常分支。这是 R7 禁止的「结论对了、理由错了」型缺陷。
> 2. **`BootSeq` 注释错误**：脚本注「每次驱动加载 +1」，实测**重启前后均为 15**。源码证实它只在 `rbL2.c:322`（`RbL2IdxLoad`）与 `:556`（`RbL2BootUnsealInt`）懒自增，`Flags=0` 不开 L2 时不自增。已把注释改为「不可作为判据」并写明替代判据。
> 修正后脚本 36,746 B / BOM / 697 CRLF / 语法 0 error，重跑结果不变（仍然 13/0/9），但**依据从碰巧变成正确**。
>
> ### 红线复核（全守住）
> `Features\Flags=0`（真实路径实测）、`WriteBack=0`、`CachePagingIo=0`、`BlockSize=4096`、`UpperFilters` 含本驱动且服务 `BOOT_START/Running`。**未 commit**（HEAD 仍 `73503c7`）。
>
> ### Verifier 选择与结果
> 用户裁决定 **A（保持 Verifier，不 reset）**。`VerifyDriverLevel=1182139` / `VerifyDrivers=RAMBlockCache.sys` 全程生效，本次引导**零违规**（System 10 条 Error/Critical 中相关=0；Application 145 条中相关=0；无 1001/41）。
> **重启前的选择是对的**：这批改动的死穴（`rbwback.c` 锁内复查、`rbhot.c` 引用配对、`rblog.c` 定长搬运）在 Verifier 下首次引导即通过，等于多拿一层证据。
>
> ### 下一步
> 本批**静态 + 首引证据已闭合**。要继续推进只剩两类：
> 1. **让 9 项 NO-CHANNEL 变成可测**：需开 `Flags` 对应位（HOT/THERMAL/L2）—— 但那是**配置变更 + 又一次重启**，且 `L2` 与 `WBCOAL` 互斥、`Flags≠0` 会让 09:30 巡检报红。**需用户另行拍板**。
> 2. **`0x7F` 长时负载观测**：跑密度 IO（如 `npm install` 级）≥30 min，看是否仍触发。这才是 `0x7F` 判定的唯一路径。
>
> ---
>
> ## 🟡 11-22 11:0x —— batch-2 十项内核补丁：已落码 / 已编译 / 已签名 / 已部署进 System32 / 当时尚未重启（本节已被上方 14:3x 取代，保留供追溯）
>
> **一句话状态**：等待「重启一次」这一个动作。重启后跑 `deliverables\RB-b2-observe-postboot.ps1` 取 22 条判据。**此刻新映像不在内核里**（`StartMode=Boot`，文件已换但内存仍是旧件），**不得声称「已生效」**。
>
> ### 落码范围（10 项，用户裁决「全部 10 个一次落」）
> `P0-1`（`cache_read.c:140-141` 读几何 off-by-one）、`P0-5`（`rbwback.c` 提交侧锁内复查，12,656 B / 227 行）、`P0-6`（`rbhot.c` 新建，5,207 B / 100 行）、`P1-1`（`rbthermal.c` 手写 `RbThermDecSigned`）、`P1-2`（`rbfeat.c` 基础设施 + `rbpref.c` 删 `RbPolCached`，**+8/−22 净 −14**）、`P1-2 丙-2`、`P1-8`（`cache_flush.c` / `cache.c` / `cache_internal.h`，26 处迁移 = 24 `RB_A*` + 2 `RB_FL_TRY`）、`P2-6` + `P2-6b`（`rblog.c` 定长搬运）、`P2-6'`（`RbLogQueryPair` 本批**不改**，环缓冲分批取锁会撕裂记录）。
> **`P1-AP-1` / `P1-AP-1b`（gcc 分支）本批显式剔除** —— 本机无 gcc/clang。
>
> ### 产物哈希（关键，两个不同的值不要混）
> | 环节 | 字节数 | sha256 |
> |---|---|---|
> | 未签名构建件 `src/driver/x64/Release/RAMBlockCache.sys` | **202,240** | `ffaddaf64c6773d19bfd04624648575173965c6398fd5b15c4386f92406d74c2` |
> | 签名后 = `dist\` = **`System32`（已就位）** | **210,248** | `82b2a89bff5d1dcf8883fc65dce9ba4e694ba2fb952db3b9402f3ee986543ef6` |
> 签名块增量 **+8,008 B**。签名 **Valid**，`CN=RAMBoostFS Root`（自签，带 DigiCert 时间戳）⇒ 依赖 `SystemStartOptions` 里的 **TESTSIGNING**（已确认存在）与自签根已入 `Root` + `TrustedPublisher`（已确认）。
>
> ### 部署后基线（`deploy.ps1` 写入，已独立复核）
> `DeploySeq=**62**` / `DeployAck=**0**`（**宽限已武装**，`depSeq≠depAck`）/ `FilterArmed=**1**` / `BootFailCount=**0**` / `LastBootHealthy=**0**` / `BootReachedUser=**0**` / `LastCleanShutdown=0` / `UpperFilters=**volsnap, RAMBlockCache**` / `Features\Flags=**0**` / `WriteBack=0` / `CachePagingIo=0` / `BlockSize=4096` / `TestSigned=1` / `Signer` 保留旧值（`deploy.ps1:545` 只在非空时写，脚本打印的 `(empty)` 是中间变量，不是注册表）。
>
> ### 已删掉的旧状态（避免误读）
> 「`LastBootHealthy` 从 1 变 0」是 `deploy.ps1:529` 的**设计预期**（强制下次引导走宽限路径），**不是缺陷**。
>
> ### 独立验证（不采信脚本自述）
> 1. 已部署 `.sys` 里用 **UTF-16LE** 搜到本批 6 个字符串全 FOUND，**含阴性对照且对照 ABSENT**（证明搜索有判别力）：`thermal: prefetch paused` / `thermal: descriptor short` / `thermal: prefetch resumed` / `wbcoal:` / `ref failed` / `leak-by-design`。
> 2. `deliverables\RB-sign-deploy-b2.cmd`（2,639 B / ASCII 无 BOM / CRLF 78 / sha256 `3fa0c77c…`）是**唯一提权入口**，把 `-ExpectSha` 传给已评审的 `RB-sign-deploy-150.ps1`（该 `.ps1` **一字未改**）。内含 **64 字符哈希长度自检**（正例 rc=0 / 反例 rc=6 **实跑验证过**）。
> 3. `boot_guard.ps1`（4,423 B / `dd3ef583…`）与 `logon_disarm.ps1`（539 B / `8d4908b3…`）仓库与 `C:\ProgramData\RAMBoost\` **哈希逐字节相同**；两个计划任务在 `System32\Tasks` **确实存在**（3,520 B / 3,532 B）。`LastWriteTime=11-08` 是**幂等正确**（任务动作/触发器/身份未变，`-Force` 不重写 XML）。
> 4. 回滚件齐备：`%TEMP%\RAMBlockCache.sys.predeploy` = **204,512 B**（旧 `3c696e14…`）。
>
> ### 本批踩过的一次真错（教训，别重犯）
> 我手打 `-ExpectSha` **多写 1 个字符（65 位）**，`150.ps1:70` 当场 Die。**零副作用**（早于备份/签名）。已在启动器里加长度断言，并**实跑正反例**验证拦得住。教训与 §3 的「规则须自己跑出反例/正例」同源。
>
> ### 下一步（用户已裁决策略 A：保持 Verifier 重启）
> **用户于 11-22 13:5x 裁决「保持 Verifier，不 reset」**，理由：这批改动的死穴（`rbwback.c` 锁内复查、`rbhot.c` 引用配对、`rblog.c` 定长搬运）正是 Verifier 最擅长抓的；`boot_guard` 有自动回滚兜底。
>
> **重启后第一条命令**（管理员 PowerShell）：
> ```
> cd "C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包\deliverables"
> .\RB-b2-observe-postboot.ps1
> $LASTEXITCODE      # 0=PASS  2=PARTIAL  1=FAIL
> ```
> 报告落盘 `deliverables\RB-b2-postboot-<时间戳>.txt`（UTF-8 BOM，每项严格一行）。**以落盘报告为准**，控制台会按窗口宽度折行。
>
> #### 判据可靠性的分级（重要：别拿不可靠的判据当证据）
>
> **A 级（硬判据，必须逐条满足）**
> 1. `DeployAck` **0 → 62**（`rbdriver.c:421` 一次性消费宽限）。这是**新映像真进了内核并执行了那段代码**的唯一直接证据。
> 2. 驱动 `State=Running` 且 `UpperFilters` 仍含 `RAMBlockCache`。丢了 = `boot_guard` 回滚过 ⇒ **本批作废，必须查 dump**。
> 3. **`boot_time > System32 文件 mtime`**。这条替代 `BootSeq` 作为「本次引导加载的是新件」的判断依据 —— 因为 `BootSeq` 只在 `RbL2IdxLoad`(:322) 与 `RbL2BootUnsealInt`(:556) 里懒自增，`Flags=0` 不开 L2 时**很可能根本不自增**，拿它当判据会误判（现 `BootSeq=15` 只要变成 16 才算「走过了 L2 路径」，不变**不代表**新件没加载）。
> 4. `BootFailCount=0`。
>
> **B 级（有参考价值，但不足以单独定论）**
> 5. `logon_disarm` 接力：`FilterArmed` 1→0、`LastBootHealthy` 0→1、`DeployAck`==`DeploySeq`==62。**只有在你登录桌面之后才会发生**，别在登录前判。
> 6. 无新增 dump（`C:\Windows\Minidump`）+ 无事件 1001/41。`B-6` 项在脚本里是 `NO-CHANNEL`（CLI 需管理员），**提权跑才会有读数**。
>
> **不可作为判据（已确认）**
> - `BootSeq` 变化（理由见 A-3）。
> - `LastCleanShutdown`（`rbdriver.c:346` 读完立刻清零，`once` 语义 ⇒ 读到的恒是 0）。
> - 报告里 9 项 `NO-CHANNEL` **一项都不构成通过**（`Flags=0` ⇒ HOT/THERMAL/L2 全关，那些路径根本不执行）。脚本已硬编码：只要有 NO-CHANNEL，**不打印裸 PASS**。
>
> #### 崩溃时的处置（不要慌，也别反复重启）
> - 停在 `0x7B`（驱动加载失败）⇒ WinRE 里跑 `src\scripts\offline_rollback.cmd`，参考件 `%TEMP%\RAMBlockCache.sys.predeploy`（204,512 B / 旧 `3c696e14…`）。
> - 停在 `0x7F` / 其他 ⇒ **只重启一次**取 dump，不要连续重启（`BootFailCount` 会累加，`>=2` 触发 `SafeMode`，`armed && fails>=1 && !grace` 会 `selfDisable`）。
> - **启动成功时不要急着下「已修复」结论** —— `0x7F` 口径仍是**「未复现」**，不是「已修复」。
> 重启后**第一判据 = `DeployAck` 从 0 变成 62**（`rbdriver.c:421` 一次性消费宽限）—— 它证明新映像真的进了内核并执行了那段代码；若仍为 0，说明没走到宽限分支，**不能当通过**。
>
> ---
>
> **✅ 11-18 15:2x 桌面《284 号手册》核实 + U2 落地（报告 `285`）**：用户提供 `C:\Users\陈\Desktop\284.md`（≈1,590 行实施手册）令「核实后落地」。**20 条判定 🔴12/🟠2/🟡3/✅3，手册不能按原文落地**：统一 ABI 头（`0x8000` 设备类型 + 0x908/0x909）会把真实 `FILE_DEVICE_UNKNOWN/0x901-0x907` 全部改值；`0x902-0x905` 语义对不上（手册的"刷盘 0x902"实为 L2 REFRESH）；`RB2_SHUTDOWN_DIAG_OUT` 9 字段版会删掉 `*Prev` 成对判据（Gate24/`283` 成果全毁）；`RbRegSetClean` 双参版复活 A4（真实单参 + 卷数门 + `check_a4_clean_gate.py` 唯一调用点）；`RbFlushAllDirtySync`/`RbGetTotalDirtyBlockCount`/`RbGetActiveAttachedVolumeCount`/`RbWriteSentinelRbd4` 四符号 0 命中 = 不可编译；`check_ctl_codes.py` 已存在（845 行 Gate25）；UI 路径/契约（恰 18+18+13 令牌、禁 display/gap）三条会红；内核强写 `HiberbootEnabled=0` 修的是本机不存在的问题。**像素实测（headless Edge 157）证伪 R1 归因**：`backdrop-filter: url(#f)` 单独亮度 sd=127.5（= 对照组，零效果死层）、`blur+url` sd=0.83（模糊保留）⇒ `:345-346` 非凶手、`liquid-glass.contract.test.ts:36-39` 在钉一个死层（P0 待拍板）。**已落地 = U2 浅水波**（`285` §3）：`liquidWaveCore.ts`（DAMPING 实测 0.95=43 帧≈717ms；手册 0.985 实测 2.67s 不达 W3；色散改对称式）+ `useLiquidWave.ts`（MutationObserver 重扫修 lazy-route 缺陷 + 归静休眠 + 还原 position）+ 2 测试文件 + `App.tsx` 一行接线；**vitest 12 文件/82 测试全过、tsc rc=0、vite build 成功、E2E 实测**（扫掠后 lit=9368/14400、cyan/magenta=942/983、空闲 1.7s 归零、零 pageerror）。**零内核 `.c/.h` 改动、零 `dist/`/三锚点/System32/`Features`/git 写、零部署零重启**；未验证边界 = WebView2 真机宿主观感（`285` §6）。留拍板见 `285` §5。
> **✅ 11-19 01:33 驱动部署完成（报告 `288` 同批，待重启）**：用户点名部署一次，走完「签名 → 三锚点 → 部署」全链。签名件 **`2dce9d72…` / 202,976 B / Valid**（源构建件 `48e621b1…`/200,704 B，+2,272 B 为签名数据），`dist` 与 **`System32\drivers\RAMBlockCache.sys` 已双双换件**；部署日志 `deploy-apply-20261118T173303Z.log` 显示 `deploy.ps1 exit = 0`、四源同哈希闸 PASS、`Patch F` 部署后回读同哈。基线转到 **`DeploySeq=59` / `DeployAck=0` / `LastBootHealthy=0` / `FilterArmed=1` / `BootFailCount=0` / `Features\Flags=0x0`**，`UpperFilters=volsnap,RAMBlockCache`、服务 `BOOT_START / System Bus Extender / ErrorControl=NORMAL`、`TestSigned=1` 均正确；`PendingFileRenameOperations` 为空。**第四、第五处基线已同步**：`README.md:17` 与 `deliverables/RB-postreboot-verify.ps1:35` 的 `$PIN` 均改为 `2dce9d72…`（`sync_anchors.ps1` **不覆盖** 这两处，漏改会让 C1/C1b 假 FAIL），改后 `check_docs_numbering.py` 恢复 `[OK]`；第五处 `C://Users//Public//o9//o9_fix_deploy_result.txt` **尚未追加** —— 按纪律必须等重启后 V1 真机 `PASS` 才追加（它代表「已验收基线」）。**27 条门禁 ALL GATES PASS**，七项关键门禁 rc 全 0。**关键边界**：本轮新引擎相对旧件只多 `0x906`/`0x907` 两个**只读 CLI 诊断** IOCTL，而 Web 前端**零调用**（全仓仅 `rbfeatctl.c` 用）⇒ **部署不改变 UI 观感**，界面差异全部来自 Web 侧。**运行中映像仍是旧件**（`StartMode=Boot`，新件要**下一次引导**才进内核）；下次引导走宽限（`DeploySeq 59 ≠ DeployAck 0`），一旦新件真挂**不要反复重启**，直接 WinRE 跑 `src\scripts\offline_rollback.cmd`。**待用户决定重启时机**；本轮零内核 `.c/.h` 改动（构建件早于源码 42 s）、零 git 写。**不得声称「部署成功 = 驱动已生效」**。
> **✅ 11-19 02:3x U3 v23 落地完成（报告 `290`，当前最新，零重启零部署）**：按 `C://Users//陈//Desktop//284_286_289_u3_v23.md` 全量落地，**纯前端**（`src/ui/web/src/**`）——**零内核 `.c/.h`、零重新签名、零部署、零电源重启、零 git 写**，驱动现场 `2dce9d72…`/202,976 B / `DeploySeq=59==DeployAck=59` / `FilterArmed=0` / `LastBootHealthy=1` 未动。三处根因全修：① **几何** `computeAdaptiveGrid` 按宿主宽高比分配网格（1400×120 拉伸比 6.56:1 → **1.003**，格数锁 14,400）；② **预算** `maxRendered` 4→16 + 超预算**隔帧交错上传**（`maxSkippedFrames` 上界 1）；③ **光学** `--rbc-layer-host-scrim` 0.62→**0.14**（**`:root` 与 `html.rbc-host-transparent` 两处都改** —— 后者权重更高，只改前者等于没改），合成不透明度 0.711→0.335。④ **物理** `stepWave` 改内圈迭代 + Neumann 拷贝并输出 `BorderCollision[]`（旧折返边界下 300 帧**零触边**，新实现 57~69 帧稳定触边），新增 `planBorderCollisionCoupling` 与既有 `planCoupling` **双通道并存**（事件驱动保即时、物理触边保因果）。⑤ 取消 `pointerenter` 边缘吸附；⑥ 归静判据改 `renderWave()===0`（旧 1200ms 单条件在第 75 帧强杀、真实归静在第 145 帧 ⇒ **0.9 s 的「突然消失」** 才是用户第二条抱怨的另一半）。**对 v23 手册三处主动偏离**：`WAVE_DAMPING` 取 **0.962** 而非 0.968（触边只差 1 帧、归静差 19 帧，0.968 会重长硬切）；`IDLE_SLEEP_MS` 2200 + 双条件；桌面微光须 `hsl()` 包装（令牌是 HSL 分量，直接当颜色用整条属性静默失效）。**验证**：vitest **17 文件 / 127 用例全过**（新增 `liquidWaveVisualContract.test.ts` 12 用例 = V15 合成不透明度 / V16 拉伸比与格数 / V17 触边+交错上传，另新增 V18 防吸附回归网）、`tsc` rc=0、`vite build` 成功、**7 条仓库门禁 OK**、**6/6 变异 KILL**（M1 网格常数 / M2 交错退化为不上传 / M3 scrim 回 0.62 / M4 触边不报 / M5 边缘吸附 / M6 idle 硬切）。**M2 首轮曾全绿**，暴露真缺陷：跳帧统计写在 `upload` 分支内 ⇒「永不上传」这个最坏情况反而统计不到，已改每帧自增 `framesSinceUpload`。**未验证边界（不得宣称）**：真机观感（本环境看不到像素，只证了可测前置条件）、`luma` 通道（WPF 不发该字段，代码在通路空）、`backdrop-filter: url()` 死层（`289` D-4 待拍板、零改动）、强注入下 `WAVE_MAX` 削峰（2/120 帧触钳位）、`ResizeObserver` 重建网格会清掉正在跑的波。**下一步 = 真机看一眼**（底层是否透桌面 / 横条波是否圆 / 划过 10+ 块是否还卡）。
> **✅ 11-19 10:0x U3 三缺陷真机修复（报告 `291`，当前最新，零重签零部署零重启）**：用户实机截图指出三条 —— ① 不能透色仍是蓝白板 ② 窗口固定不能拖动/不能关闭 ③ 底层不像液态玻璃。**真因 ①**：`index.html` 内联样式给 **`html` 与 `body` 都** 写了 `background:#f3f5f9`，而开闸规则只重置 body、**从未重置 `html` 元素本身** ⇒ 按 CSS 画布传播，html 底色从透明 body 下方整片透出。期间两次误判值得记：先疑 DWM 未开（加 HRESULT 落盘后 `extend/backdrop/dark/corner/border` **全 0x0 = 全成功**，`backdrop=applied`，`sourceBg=#00FFFFFF`）；再误以为「挂上类 = 透色生效」（ACK 只报类名，日志全绿而画面仍白）—— 与 `289` 同型错误（判据钉声明非后果）。**最终解法**：ACK 改回传 `getComputedStyle` 四层实测 ⇒ 日志 `html/body/appBg = rgba(0,0,0,0)`、`bleed = rgba(255,255,255,0.14)`，四层全透。**真因 ②**：`WindowChrome{CaptionHeight=0}` + WebView2 铺满客户区（原生 HWND Airspace 吃命中测试）⇒ 无标题栏/无三键/拖不动；全项目零 `app-region`。修法：Web 顶栏画三键 → `chrome.webview.postMessage` → 宿主 `ReleaseCapture()+WM_NCLBUTTONDOWN(HTCAPTION)`（可触发 Aero Snap），关闭与系统同语义入托盘。**真因 ③**：透色不通导致零对比度（叠因）+ section 缺内阴影厚度 + 卡片 fill 白度过高遮断层次；已加双向 inset 内阴影、section fill `0.16/0.10`、card fill `0.26/0.18/0.22`，**观感未目视确认**。**附带修一条断链**：前端早支持按 `luma` 插值 scrim，但宿主 `BuildDesktopAccentMessageJson()` **从不发 luma** ⇒ 亮度自适应整条通路为空，永远走默认 0.14（亮壁纸下白字压不住）。已补 Rec.709 相对亮度，controller/installer 两份副本同步。**验证**：vitest **18 文件 / 137 用例全过**（新增 W1a–W1e / W2a–W2c / W3+W3b 共 10 条）、`tsc` rc=0、`vite build` 成功、C# **0 警告 0 错误**、**6/6 变异 KILL**（含 M5「去掉裸 html 开闸」= 还原本轮真 bug）、**7 条仓库门禁 OK**、**真机日志实证透色闭合 + 原生拖动已触发**。**判据设计**：`window-chrome.css` 必须独立成文件 —— `liquid-glass.contract.test.ts:43` 有「零 display/flex/gap」**全文件**契约，按钮要 `display:flex` 混写会自伤。**不得宣称**：玻璃观感（只能目视，本环境无截屏能力，沙箱拦 `Add-Type`）、亮壁纸下 luma 自适应未实测、Aero Snap 未实测、多显示器/DPI 未测。\n> **❌ 11-19 01:45 U3 实测失败（报告 `289`，当前最新）**：用户重启后实测，直指「这个 ui 并没有实现我之前说的要求」，并点出三个现象（底层不像玻璃 / 波浪不碰撞 / 鼠标跨块后上一块「卡住等自己消失」）。**三条全部成立，且已定位到代码级根因**：① **底层不透底** —— `tokens.css:1170` `--rbc-layer-host-scrim: rgba(255,255,255,0.62)`，这层 **62% 纯白遗盖** 铺在渲染最底（`App.tsx:99` + `liquid-glass.css:571`），把 DWM 亚克力透上来的一切颜色糊掉，合成后整块区域约 **0.71 白**，与 `#f3f5f9` 页底几乎无法区分；② **波浪不碰撞** —— `liquidWaveCore.ts:12-14` 网格写死 160×90（16:9），`useLiquidWave.ts:411` 把 canvas 内部尺寸固定为网格尺寸后被 CSS 拉到 100%，实测**横长 section 横向拉伸比 = 6.56:1**，圆泗漪被压成横向糊斑（与用户截图形态完全对上）；③ **「卡住」** —— `useLiquidWave.ts:155` `maxRendered = 4`，而页面有 **23 个 `.rbc-card` + 57 个 `.rbc-section`**，超预算的波场**物理照常步进但从不 `putImageData`** ⇒ canvas 永远停在注入那一帧，满 `IDLE_SLEEP_MS=1200` 后 `sleepSurface` 一刀清屏（再 0.25s 淡出）；仿真实测静止 **1200ms + 250ms = 1.45s**，与用户原话「卡住等自己消失」**逐字对应**。**最重要的发现是判据失效**：113 个单测 + 11 条 CSS 契约**零覆盖**「合成后不透明度」「canvas 拉伸比」「冻结帧数」这三类真实缺陷（`289` §7）。**优先级**：U-P0-1 底层 scrim（待选 A/B/C）/ U-P0-2 渲染预算（方案定 A+B）/ U-P0-3 网格自适应（方案定 A）/ U-P0-4 「真碰撞」需改物理参数（观感取向，待拍板）/ U-P0-5 光学死层（待拍板 D-4）。**修复顺序不可乱**：先 §4 几何 → 再 §3 预算 → 最后 §2 光学；单独提预算只会让糊斑更大（`289` §5）。**本轮零源码改动、零签名部署重启、零 git 写**；只写了 `289` 与一个临时仿真探针（未入库）。驱动已确认进内核：`System32 == dist == 2dce9d72…/202,976 B`、`DeploySeq=59==DeployAck=59`、`FilterArmed=0`、`LastBootHealthy=1`。
> **最后更新：2026-11-30 01:1x（Setup 重新打包+签名：`e5376f50…` / 279,057,752 B / **Valid**；修 GUI 预检缺 Secure Boot + 引擎版本串硬编码 V10.2；新增 build_setup payload 签名闸防"先打包后签名"再犯；payload 四件全 Valid；全门禁 PASS；提交 `cef1420` 已推）** ｜ > **2026-11-29 01:1x（Setup 已打包+签名+推送：279,053,656 B / sha `5176ad06…` / 签名 Valid / 内置驱动 `82b2a89b…`；修 build_setup 正则 + sign_all 三缺陷；提交 `9ab8279` 已推）** ｜ > **2026-11-28 23:3x（收尾完成：提交推送 `c078b26` / 巡检续期至 12-12 / `o9_watch.ps1` 加反向门 `-ZeroAttachedExpected` 且正反例 6/6 + 真实 FAIL 实证 / 收尾脚本 `RB-7f-cleanup.cmd` 就位未执行。**自我更正**：安装器 payload 是构建残留非输入，`build_setup.ps1:131` 会自动从 dist 刷新——"重新打包装旧驱动"是错的）** ｜ > **2026-11-28 23:1x（`0x7F` 首次**有效**测试完成：attach D 生效、`D: accelerated`、`P4=100%` 写流量穿过过滤器、`crash=False` ⇒ **未复现（非已修复）**；`rc=3` 仅因 P5 与武装 FilterArmed=1 的预期冲突。另修掉一个回读判据假阳性（空输出被当 PASS），正反例 5/5 通过）** ｜ > **2026-11-28 23:0x（修正方案 `-AttachFirst` 就位未执行：attach D 后再跑，回读 vols 确认不再 bypass，否则 fail-closed；ParseFile 0 error / 门禁 fail=0 / DryRun 三开关正确）** ｜ > **2026-11-28 22:4x（`0x7F` 负载首跑**无效**：D: 全程 `bypass(user-disabled)`=未 attach ⇒ P4/P5 FAIL 是判据前提不成立，非驱动缺陷；**连「未复现」都不配称，只能叫「没测到」**。根因 `AutoAttach=0` + `ResumeLetters=` 空；P5=FAIL 是武装 FilterArmed=1 与判据要求 0 的预期冲突。修正方案 = 提权会话内先 `attach D` 再跑，待拍板）** ｜ > **2026-11-28 22:3x（`0x7F` 低 IO 负载方案已就位未执行：`RB-7f-armed-load.cmd` + `RB-write-load.ps1 -ArmFirst`，先武装 FilterArmed=1 双保险、128 MB×2 轮约 512 MB 写入；ParseFile 0 error / 门禁 fail=0 / DryRun 正反例 + 启动器逐字探针全过）** ｜ > **2026-11-28 22:0x（提权观测跑通：`PASS=15 / FAIL=0 / NO-CHANNEL=7`；`B-6` / `R-1b` 两项纯权限型 NO-CHANNEL 已消除且独立复核一致；启动器两个分支实跑验证通过并修掉一个 cmd 括号真 bug；零配置变更/未重启/未提交）** ｜ > **2026-11-24 22:3x（全量代码 + 本册已推送 `origin/main`；50.2 小时长时观测**零崩溃 / 零新 dump / 零 1001·41·6008**；9 项 NO-CHANNEL 归因已逐项更正 —— **只有 `P0-6`/`P1-1` 与 `Flags` 相关**，其余 7 项缺的是用户态出口或主机侧负载；`0x7F` 口径仍为「未复现」）** ｜ > **2026-11-22 14:0x（batch-2 已部署进 System32 且签名 Valid；用户裁决策略 A = 保持 Verifier 重启；此刻待重启，判据分级与崩溃处置已写入文首 §🟢 段）** ｜ > **最后更新：2026-11-17 23:1x（用户令「a」⇒ A4-d 走完签名→基线→部署→一次重启：签名件 `2c1096d8…` / 200,416 B / Valid；`System32` 已换件；V1 `PASS=9 FAIL=0 WARN=0`（`C0/C1/C1b/C2/C3a/C3b/C4/C5/C6` 全绿，`FilterArmed=0`、`LastBootHealthy=1`、`DeploySeq==DeployAck==58`）；SUP-01 判读 `NO_EVIDENCE`（`WhyPrev=0xFF`、`SkipPrev=0xFFFFFFFF`）已归因到「持久化函数体未进入」，**A4-d 未被真机证实**；第五处基线已只增追加并回读 `pin==System32 live`。详见 `276`）** ｜ **23:2x 落 `277`：全量源码 448 文件 / 4.90 MiB + 功能说明 + 困境 D-01..D-08 + 异议清单现状 + 待解决项 P0/P1/P2 总表（要接手先读 `277`，再回到本文 §2）** ｜ **11-18 02:2x 落 `282`：V10.5 排序 1 落地 —— `0x906` 只读关机诊断 / `0x907` 健康提交（`rb_common2.h` + `rbctl.c` + `rbfeatctl.c` 三处闭合，`RB2_SHUTDOWN_DIAG_OUT` 24 B + 编译期断言）；新增 Gate25 `check_ctl_codes.py`（七条判据，16 变异全 KILL），门禁 26 → **27 条 ALL PASS**；`-Target driver` **199,680 B / `60ea2c5e…` 未签名**（两次构建同哈希），`dist`/`System32` 仍 `2c1096d8…` 未动。排序 2–5 未落地的阻断原因见 `282` §5**
>
> **10:2x（历史）SUP-01 四步收口：判读器 + quiesce 第 8 项 + 双阶段哨兵 `'RBD4'` + 删死宏；门禁判据 ③ 改口径、新增 ⑦/⑦b/⑦补；**未签名、未部署、未重启**）**
> **✅ 10:2x SUP-01 四步收口（用户令「按顺序做」，四项全落地，**未签名、未部署、未重启、无 git 写**）**：① **判读器**：`deliverables/RB-postreboot-verify.ps1` 350 → **523 行 / 26,452 B / `d893a61a`**（BOM+CRLF），新增 `Get-Dword` + SUP-01 段，输出一行 `SUP01-VERDICT: <CODE>`。**判决码实为 14 个**（`KEY_ABSENT` / `UNKNOWN` / `FALLBACK_STOPTICK_FAIL` / `FALLBACK_CFG_CLEAN` / `FALLBACK_FROZEN` / `FALLBACK_OTHER` / `NO_EVIDENCE` / `CLEAN` / `DIRTY` / `FROZEN` / `BUSY` / `ALREADY` / `CFG_CLEAN` / `IRQL_UNWRITABLE`，位于 `:443-499`；**无 `OK_*` 前缀**，上一轮交接说明里写的「13 个 / `OK_*`」是笔误，已按源码更正）。必须单独写 `Get-Dword` 的原因：`Get-FlagsInt` 走 `[Convert]::ToInt32(...,16)`，对 `0xFFFFFFFF` 返回 **Int32 `-1` 且不抛异常**（只有 >32 位才抛），而 `-1 -eq [uint32]::MaxValue` 两边都是 False ⇒ 会把「没跳过」静默落进 `UNKNOWN`（合法返回值，不报错）。判决顺序里 `WhyPrev==0xFF && SkipPrev!=0xFFFFFFFF` 兜底分支必须排在 `CFG_CLEAN` 之前，否则 `(0xFF,6)` 会落错。**可逆性证据**：删掉新增的 173 行能逐字节还原原始 `17,464 B / e81ee7d7…` ⇒ 原 350 行一字未动。② **quiesce 第 8 项接入**：`rbrebuild.c` 766 → **796 行 / 44,645 B / `31fda06c`**、`rbmsg.c` 746 → **785 行 / 48,529 B / `df75015b`**、`rb_common.h` 726 → **735 行 / 48,940 B / `b0ddb82e`**；`RbWaitDataPathQuiesce` 判据 **7 项 → 8 项**（读点 `rbrebuild.c:407`，`InterlockedCompareExchange(&g_Rb.PersistInFlight,0,0) != 0 ⇒ pass=FALSE`）。**互斥是双向的**：persist 侧靠 `RbIsDataPathFrozen()` 让开重建窗口，重建侧靠第 8 项让开 persist 窗口，**任删一半都漏 `272` `C-2` 的 UAF**。**无死锁三条证据**：`RbWaitDataPathQuiesce` 只在 `rbrebuild.c` 两处被调（`:523` 60 s / `:545` 30 s），`RbShutdownPersist` 不调它；persist 的 `InterlockedIncrement` 在 `RbFeatStopTick()` **之后**（`:261` stop-tick / `:269` inc）⇒ join 窗口内计数恒 0；persist 遇 frozen **直接返回** `WHY_FROZEN` 不等待。六处「尚未接入 / 零读者 / 今天无运行时后果」文本全部翻正，并由门禁 ⑦b 钉住（`+8 items` 恰 1 处、`+7 items` 恰 0 处、旧口径串在 `rbmsg.c`/`rb_common.h`/门禁自身零命中）。③ **双阶段哨兵 `rec2`/`'RBD4'`（`272` C-5）**：阶段 A `'RBD3'`（`0x52424433`）只证「派发发生过 / 谁派的」；阶段 B `'RBD4'`（`0x52424434`）= 持久化回执，24 B `(magic, seq, why, skip, epochLow32, stopTickStatus)`（`rbmsg.c:374-393`），与 A **共用 `seqShared`**（`:196`/`:233`），`FILE_WRITE_THROUGH` 追加 `C:\ProgramData\rb-deploy\shutdown-sentinel.bin`。**它解决的是**：`DiagShutdownSeq` **物理上无法**推断 IRQL 跳过 —— Seq 自增就在 `KeGetCurrentIrql() != PASSIVE_LEVEL` 门的 `else` 里（`rbmsg.c:207`），高 IRQL 时哨兵与 Seq 都不动；且每次关机实测 3 次分派里 2 次是非控制设备，**会推进 Seq 但不写 Why** ⇒「Seq 动了而 Why 仍是 `0xFF`」是**常态**而非异常，区分只能靠 `'RBD4'` 回执。**二进制证据**：`34 44 42 52`（LE）在新 `.sys` 中恰 1 次、`33 44 42 52` 1 次、旧 `dist` 中 0 次。读侧 `src/scripts/read_shutdown_sentinel.py` 363 → **486 行 / 22,322 B / `3c7bbab1`**：新增 `parse_receipts()` / `pair_view()`，JSON 增 `receipts` / `pairs`，**未重命名任何既有键**、`schema` 仍 2、**退出码契约不变**（`persist_verdict()` 仍是唯一权威）。`parse()` 刻意不改：它对非 `MAGIC` 记录 `continue`，不扩读器则 `rec2` 会重演 `*Prev` 的「只写不读」缺陷。**明确划界**：双阶段**没有**解决 `RB_SKIP_IRQL` 不可观测（回执也走 `Zw*File`，同样要求 PASSIVE）。④ **删死宏 `RB_EPOCH_FLAG`**：原 `rb_common.h:418`，全仓**零展开**；原位留 6 行历史注释（净 +5 行），明写「删的是一个『看起来有引导隔离』的假证据，不要再引入只定义不使用的宏」。**机器证据**：改动 `10:04:45` → 全部 `.obj` 重编 `10:05`（非链接缓存）→ `.sys` 链接 `10:05:53`，`sha256 8e7f1e24…` **与删前逐字节相同** ⇒ 该宏对任何 TU 贡献零 token；另有逆操作证明（把改后头文件还原再算，得回改前基线 `b4853df4…`，证明只动了那两处）。`g_RbBootEpoch` 唯一读者现在是 `rbmsg.c:391` 的 `rec2[4]`。**门禁**：`src/scripts/check_shutdown_persist_order.py` 2,461 → **2,666 行 / 166,567 B / `3e59d13c`**，判据 ③ 从「标识符出现恰 2 次」改为「**1 定义 + 1 原子自增；读不限；写只许那一处**」（旧写法会**误杀** `rec2[4]` 需要的合法读，而真危险的是多余的**写**不是读），新增 **⑦/⑦b/⑦补**（⑦ 原规格可被绕过：只要求 ±2 行内出现 `pass`，删掉 `pass = FALSE;` 后 `if (pass) {` 仍在窗口内 ⇒ ⑦补要求读数必须能在 10 行内否掉 `pass`）；门禁自身 `STALE_CLAIM = "尚未" + "接入"` 两段拼接，避免被自己的措辞毒化。**实跑**：`result: PASS (0 fail, 0 warn)` EXIT=0；`tools/audit_sweep.py --all --fail-on-high` EXIT=0（HIGH=0）。**文档再基线**：`v11-verify.py` 11 PASS / 11 FAIL → **11 PASS / 0 FAIL**，断言规模是涨的（`IMPLEMENTED` 22→35、行号区间 149→174、`ABSENT` 6→5 并以 7 条正向断言补回），无删除检查逻辑；11 处无条件 `ok()` 已改为「该组无 fail 才 PASS」并 11/11 变异 KILL + 对照组 GREEN（主线程独立抽验 1 例：`gates 数量` 25→26 得 `10 PASS / 1 FAIL` 且该组 PASS 行消失）。**R7 边界**：以上全是**静态证据 + 编译/门禁证据**，`SUP01-VERDICT` 与 `'RBD4'` 真机零记录，quiesce 第 8 项的双向互斥**从未在真机并发下验证过**（门禁只证明读点在 pass 链里且能改 `pass`，证不了真撞上时是一方等待）。`dist/RAMBlockCache.sys` 仍 `85d5231e…` / 193,760 B（未污染）。**未签名、未部署、未重启、零 git 写。**
> **✅ 16:0x A4 解耦落地（内核代码首次改动，**未签名、未部署、未重启**）**：用户令「按文档先做」，按 `补充.md`(SUP-01 v1.1) §2.3 与 `269` A4 实施，并由两路只读红队评审后再改。**改动**：① `rbdriver.c:213 RbRegSetClean` 删除 `BootFailCount=0` 写侧副作用，并把「本引导曾挂过卷」门**下沉进该函数**（`nVol=RbCountAttachedVolumes()`；`nVol==0 && !RbBootAttachedAny()` ⇒ 写 `LastCleanWithheld=1` 并 return，不落 `LastCleanShutdown`）；② `rbdriver.c:364` 判定式改为 `if (healthy == 1 \|\| (ticket == 1 && clean == 1)) fails = 0;`，`ticket = RbRegGetDW(L"BootReachedUser",0)`（读后 once 清零）；③ `rbattach.c` 新增 `RbCountAttachedVolumes()`（DevListLock 遍历，IRQL>APC 返回 0）/`RbBootAttachedAny()`/`RbBootMarkAttachedOnce()`，两处 `IsAttached=TRUE`（`:1203`/`:1587`）后置票；④ `rbmsg.c:376` 调用点保留 `rb_engine_has_dirty()==0` 前置，门不再重复；⑤ 脚本侧（子代理实施）：`src/scripts/boot_guard.ps1` 新增 `Set-BootReachedUserTicket`（**在 `$hasRb` 确认后才写**，防「驱动没起来」伪造票）两处调用，`deploy.ps1` 武装基线写 `BootReachedUser=0` + 备份/回滚值清单加入该项，`payload/boot_guard.ps1` 逐字节同步；⑥ 新增门禁 `src/scripts/check_a4_clean_gate.py`（校验 `RbRegSetClean(1)` **唯一调用点** + 门不可绕过，剥注释保行号、空匹配集 FAIL），已挂进 `build.ps1 -Target gates` 的 py 列表。**评审修正（红队抓到的真问题）**：初版「boot 侧只认 healthy」会让从不登录的机器 `fails` 单调递增、第 2 次重启永久 SafeMode + self-disable；初版门用「当前挂载数」会误杀「关机前手动 detach 全部卷」的健康引导 ⇒ 改为「曾挂过卷票 + `BootReachedUser` 票」。**验证**：`-Target driver` BUILD OK（未签名 **`c07f26af…` / 192,512 B**）、`-Target ctl` OK（改 `rb_common2.h` 触发 Gate9 过期，已重建两 CLI）、`-Target gates` **ALL GATES PASS**（含新门禁 `[ok] check_a4_clean_gate.py`、`check_ps_syntax` 75 files fail=0）、`qa_teeth` killed=3/3 + survived-expected=6/6；新门禁在临时沙箱副本上做 4 个变异（第二调用点/摘判据/clean 提前/空匹配集）**全部被杀死**。**R7 边界**：`IRP_MJ_POWER` 仍未派发（257/P2）⇒ `clean` 写入路径真机从未执行，本轮全部为静态改动 + 编译/门禁证据，**不得宣称 A4 已验证、不得作为 v2 接线的完成依据**。零 `dist/`/三锚点/`System32`/`Features`/git/部署/重启。
> **✅ 15:2x `补充.md`(SUP-01) 整改指令单（报告 `271`，当前最新）**：`270` §8 判定的两件事复测仍成立——`C:\Users\陈\Desktop\补充.md` **仍是 v1.0 旧版**（`:10` 关机通道归因反了 / `:11 s_ShutdownDone` / `:40 InterlockedRead64` / `:51 rbpower.c` 四条硬错误一条未改），`修正.md:120` 的「5 份已同步完成」与事实相反（桌面只有 1 份，`SUP-02..05` 不存在）。`271` 给出 **P-01..P-09 共 9 个补丁块**（位置/原文/判定/可直接粘贴的替换文本）+ `修正.md` §六 三方案（推荐 A 降级为待撰写）+ `N-01/N-03/N-04` 三处小订正 + 5 条可复跑自查命令。**本轮新增 4 条发现**：**N-05（必修）** `补充.md:61` 的 `KeCancelTimer(&g_RbTickTimer)` —— 驱动内**无任何 `Ke*Timer` 对象**（`grep -rn "KeSetTimer\|KeInitializeTimer" src/driver/*.c` 零命中），`Rb2Tick` 是 `PsCreateSystemThread` 线程（`rbfeat.c:560`，`:650` 复活路径），且停止机制**已实现**：`s_Stop`（`rbfeat.c:29`）→ `:511` 检查自退（`:526`）→ `RbFeatShutdown`（`:588`）`:593` 置位 + `:594-602` `s_TickObj` 10 s join；照原文写会造一个不存在的定时器，而真正要解的 `259` F3（`Rb2Tick` 的 `s_Reopen` 路径经 `rbL2.c:564` 置 `s_Halt=1` 吞索引定稿）反而没处置，另附「`RbFeatShutdown` 顺带 `RbL2Close()` ⇒ 须抽 `RbFeatQuiesce()` 只停不关」的顺序约束；**N-06** `Parameters\BootEpoch` 与 `g_RbBootEpoch` 全项目零命中，属新增设计须标明；**N-07** §3「4 次电源预算」口径不明——按字面执行是 5 个电源循环（动作 3 开 `HiberbootEnabled=1` 若需重启生效则 +1），且 `R8` 不允许动作 1 与 2 合并；**N-08** `RB_EPOCH_FLAG` 有 TOCTOU（`Epoch` 判断与 `InterlockedExchange64` 之间非原子，两个并发 POWER IRP 可同时通过 = `259`「power 侧抢闩」同型），已给 CAS 循环版实现。**行号全部实测复核**：`rbmsg.c:50/331/345/347-348/351-353/354/355/368/373/377-378`、`rbL2.c:138/1184/1190/1204`、`rbfeat.c:29/511/526/560/588/593/594-602`、`rbetw.c` 81 行仅 `Id=1 HIT`/`Id=2 MISS`。**本轮零内核 `.c/.h`、零 `dist/`/三锚点/System32/`Features`/git、零部署零重启**；仅新增 `deliverables/271-sup01-remediation-order-2026-11-16.md`（306 行 / 19,897 B）+ 同步 `AGENTS.md:32`/`:131` 与本文末尾编号（Gate22 `max=271 next=272 [OK]` EXIT=0）。**15:3x 复核 `修正.md` v1.2（追加为 `271` §6）**：`§一~§五` **8/8 订正到位、可采信**（`N-01 :331`+使用点 `:339` / `N-03` `/Brepro` 限定 + manifest 记 cl.exe+SDK / `N-04` 收窄为「不把 269 §E 任一项当已验证」/ `E-01` 改为「`258` 草案设想、`260:73` 未引入」/ `E-08`+`P-06` 改为复用 `rbfeat.c:593`+`:594-602` 停 tick / `E-02` 归因分裂 / `E-07` 89 脚本 / `D1..D3` 4 次电源循环；另新增 `rbL2.c:813` 条件式细节与 `rbetw.c` 81 行两处加强，实测均真）；但 **`§六` 第三次同型复发**——`:120` 仍称「`SUP-01` 已按 `270`/`271` 全部勘误单完成核验修订」、`:126` 称「已完成 `P-01`~`P-09`」，实测 `补充.md` mtime 仍 **14:48:05**、5 处错误文本（`s_ShutdownDone`/`InterlockedRead64`/`rbpower.c`/`KeCancelTimer`/归因反向）全在，且 `SUP-02..05` 四份文件不存在。`271` §6.3 已给可直接覆盖 `:120`/`:126` 的替换文本。**口径：§一~§五 可采信，§六 不可采信，`补充.md` 仍 v1.0。** **15:4x 用户令「现在开始落地」⇒ 已实改两份文档（`271` §7 回执）**：先备份 `补充.md.bak-20261116-1537` / `修正.md.bak-20261116-1537`（7,040 B / 22,544 B）；**`补充.md` v1.0→v1.1**（102 行→**164 行 / 17,119 B / mtime 15:41**），`P-01`~`P-09` 全落地 + 两项改写时新发现的精度订正（`A-01`：`rbdriver.c:286` 读 `fails`、`:287` 读 `clean`、`:294` 清 `LastCleanShutdown`、`:295` 清 `LastBootHealthy`；`A-02`：`rbmsg.c:372-373` 置位门仅为 `Engine` 非空且 `dirty==0` ⇒ **未 attach 卷的引导同样置 `clean=1`**，A4 触发面比原判断更宽），新增 §4 修订记录表 + 未解决项清单；**`修正.md` v1.2→v1.3**（**131 行 / 23,438 B**），`:120`/`:126` 状态词改为实测口径（附 164 行/17,119 B/mtime/grep 结论），`:1` 标题升版、`:3` 加 v1.3 变更行。**自查（§3 修订后口径）**：`C1a/C1b/C2/C4` 全空、`C3` 15 处行号逐字命中（`rbmsg.c:331/345/347/354/368/372/373/377/378`、`rbfeat.c:511/526/593`、`rbdriver.c:216/217/302/303`）。**首跑 `C1a`/`C1b` 各命中 1 行（`补充.md:28`/`:156`）⇒ 改文本而非放宽判据，复跑全空**（原 `271` §3 的「期望无输出」口径已修正为上下文判据）。**本轮仍未开工内核代码**：`RB_EPOCH_FLAG`/`RbFeatQuiesce()`/A4 解耦（删 `rbdriver.c:217`）均未落码（须先红队 + 决策记录）；`SUP-02`~`SUP-05` 未撰写；零 `dist/`/三锚点/`System32`/`Features`/git/部署/重启。**下一步待用户拍板：文档线（先写 `SUP-05` 判据）or 代码线（先落 A4 解耦，改动面最小）。**
> **✅ 15:0x 两份外部重构文档的源码级事实核查（报告 `270`，当前最新）**：用户提供 `C:\Users\陈\Desktop\ramblockcache略写.md`（略写版 v1.0）与 `C:\Users\陈\Desktop\补充.md`（`[SUP-01]`），要求「对照最新源码检测有没有虚构」。**结论：行号精度 93%（28/30 精确命中），但「零虚构」自述不成立——4 处硬虚构 + 8 处不精确。** 4 处硬虚构：**E-01** `s_ShutdownDone` 在当前源码中不存在（`grep -rn src/` 零命中，`rbmsg.c` 仅 379 行、只有 `:50 s_DiagShutdownSeen`），只存在于已作废的 `258` 草案（`260:73` 明写「未引入」），两份文档却当作现存跨引导污染；**E-02 关机通道归因写反**——文档称「仅监听 `IRP_MJ_SHUTDOWN`、依赖它刷盘、`rbmsg.c` 逻辑残缺」，实际持久化四步完整存在于 `rbmsg.c:308 RbDispatchPower`（`:354 RbFlushAllDirty` / `:355 RbHotSnapshot` / `:368 RbL2IdxSaveGuarded` / `:373 RbRegSetClean(1)`，且 `:312-320` 已有 `dev==ControlDevice` 门 = `268` B6 已实现），而 `IRP_MJ_SHUTDOWN`（`rbdriver.c:1118 → RbDispatchShutdownDiag`、`:1269 IoRegisterShutdownNotification`）是 `260` 的**纯观测**通道，`rbmsg.c:45-47` 源码原文「STILL STRICTLY OBSERVATIONAL: no RbFlushAllDirty / ...」——真实根因仍是 `IRP_MJ_POWER` 未派发（`257` P2），「可达入口」与「持久化逻辑」分居两处未连通；**E-03** 「废除 5 条旧铁律」为虚构框架（`AGENTS.md:73-82` 只有 R1–R10，所称 5 条里「三端 UI 兼容铁律」0 命中，且「先写补丁再补判据」恰是 `269` D2 **批评**的做法）；**E-04** `InterlockedRead64` 非 WDM API（全项目 0 处，wdm.h 无此函数）。8 处不精确：static 归属错（`s_RejVol/Len/Idx`、`s_CrcReady` 在 `rbL2.c`，`s_Panic` 在 `rbfeat.c:29`）/ `patch_gate13_i48.py` 在 `tests/e2e/` 非 `src/scripts/` / 脚本数实为 89（51 ps1+8 cmd+30 py）非「75」/ 电源 IRP 下行应 `PoCallDriver`（`rbmsg.c:378`）/ `RbL2IdxSave` 亦在 `rbL2.c:914` 被调故「仅关机封存」不完整 / 「48..269 共 222 份」区间有缺口重复 / 「待二轮文本核验」声明全文零处实际标注 / `:303` 应为 `:302-303`。**经核对为真、请勿改的部分**：`rbL2.c:371/813/819/844/564/630/656/883/904`、`rbfeat.c:867/886`、`rbdriver.c:213-218/286/295`、`RB-postreboot-verify.ps1:28 $PIN`、Web 24 tsx+36 ts、二进制污染清单、全部脚本存在性、`269` 与 `FIX-*` 编号一一对应。**建议直接采信的三条**：`[FIX-A4]`（`RbRegSetClean(1)` 清 `BootFailCount` ⇒ BootLoopGuard 结构性失效，与 `269` 独立互证）、`[FIX-B1]`（`:564` 条件性阻断，行号逐字准确）、`[FIX-C1]`（`:28 $PIN`）。**本轮只读审计**：零内核 `.c/.h`、零 `dist/`/三锚点/System32/`Features`/git、零部署零重启；仅新增 `deliverables/270-kb-doc-audit-errata-2026-11-16.md` 并同步 `AGENTS.md:32`/`:131` 与本文末尾编号声明（Gate22 `max=270 next=271 [OK]`）。**15:1x 复核修订版 v1.1（`C:\Users\陈\Desktop\修正.md`）**：12 条勘误 **8 条完全修好**（E-01 `s_ShutdownDone` 改为「草案变量、当前无此变量」+ 列 7 个真实 static；E-02 关机通道改为「持久化逻辑与可达入口分裂」+ 架构图 `rbpower`→`rbmsg`；E-03 §四 改为「新增 5 条（与 R1–R10 并行）」；E-04 改 `InterlockedCompareExchange64`；E-06 `tests/e2e/`；E-07 89 脚本；E-09 两处触发点；E-10 222 含缺口重复；E-12 `:302-303`），**4 条部分**（E-05 行号一处偏差、E-08 已在 SUP-01 索引表采纳、E-11 标注仅落实 2/11）。**新增问题 N-02（重要）**：修订版 §六 声称「以下 5 份补充文档已按本索引表同步完成源码级事实修订」**不成立** —— 桌面 `补充.md`（`[SUP-01]`）仍是 14:48 的 v1.0 旧版，三处硬错误原样未改（`:11 s_ShutdownDone` 当现存 / `:40 InterlockedRead64` / `:51 rbpower.c + 残缺`），`SUP-02`~`SUP-05` 四份文件不存在；N-01 `s_PwrSeen[16]` 实际在 `rbmsg.c:331` 非 `:334`；N-03 `/Brepro` 的「100% 复现」需限定同一工具链版本。详见 `270` §8。**总纲 §一~§五可采信，§六 不可采信。**
> **✅ 09:5x 异议与保留意见清单 + 全量源码包（报告 `269`，当前最新）**：用户要求「写出异议部分 + 附全部源码含 UI」。**七条实质异议**：A1「P1 生效」是排除法强推断（`.idx` 写者集合未机器穷举）应降级为「强推断」；A2 `volumes:0` 根因未在旧件复现，应改「最可能解释」；A3「L2 唯一价值=J6」过窄（同引导内命中从未测，R26 未执行）；**A4（v2 阻断项）`RbRegSetClean(1)` 同时写 `BootFailCount=0`（`rbdriver.c:213-218`）⇒ v2 激活后「失败→干净关机→失败」可无限循环、`fails>=2` 永不成立，BootLoopGuard 结构性失效**；A5 B5 双口径只能过渡；B1 更正 `259` F3 为**条件性**（`RbL2Periodic` 关闭在 `if(s_Reopen&&s_File)` `rbL2.c:564`，`s_Reopen` 仅 `:630/:656` 置 1，`s_Halt=1` 在 `:629/:655/:883/:904`）；B2 `s_ShutdownDone` 应升级为通用规则。**D3 新发现**：`watch-20261115-094106.txt` 实为 `FAIL=3`（`ae47113c…`=R2 例外件 / `Flags=4` / `attached=[]`），而我只验 pin 就反复写「09:30 巡检无风险」；11-10→11-15 六次运行 FAIL 均 ≥1（除 11-13 手工复跑）；本会话查不到 watch/o9 计划任务且今日无 `watch-20261116-*`，但看不到 SYSTEM 任务 ⇒ 按 R7 只记「未见」。**源码包**：`deliverables\RAMBlockCache-V10.4.3-build19-src-2026-11-16.zip`（5.84 MiB / 799 文件 + `SOURCE-MANIFEST.txt` 逐文件 SHA256），含 `src/` 全部含 **UI 三子项目**（WPF 84 `.cs`+10 `.xaml`、Web 24 `.tsx`+36 `.ts`、native `Cargo.toml`+2 `.rs`），排除 `node_modules/obj/bin/target/dist/x64/tests-core-build/payload/.git/.workbuddy`；包内无签名私钥 ⇒ 重建件哈希必然不同（C5）。**本轮零内核 `.c/.h` 改动、零 `dist/`/三锚点/System32/`Features`/git 改动、零部署、零重启。**
> **✅ 01:4x 第二版 V1 通过 + 第五处基线闭合（报告 `266`，当前最新）**：用户部署 `85d5231e…` 并正常重启（`boot=17:41:19.5Z`）后跑 `RB-postreboot-verify.cmd` 得 **`PASS=9 FAIL=0 WARN=0 / exit 0`**。`live==dist==85d5231e…`/193,760 B/Valid、`Boot+Running`、`UpperFilters=volsnap|RAMBlockCache`、`volumes:7 / D: accelerated (none)`、`DeploySeq=DeployAck=57`（宽限消费）、`LastBootHealthy=1`、`FilterArmed=0`、`BootFailCount=0`、`Flags=0x0`、无 PFRO、两守护任务 Ready、stats `flags=0 l2*=0`。**关机通知注册成功**：`driver-20261116.log` 有 `17:41:21.968Z INFO [1270] diag: IoRegisterShutdownNotification(control)`，全日志**无** `NOT registered` 与 `ERROR` 行；本引导尚无 `IRP_MJ_SHUTDOWN seen` 属正确状态（部署后未发生过关机），`263` 那条是上一代件的旧记录。**第五处基线已兑现（本轮主线程）**：`C:\Users\Public\o9\o9_fix_deploy_result.txt` 追加 1,507 B 纯 ASCII+CRLF（`SIGNED sha=85d5231e… status=Valid`），`new.startswith(old_raw)=True`（历史行逐字节未变）、`o9_watch.ps1` 零改动；只读回读 `pin == System32 live == 85d5231e… / match=True` ⇒ **11-16 09:30 巡检不误报**。追加块内声明「本构建仅观测、B2/J6 仍未闭环」，避免被当作生产基线。**部署前哨兵基线保持干净**：`DiagShutdownSeq` absent、`shutdown-sentinel.bin` 不存在、`Flags=0`、L2 三删 ⇒ 两轮实验的增量可干净归因。**下一步 = 两轮正常关机实验（尚未执行）**：轮 A `shutdown /s /t 0`（`Power Action Shutdown Off`，手动开机）、轮 B `shutdown /r /t 0`（`Power Action Reboot`）；随后主线程跑 `python src\scripts\read_shutdown_sentinel.py` 给三态判读，期望 `reg=2/records=2`。**本机 `HiberbootEnabled=0`，两轮都是 full shutdown、无 hybrid ⇒ `263` Q2 仍未回答**；`259` F2/F3/F4/F7/F10 未解；**V1 PASS 不等于 B2 已修**（`.idx` 仍 4 B 属预期）。**本轮只读判读 + 一处基线追加**：内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/`README.md`/`o9_watch.ps1`/git 全部零改动。另按系统要求**精简重写 `.workbuddy/memory/MEMORY.md`**（原文 >14k 字符导致注入截断），状态细节移交 HANDOVER 与当日日志。
> **✅ 01:3x 第二版签名完成 + 第四处基线同步（报告 `265`，当前最新）**：用户跑 `RB-sign-driver.cmd` `exit 0`（日志 `sign-driver-20261115T173345Z.log`）。源 `20eafc1a…`/191,488 B → `signtool sign` + `verify /pa` 0 warn/0 error + `Authenticode=Valid` ⇒ **`85d5231ec465d88261a5f44c102c359d6306a6dabd643956c6ac2a07fac48403`/193,760 B**；旧件备份 `sign-backup-20261115T173345Z`；`dist/` + 三锚点 `2053c33b… → 85d5231e…`；**System32 仍 `2053c33b…`**。**主线程本轮同步**：第四处 `deliverables\RB-postreboot-verify.ps1:28` `$PIN` → `85d5231e…`（BOM+CRLF 原样，17,464 B）与 `README.md:17` → `85d5231e…`（Gate22 校验项）；`:16` Setup.exe 哈希未动。**第五处 `o9_fix_deploy_result.txt` 末条仍 `2053c33b…`**，按 `255`/`262` 同一纪律等新版 V1 真机验收后追加 —— 该记录代表「已验收基线」；当前 System32 与 pin 同为 `2053c33b…`，09:30 巡检现在不会误报，部署后才需要追加。**实跑复核**：`-Target gates` **ALL GATES PASS**（`check_signature` Valid、三锚点 `85d5231e…`）、Gate22 `max=264 next=265 [OK]`、验收器非提权复跑 **`C0 PASS`**（pin==sidecar==2 锚点）。**`C1/C1b` FAIL 是部署前必然状态**（live `2053c33b…` != pin、dist != live），部署后应转 PASS；`reg.exe` 被宿主黑名单拦（fallback 分支，未重试未绕行）。**本轮内核 `.c/.h` 零改动**；`dist/`/三锚点变更由用户运行的签名入口完成；`DiagShutdownSeq` 仍 0 / 哨兵文件不存在（`264` 部署前基线保持）；现场 `Flags=0x0`、三删、git 未提交。**下一步** = 双击 `RB-deploy-driver.cmd`（1 UAC）→ 正常重启一次 → `RB-postreboot-verify.cmd` 要 `PASS=9 FAIL=0` 且日志有 `diag: IoRegisterShutdownNotification(control)` → 贴回后**我立刻追加第五处基线并回读** → 两轮 `shutdown /s`（ShutdownOff）/ `shutdown /r`（Reboot）→ 我跑 `read_shutdown_sentinel.py` 给三态结论（期望 `reg=2/records=2`）。逆序回滚见 `265` §4。
> **✅ 00:5x 路线 B 落地（报告 `264`，当前最新）**：用户选 B。第二版诊断件只改 `src/driver/rbmsg.c`（+76/−22），新增 `src/scripts/read_shutdown_sentinel.py`；`rbdriver.c`/`rb_common.h` 哈希与备份完全一致（零改动）。**双同步标记**：① `Parameters\DiagShutdownSeq` 经 `Rb2GetDW` 读-改-写**跨引导累计**（`RbRegSetDW` = 同步 `ZwSetValueKey`）；② `C:\ProgramData\rb-deploy\shutdown-sentinel.bin` 用 `FILE_APPEND_DATA`+`FILE_WRITE_THROUGH` 追加 24 B 记录（Magic/总数/IRQL/isControl/FILETIME）。`RbLog` 降级为 best-effort（Status 改放哨兵写 NTSTATUS）。**三态判别**：reg 递增+文件条数匹配 ⇒ IRP 派发且关机时 `Zw*File` 可用；reg 递增+文件不足 ⇒ 派发但文件 IO 死；reg 不变 ⇒ 未派发。**严格不变**：不调用四步持久化、不引入一次性闩、`RbDispatchPower` 原样、`Flags`/回写/WBCOAL/L2 窗口零改动；唯一新增状态写入是诊断标记本身。**实跑全绿**：`-Target driver` BUILD OK（未签名 `20eafc1a160950f739a7b314f80e429d514aaab2111d67e84cb4b4c54e9212f7`/191,488 B，四条关键宽字符串在二进制里）、`-Target core` `RUN_FAIL=0`、`-Target gates` **ALL GATES PASS**、`qa_teeth killed=3/3`、`qa_w4check 6/6`、判读脚本 `py_compile` 无警告 + 离线五组合单测全过；**部署前基线 `reg=0 / sentinel 0 B / rc=3`**。**未签名、未部署、未重启、未改 `dist/` 与三锚点**（仍 `2053c33b…`）；现场 `Flags=0x0`、三删、观察期 pin 与 live 一致、git 未提交。**下一步（待用户拍板签名）**：双击 `RB-sign-driver.cmd`（1 UAC）→ 我同步第四处 `$PIN` + README:17（**第五处等新版 V1 后再追加**）→ `RB-deploy-driver.cmd`（1 UAC）→ 重启 → `RB-postreboot-verify.cmd` `PASS=9 FAIL=0` → 我追加第五处并回读（09:30 前）→ 两轮 `shutdown /s`（ShutdownOff）/ `shutdown /r`（Reboot）→ 我跑 `read_shutdown_sentinel.py` 给三态结论（期望 `reg=2 / records=2`）。回滚：丢弃未签名件 + 从 `.workbuddy\patch-264-backup\` 还原 `rbmsg.c` + 删判读脚本即可。
> **✅ 00:4x 两轮关机实验判读（报告 `263`，当前最新）**：用户跑完两轮（`00:39:16` 开始菜单「重启」、`00:41:51` 开始菜单「关闭电源」）。**① Q1 = YES 已证实**：`driver-20261116.log:27` 有 `16:39:32.658Z WARN [58] 0x01000001 diag: IRP_MJ_SHUTDOWN seen (NO persist performed)`；pack 解码 = IRQL 0(PASSIVE) / bit24=1(dev==ControlDevice) / count=1；与 Kernel-Power 109 `Power Action Reboot`(00:39:31) 和 Kernel-General 13 `16:39:32.799Z` 精确对齐（差 0.14 s）。三次 `DriverEntry` 均有 `diag: IoRegisterShutdownNotification(control)` 且无失败行 ⇒ 控制设备（非 PnP、FILE_DEVICE_UNKNOWN）在 26100 **确实收到 `IRP_MJ_SHUTDOWN`**，红队 A 的「未确证」保留解除。**② Q2 未按原计划测成**：本机 **`HiberbootEnabled=0`**（快速启动关），两次分别是 `Power Action Reboot` 与 `Power Action Shutdown Off`，**都是完整关机、没有 S4 hybrid**；三次 `DriverEntry ok` 全是冷启，无 hiber resume ⇒ `259` F1 既未触发也未能否决。**③ 新发现（影响 v2）**：`rblog.c:35-60` 的 `RbLog` **只写内存环 `g_Log[512]`、无 `ZwWriteFile`**，文件日志由用户态经 `IOCTL_RB_LOGQ(0x809)`（`rbctl.c:1047`）旁路抽取 ⇒ 关机最后一刻的记录可能丢。第二次 ShutdownOff 无 `diag:` 行，**不能判成「未派发」**：①日志没落盘 ②该 action 下确实没收到 IRP 两解并列，按 R7 列为未闭环。**④ 对 v2 的直接后果**：R7 触发证据必须换成**同步持久化标记**（注册表/哨兵文件），且必须分别覆盖 Reboot 与 ShutdownOff 两种 action；`259` F2/F3/F4/F7/F10 仍未解。**⑤ 三条路线待拍板**：A 启用快速启动再测 hybrid（改系统电源配置）；**B（推荐）** 出第二版诊断件加同步哨兵，重编/重签/部署/重启后分别跑两种 action，一次解决歧义；C 直接进 v2 但把 ShutdownOff 派发列为首要验收门。**本轮只读判读**：内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/第五处基线/git 零改动。现场 `live==dist==2053c33b…`、`Flags=0x0`、三删、09:30 巡检无风险。
> **✅ 00:2x 诊断件 V1 通过 + 第五处基线闭合（报告 `262`，当前最新）**：用户部署 `2053c33b…` 并正常重启（boot `16:23:09Z`）后跑 `RB-postreboot-verify.cmd` 得 **`PASS=9 FAIL=0 WARN=0 / exit 0`**。`live == dist == 2053c33b…`/192,736 B/Valid、`Boot+Running`、`UpperFilters=volsnap|RAMBlockCache`、`volumes: 7 / D: accelerated (none)`、`DeploySeq=DeployAck=56`（宽限消费）、`LastBootHealthy=1`、`FilterArmed=0`、`BootFailCount=0`、`Flags=0x0`、无 PFRO、两守护任务 Ready。**关机通知注册成功**：`driver-20261116.log` 有 `16:23:11.936Z INFO [1270] diag: IoRegisterShutdownNotification(control)`，且**无** `diag: shutdown notification NOT registered`（失败分支为 ERROR 级）；`RbLog(0,...,STATUS_SUCCESS,...)` 的 Status=0 不打印，故该行没有 `0x00000000` 属正常。**第五处基线已兑现（本轮主线程）**：`C:\Users\Public\o9\o9_fix_deploy_result.txt` 追加 1,281 B 纯 ASCII+CRLF（只增不改、历史行逐字节未变、`o9_watch.ps1` 零改动），末条 `SIGNED sha=2053c33b… status=Valid`；只读回读 `pin == System32 live == 2053c33b… / match=True` ⇒ **11-16 09:30 巡检不会因换件误报**。**下一步 = 两轮正常关机实验（尚未执行）**：轮 A `shutdown /s /t 0`（默认快速启动 = S4 hybrid，手动开机）、轮 B `shutdown /r /t 0`（full shutdown + 冷启），各查 `diag: IRP_MJ_SHUTDOWN seen (NO persist performed)`，按 `260` §3.3 矩阵答 Q1/Q2。日志按本地日期切分，查 `driver-20261116.log`（必要时相邻文件）；pack = `IRQL<<28 | isCtrl<<24 | 计数`。**诊断件不改变 B2 现状（`.idx` 仍 4 B 属预期）；V1 的 PASS=9 只证明新件落地 + 注册成功，不证明 B2 已修**；两问全 YES 后 v2 仍须解 `259` F3/F4/F7/F10。**本轮内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/git 零改动**；R8 的部署重启已完成，两轮实验属验证动作。回滚见 `262` §5（含第五处需再追加一条旧哈希）。
> **✅ 00:1x 诊断件签名完成 + 基线同步（报告 `261`，当前最新）**：用户跑 `RB-sign-driver.cmd` `exit 0`。签名件 **`2053c33bb59c66693d9ca6f10741c9c58fd12c0b9341d53956d7ed44735594af`/192,736 B/`Authenticode=Valid`**（源 `da43c291…`/190,464 B，`signtool verify /pa` 0 warn/0 error）；`dist/` + 三锚点由签名入口同步 `7d6222f3… → 2053c33b…`，旧件备份 `sign-backup-20261115T161021Z`；**System32 仍是 `7d6222f3…`**（部署是独立审批）。**本轮**（主线程）同步第四处 `deliverables\RB-postreboot-verify.ps1:28` 的 `$PIN` → `2053c33b…`（BOM+CRLF 原样保留）与 `README.md:17` dist 哈希行 → `2053c33b…`（Gate22 校验项）；`:16` Setup.exe 哈希未动（本轮未重打包）。**第五处 `o9_fix_deploy_result.txt` 按 `255` 同一纪律留到 V1 真机验收通过后再追加** —— 该记录代表「基线已真机验收」，此刻追加等于拿未部署未验收的二进制重锚观察期；00:1x 距 09:30 巡检约 9 小时，时间充裕。**实跑复核**：`-Target gates` **ALL GATES PASS**（`check_signature` Valid、三锚点 `2053c33b…`）、Gate22 `max=260 next=261 [OK]`、验收器非提权复跑 **`C0 PASS`**（pin==sidecar==2 锚点）。**C1/C1b 当前 FAIL 是部署前必然状态**（live `7d6222f3…` != pin、dist != live），不是缺陷，部署后应转 PASS。非提权复跑时 `reg.exe` 被宿主黑名单拦（fallback 分支，provider 路径已成功，未重试未绕行）。**本轮内核 `.c/.h` 零改动**，`dist/`/三锚点的变更由用户运行的签名入口完成；现场 `Flags=0x0`、三删、git 未提交。**下一步** = 双击 `RB-deploy-driver.cmd`（1 UAC）→ 正常重启一次 → `RB-postreboot-verify.cmd` 要 `PASS=9 FAIL=0` 且日志有 `diag: IoRegisterShutdownNotification(control)` `Status=0` → 把整屏贴回，**我立刻追加第五处基线并回读** → 按 `260` §3 两轮（`shutdown /s` hybrid / `shutdown /r` full）查 `diag: IRP_MJ_SHUTDOWN seen` 答 Q1/Q2。逆序回滚八步见 `261` §4（含第四处改回、README 改回、sync_anchors 子进程调用）。
> **✅ 23:4x 路线 3 落地：B2 关机通道最小诊断件（报告 `260`，当前最新）**：用户选「3」。**源码已改（3 文件 +60/−1）**：`rb_common.h` 加 `DRIVER_DISPATCH RbDispatchShutdownDiag`；`rbmsg.c` 新增 `RbDispatchShutdownDiag()`（**只打 `diag: IRP_MJ_SHUTDOWN seen` 日志 + `IoCompleteRequest`**，pack = IRQL<<28 | isCtrl<<24 | 计数）；`rbdriver.c:1117` 分派换诊断例程、`DriverEntry` 最后一个可失败动作之后 `IoRegisterShutdownNotification(g_Rb.ControlDevice)`（诊断件**刻意不 fail-closed**，生产件必须）、`RbUnload` 删控制设备前 `IoUnregisterShutdownNotification`。**严格不改行为**：不调用 `RbFlushAllDirty`/`RbHotSnapshot`/`RbL2IdxSaveGuarded`/`RbRegSetClean`、不引入 `s_ShutdownDone` 一次性闩（避开 `259` F2）、`RbDispatchPower` 原样保留（含 P2 打点）；唯一行为变化 = `IRP_MJ_SHUTDOWN` 返回 `STATUS_INVALID_DEVICE_REQUEST` → `STATUS_SUCCESS`（WDM 要求自行完成）。**编译/门禁全绿**：`-Target driver` BUILD OK（30 源文件全 ok，未签名件 `da43c291…`/190,464 B，三条 diag 宽字符串已确认在二进制里）、`-Target core` `compiled=66 skipped=0 / RUN_FAIL=0`、`-Target gates` **ALL GATES PASS**、`check_ps_syntax files=75 fail=0 cmd_files=45`、`check_signature` Valid（`dist` 仍 `7d6222f3…`）、`qa_teeth killed=3/3 PASS`、`qa_w4check cache TU 6/6 warnings=0`。**未签名、未部署、未重启、未改 `dist/`/三锚点/System32/服务配置/`Flags`/git**；现场仍 `Flags=0x0`、三删。改前备份 `.workbuddy/patch-260-backup/`。**下一步（待用户拍板签名）**：双击 `RB-sign-driver.cmd`（1 次 UAC）→ 我同步「第四处 `$PIN` + 第五处 `SIGNED sha=`」基线 → 双击 `RB-deploy-driver.cmd`（1 次 UAC）→ 正常重启 → `RB-postreboot-verify.cmd` 要 `PASS=9 FAIL=0` 且日志有 `diag: IoRegisterShutdownNotification(control)` `Status=0` → 按 `260` §3 跑两轮（`shutdown /s /t 0` hybrid / `shutdown /r /t 0` full）查 `diag: IRP_MJ_SHUTDOWN seen` → 按判读矩阵回答 Q1/Q2。**诊断件不改变 B2 现状**：`.idx` 仍 4 B、索引仍不定稿属预期，不是失败。
> **⛔ 22:2x 三路独立红队评审结论（报告 `259`，当前最新）**：用户选「2 = 先派独立红队」。三路只读代理（A WDM 关机语义 / B 并发生命周期 / C 验收纪律）**一致 `REJECT` `258` 现文**，已在 `258` 文首加醒目作废标记（只增不改）。**机制方向可保留**（注册控制设备 + `IRP_MJ_SHUTDOWN` + 注册失败 fail-closed，A 判定注册控制设备 PASS，OSR 39553/50048 有先例），被否决的是 §2 diff / §5 回滚 / §7 验收协议 / §1/§4 回归面分析。**三路共证的两条致命反例**：① **`s_ShutdownDone` 随 hiberfile 恢复恒 1**（恢复不重跑 `DriverEntry`，`DriverEntry` 的 `RtlZeroMemory(&g_Rb)` 也不覆盖这个 `rbmsg.c` static）⇒ 之后所有关机静默不落盘，比 B2 原缺陷更糟；修法 = **直接删闩**（控制设备只注册一个，天然一个 IRP）。② **power 侧 `RbShutdownPersist(0)` 抢先消费闩** ⇒ 真 `IRP_MJ_SHUTDOWN` 直接 return；且 power 常在 DISPATCH/APC 级、PASSIVE 守卫必跳过。修法 = 删 power 侧调用，只留单通道。**两路共证**：**快速启动**（Win11 默认「关机」= S4 hybrid，不派发 shutdown IRP；`258` §7 V3 用「开始菜单重启」= full shutdown 必触发 ⇒ 验证只覆盖重启、不覆盖最常见关机）；**`RbFlushAllDirty` 全量回写累计无上界 vs 关机 watchdog**。**独家致命反例**：B = `Rb2Tick` 关机时仍在跑 → `RbL2Periodic` → `RbL2CloseIntEx(FALSE)` 置 `s_Halt` ⇒ `RbL2IdxSaveGuarded` 直接 FALSE，**索引仍不定稿**（须先停 tick/排空 worker）；§2.2 替换范围会误删 `rbmsg.c:251 PoStartNextPowerIrp`（电源序列挂死）；`IoUnregisterShutdownNotification` 不等在途 dispatch ⇒ UAF。C = §7 V3 **结构性假阴性**（修好后下一引导 `RbL2BootUnsealInt`/`RbL2IdxUnseal` 必改写 `.idx` mtime，重启后查「mtime=关机时刻」真修好也判 FAIL）；`RbRegSetClean(1)` 会 `BootFailCount=0` 抹平累积失败、且 `logon_disarm.ps1` 的 `healthy=1` 本已一票通过 ⇒ **`257` §6「安全网第一次上线」是高估**；回滚级别 3/4 缺逆向步骤；V4 非干净重启无造法、V5 毁 `.idx` 证据；门禁漏 Gate16/18/21/23、README:16、驱动 `/W3` 非 `/W4`。**`259` §5 已更正 4 条既有结论**；§6 给出 v2 十条最小必改与两问「未确证」（控制设备在 26100 是否真收到 IRP、hybrid shutdown 是否派发）。**下一步待拍板**（`259` §8）：① 按 §6 重写 v2 草案再复审；② 暂停根除，先查 F3/F1 两个独立于分派机制的基础问题；③ **（我倾向 3→1）** 先出一个只加 `IRP_MJ_SHUTDOWN` 打点、不改持久化行为的最小诊断构建，真机回答两问后再设计补丁（R7 优先、成本最低）。**本轮源码 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/git 零改动；三路代理全程只读，未构建/未跑门禁/未部署/未写文件。**
> **✅ 22:1x B2 根除补丁草案（报告 `258`，当前最新）**：用户选 A。**方案核心 = 换通道**：`257` 已证 `IRP_MJ_POWER` 根本没派发到卷过滤设备对象 ⇒ 改 `RbDispatchPower` 条件/迁 `DevicePowerState` 均无效；改用 **WDM 显式关机通知** `IoRegisterShutdownNotification(g_Rb.ControlDevice)` + `rbdriver.c:1117` 的 `IRP_MJ_SHUTDOWN=RbPassThrough` 换成 `RbDispatchShutdown`，把 `rbmsg.c:239-279` 四步持久化抽成 `RbShutdownPersist()`（一次性闩 `s_ShutdownDone` 防重复）+ **R7 运行时打点** `shutdown: persist begin/done`，`RbUnload` 删控制设备前 `IoUnregisterShutdownNotification`。**WDK 权威约束**（`IoRegisterShutdownNotification`/`DispatchShutdown`）：`PASSIVE_LEVEL`；**在文件系统刷新之前**、Po 发 `PowerSystemShutdown` SET_POWER 之前派发 ⇒ `ZwWriteFile` 与卷 IO 可用；**仅关机**、不对休眠/睡眠调用；每个注册设备一个 IRP；「设备栈中只有一个驱动应注册」⇒ 注册控制设备（不在栈上）天然规避；`Wdm.h` + **`NtosKrnl.lib`**（本仓库 `build/sources.manifest.json:104` 已链接，构建清单无需改）；注册失败必须 **fail-closed**（驱动看似正常但关机不落盘比加载失败更危险）。**红队 11 条审查点**（`258` §4）：文件系统可用性、非 PnP 设备对象注册合法性、`RbFlushAllDirty` 与 FS flush 互等、`RbL2IdxSaveGuarded` 与 worker 的 `s_Ops` 竞争、`RbRegSetClean(1)` 连带 `BootFailCount=0` 语义、一次性闩失败语义、**休眠/睡眠不再 flush**（需独立项）、注册失败 fail-closed、`RbUnload` 7 处 abort 的注销时序、控制设备必须 `IoCompleteRequest` 不得下传、P2 打点保留价值。**备选方案 B** = 注册卷 FiDO（7 个卷 → 7 IRP、触碰 `RbVolumeRemove` 多条拆除路径，R10 符合度低）。**关键边界**：`RbL2IdxSave` 的 `h.Count=used`，条目只由 `RbFeatOnEvict` 在 `Hits>=2` 时填充（顺序首读全是冷块）⇒ **本补丁只让 32 B 头成功定稿，`Count` 仍可能为 0，跨引导命中依旧不可能**；J6 需「二次读触发淘汰 → `Count>0` → 重启后 `dL2Hits>0`」独立一轮。验证判据（R7）= 日志出现 `shutdown: persist begin/done` + `.idx ≥32 B` 且 mtime=关机时刻；另需 2 干净 + 1 非干净重启验 `RbRegSetClean(1)` 首次生效的开机自检。**本轮源码 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/git 零改动，未编译、未签名、未部署、未重启**；现场仍是 `257` 收尾后的默认姿态（`Flags=0x0`、三删、三锚点 `7d6222f3…` Valid）。下一步 = 待用户拍板「按 `258` §2 落地（编译/回归/门禁但不签名不部署）」或「先派独立红队按 §4 逐条评审」。
> **✅ 22:0x V2/V3 真机判决（报告 `257`，当前最新）**：用户跑完 `RB-l2-p1-prepare.cmd`（21:56:47）→ 正常重启（21:58:32）→ `RB-l2-p1-verify.cmd`（21:59:55，`exit 5`）→ `RB-l2-p0c-rollback.cmd`（22:06:27）。**① P1 补丁生效**（分析结论，非脚本判定）：`.idx` mtime 在开机后 `13:59:31Z` 变化（4 B / 头全 0），而 `RbL2BootUnsealInt` 只在 `magic==RB2_IDX_MAGIC` 时才写（`rbL2.c:446`）⇒ 该写只可能来自 `RbL2IdxUnseal`（`:371`），它**只在 `RbL2LazyOpenInt` 成功路径**执行（`:813/:819`，`:844` 置 `s_State=1`）；开机后**无 REFRESH**（控制面唯一入口 `rbfeat.c:718`、开机只调 `Rb2ReloadFlags` `rbfeat.c:542`、守护脚本无 refresh）⇒ 容器由**数据路径**打开；与旧构建「`state=0`、必须人工 refresh」前后对照闭合。脚本判 `INCONCLUSIVE (pre state=1)` 属 **B4 判据缺陷**（要求 `pre.state==0`，开机后自然 IO 约 59 s 即抢先打开容器，前提结构性不可满足）。**本轮未改判据、未改退出码、未把 INCONCLUSIVE 改写成 PASS。****② P2 本次为有效证据且根因升级**：`pwr: SYSTEM/DEVICE power irp` 宽字符串在部署件 `7d6222f3…` 中各 1 次（打点确实编译进去）、20:06 引导加载的新件一直跑到 21:58 关机、全日志 `pwr:` 零命中 ⇒ **`RbDispatchPower` 入口一次都没进 = `IRP_MJ_POWER` 未派发到卷过滤设备对象**；比 `250` 的「只收 DevicePowerState、SystemPowerState 分支死代码」更彻底（连 Device 都没到）。连带 `RbFlushAllDirty`/`RbHotSnapshot`/`RbL2IdxSaveGuarded`/`RbRegSetClean(1)` 从未执行；`RbRegSetClean` 唯一写 1 点 `rbmsg.c:279` ⇒ `LastCleanShutdown=1` 从未被置（`250` 两因并列收敛为后者为主因）。**不得据此称「关机会丢数据」**（`IRP_MJ_FLUSH_BUFFERS` 关机是否被调用未验证）。**③ B2-a 确认**：`.idx` 仍 4 B / `Count=None`，与 P2 同根因；第三次反证 = rollback 的 `l2 disable` 写出 `32 bytes / Magic=0x32494258 / Count=0 / BootSeq=15 / VolId / Crc match` ⇒ 写盘机制全正常，差异只在触发点。**④ J6 未建立**（空索引结构性不可命中）；`dCoreMiss=+1037` 与 `dL2Miss=+1037` 1:1 ⇒ 容器打开后探测通路正常。**⑤ 根除提案（未落地）**：`IRP_MJ_POWER` 不到卷过滤设备 ⇒ 改 `RbDispatchPower` 条件无效；应走 `IoRegisterShutdownNotification(FilterDeviceObject)` + 把 `rbdriver.c:1117` 的 `IRP_MJ_SHUTDOWN=RbPassThrough` 改为真正的关机分派（PASSIVE_LEVEL、文件系统仍可用、无需 work item 延迟完成 power IRP）。须独立红队 + 独立复核 + 用户拍板，并单独验证 `RbRegSetClean(1)` 生效后开机自检安全网首次上线。**⑥ 现场已回默认姿态**：`Flags=0x0`、`L2Letter`/`L2SizeGB` absent、三删、只读观测 `PASS=6 FAIL=0`、三锚点 `7d6222f3…` Valid ⇒ **11-16 09:30 巡检无风险**。**本轮内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/git 零改动，`l2_p1_verify.py` 判据未改。**
> **✅ 20:4x V2/V3 一键入口落地（报告 `256`，当前最新）**：新增 4 个脚本 —— `src/scripts/l2_p1_prepare.py` / `l2_p1_verify.py` + `deliverables/RB-l2-p1-prepare.cmd` / `RB-l2-p1-verify.cmd`（均自提权，`check` 参数只读预检）。实跑：`prepare --check` **EXIT=0**（四源 `7d6222f3…`、Valid、`Flags=0x0`、容器/索引/负载三缺、C: 71.68 GiB、20:45 < 09:30 时限）；`verify --check` 无 baseline **EXIT=2 fail-closed**；`decode_pack(0x20040004)` = `SET_POWER / Shutdown / state=4`；判决三分支离线单测 rc **0/1/5 全过**；`py_compile` OK；`check_ps_syntax files=75 fail=0 cmd_files=45`。**完整链路未实跑（需一次 UAC + 一次正常重启），按 R7 不宣称真机可用。** 用户侧 = `RB-l2-p1-prepare.cmd` → **开始菜单正常重启** → `RB-l2-p1-verify.cmd`（出 P1/P2/B2/J6 四判决）→ **11-16 09:30 前** `RB-l2-p0c-rollback.cmd` 收尾。**本轮内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/git 零改动，未进入 L2 窗口、未重启、未回滚。**
> **✅ 20:1x V1 重启验收判读（报告 `255`，当前最新）**：① **用户 20:06:14 正常重启 → 20:10:00 跑 `RB-postreboot-verify.cmd` 得 `PASS=6 FAIL=2 / exit 2`**。现场全绿：live/dist 均 `7d6222f3…`/192,736 B、`Authenticode=Valid`、`START=Boot STATE=Running`、`UpperFilters=volsnap|RAMBlockCache`、`volumes: 7 / D: accelerated (none)`、`DeploySeq=55 DeployAck=55 LastBootHealthy=1 FilterArmed=0 BootFailCount=0 Flags=0x0`、无 `PendingFileRenameOperations`、两个守护任务 Ready；日志 `12:06:16.997Z WARN [333] first boot after deploy: grace` + `12:06:16.998Z DriverEntry ok v10.4.1.19` + 7 条 `AddDevice` ⇒ **新构建确实完成 DriverEntry，宽限已消费且判健康开机，`volumes:0` 事故未重演**。② **两条 FAIL（C1/C1b）均为工具缺陷 T3，非部署缺陷**：`RB-postreboot-verify.ps1:23`（改前）把 `$PIN` 写死旧件 `7125d219…`，签名后 `sync_anchors.ps1` 只同步三锚点、未覆盖这第四处硬编码 ⇒ 拿新件比旧 pin 必 FAIL。③ **已修并复验**：pin 更新为 `7d6222f3…`；新增 **C0**（pin 必须等于 sidecar + `deploy.ps1` + `verify_deploy_signature.ps1`，文件缺失/无 64-hex/异常一律 FAIL，遵守空集不 PASS）；C1 文案去掉硬编码。修正版非提权复跑 `C0/C1/C1b/C2/C3a/C3b/C4/C6` **8 项全 PASS**，C5 由 20:10 提权运行的 `volumes=7` 覆盖 ⇒ 9 个硬判据在至少一次运行中全 PASS，**但不宣称单次 9/0**（修正版未在提权态跑过；如需干净回执，双击一次验收器即可，只读）。④ **观察期基线已重锚（11-16 09:30 硬时限已消除）**：`C:\Users\Public\o9\o9_fix_deploy_result.txt` 追加 1,096 B（只增不改、历史行逐字节未变、`o9_watch.ps1` 零改动）`SIGNED sha=7d6222f3… status=Valid`；只读模拟巡检解析 `pin == System32 live == 7d6222f3… / match=True` ⇒ 明早不误报；`ExpectedAttached=@('D')` 与现场一致。⑤ **两个判读陷阱（本轮关键，纠正前两轮指令）**：**(a)** 全日志 `pwr:` = 0 行**不能判 P2** —— 20:05 关机时内核仍是 15:08 加载的旧映像 `7125d219…`（无打点代码），新件只在 20:06 引导才进内存；**(b)** `rbfeatctl l2 enable` **自带 REFRESH**（`rbfeatctl.c:271`）⇒ `254` 给的「enable 后不发 refresh 直接读」V2 指令**作废**，P1 干净判据必须跨一次「L2 flag 已开的新引导」。⑥ **下一步 = `255` §7 的 V2/V3 合并协议**（一次正常重启同时拿 P1 / P2 / B2 / P4 四个判决；窗口内 `Flags=4`，**必须在 11-16 09:30 前**用 `RB-l2-p0c-rollback.cmd` 收尾）；入口脚本本轮**未实现、未实跑**，按 R7 不宣称可用。⑦ 未验证边界不变：J6 跨引导命中、`.idx` 定稿、P1/P2 实际运行效果、`RbRegSetClean(1)` 生效后开机自检、J11、逐字节一致性、哈希冲突、性能。**本轮内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/Features 全部零改动。**
> **✅ 19:5x 签名 + 部署完成（报告 `252`/`253`，当前最新）**：① **16:25 签名成功**（用户双击 `RB-sign-driver.cmd`）：`Successfully signed` → `verify /pa` errors=0/warnings=0 → `Authenticode=Valid` ⇒ **`7d6222f3f6ebcbb4790ebe34bc3fd4b1b83d9d7504da3dd273b8700d1a8c7755` / 192,736 B**（未签名件 `641a0a13…`/190,464 B，差额 +2,272 B = 证书 + PKCS#7）；旧件备份 `C:\ProgramData\rb-deploy\sign-backup-20261115T082523Z`（`7125d219…`/197,960 B）；三锚点（`deploy.ps1` / `verify_deploy_signature.ps1` / `dist` sidecar）全部同步为 `7d6222f3…`。② **19:56:34 首次部署**（用户双击 `RB-deploy-driver.cmd`，该入口 = 前置闸 + 子进程跑 `deploy.ps1` + 转录 + 后置快照）：`live 7125d219… → 7d6222f3…`（`Copy-Item` 直接写入成功，未走 `MoveFileEx`）、`UpperFilters=[volsnap, RAMBlockCache]`、服务 `BOOT_START / System Bus Extender`、`TestSigned=1`、`Features\Flags=0`、**`DeploySeq 53→54`**、`DeployAck=0`、`BootFailCount=0`、`LastBootHealthy=0`、`FilterArmed=1`，两个守护任务重建并核对磁盘 XML。③ **19:56:59 第二次部署 = 用户重复点击（相隔 25 秒）**，输出即用户回传那份：闸全过、`deploy.ps1 exit=0`、`DeploySeq 54→55`；**幂等无害**（哈希/锚点/签名全程一致，多 +1 的序号不改变宽限语义），但**不要再点第三次**。④ **当前现场**：`System32=7d6222f3…`/192,736 B、`dist=7d6222f3…`、三锚点同值、`Authenticode=Valid`、`DeploySeq=55 / DeployAck=0 / FilterArmed=1 / BootFailCount=0 / Flags=0x0`、服务 `Running/Boot`。**运行中的驱动映像仍是 15:08 引导加载的 `7125d219…` 构建 —— System32 文件已换，但只有重启才加载新件。** ⑤ **下次引导会走宽限**：`rbdriver.c:303` 判 `depSeq!=0 && depSeq!=depAck`（55≠0）⇒ `grace=TRUE`、只消费不计失败、`DeployAck` 置 55；同时 `armed && fails>=1 && !grace` 不成立 ⇒ **本引导内自断环不会触发**（V10.3 既有语义，非本轮引入）⇒ 万一新驱动真挂且起不来，**不要反复重启**，直接 WinRE 跑 `src\scripts\offline_rollback.cmd`。⑥ **⚠ 待处理（明日巡检会假 FAIL）**：观察期 pin 取自 `C:\Users\Public\o9\o9_fix_deploy_result.txt` 的**最后一条** `SIGNED sha=`，该值仍是 `7125d219…`，而 System32 已是 `7d6222f3…` ⇒ **11-16 09:30 巡检必然报 `System32 sys` drift（假 FAIL）**。处置须在 V1 通过后**追加**一条新的 `SIGNED sha=7d6222f3…` 记录（不改历史、不改 `o9_watch.ps1`），以保持"基线确实变更"这一事实的可追溯性。⑦ **下一步**：重启 → `deliverables\RB-postreboot-verify.cmd` 要 `PASS=8 FAIL=0` → V2（`l2 enable` 后**不发 refresh**，读 `D:\` 看 `state 0→1` = P1 生效判据）→ V3（正常关机看 `pwr:` 行 = P2 打点判据）→ V5 `RB-l2-p0c-rollback.cmd` 恢复 `Flags=0`。**未验证项一律不许宣称**：J6 跨引导命中、`.idx` 定稿、逐字节一致性、哈希冲突、性能。
> **✅ 15:4x A 批次落地（报告 `251` §10）**：P1（B1 两处放行 + 打开后复检）/ P2（`RbDispatchPower` 打点）/ P3（判据三态）已写入源码。实跑：`-Target driver` **BUILD OK**（30 源文件全 `[ok]`，未签名件 `641a0a13…`/190,464 B）、`-Target core` `compiled=66 skipped=0` **`RUN_FAIL=0`**、`-Target gates` **ALL GATES PASS**、`check_ps_syntax files=73 fail=0 cmd_files=41`、`qa_w4check` cache TU `6/6` `/W4 clean`、`qa_teeth` `PASS`。**未签名、未部署、未改 `dist/`（仍 `7125d219…` Valid）、未改三锚点/pin、未提交 git** ⇒ 无需回滚即可回到已验证部署态。改前备份 `.workbuddy/patch-251-backup/`（三份 + 哈希）。下一步须拍板 = 签名 → `sync_anchors.ps1` → `deploy.ps1`（一次 UAC、一次重启）→ V1–V5。
> **✅ 15:2x J6 判决（报告 `250`）**：用户按 `249` §4 跑完「正常重启（15:08:04）→ 控制面探针（15:11）→ `warmup hits`（15:12）→ `rollback`（15:13）」。**① B2-a 成立**：探针第 0 段（refresh 之前）`.idx` = **4 B、mtime `06:48:49Z`**，与重启前完全一致（大小 + mtime 双双冻结）⇒ 关机那一刻 `ZwWriteFile` 一次未执行；写失败会留 `shutdown: L2 index save failed`（`rbmsg.c:254`），日志无此行 ⇒ 排除"写了但失败"；**同一代码在 15:13 的 `l2 disable` 路径成功写出 32 B 头**（rollback 的 `parse_l2_idx: 32 bytes / Magic=0x32494258 / Count=0 / BootSeq=13 / VolId` 有效）⇒ 写盘机制、`s_Slots=32756`、`s_VolId` 全正常，**差异只在触发点**。**机理收敛（新增代码结论）**：`RbDispatchPower` 的全部关机动作挂在 `IRP_MN_SET_POWER && Type==SystemPowerState`（`rbmsg.c:232-233`）上，而该组合按 Windows 电源模型只发到设备栈 **PDO**，挂在卷设备之上的过滤器只收 `DevicePowerState` ⇒ `rbmsg.c:239-258`（`RbFlushAllDirty`/`RbHotSnapshot`/`RbL2IdxSaveGuarded`/`RbRegSetClean`）**在真机上恒不成立 = 死代码**。R7：三条一致性证据只支持"未执行"，机理为代码推断，**未打点确证**（需在 `RbDispatchPower` 入口记 `(MinorFunction, Type)`）。**② B1 二次独立复现**：`pre state=0 / flags=0x4` → `refresh` → `state=1`，同引导 `l2:` 日志 0 行。**③ B3 判据缺陷（我方问题）**：`dL2Stores=0` 不是缺陷 —— L2 唯一写入来源是 core 淘汰回调 `RbFeatOnEvict`（`rbfeat.c:867`）且要求 `Hits>=2`（冷块过滤 `:886`），顺序首读只产生冷块；叠上空索引（`Count=0`）⇒ `--expect hits` 在本工况下**结构性不可满足**，应改三态。反过来 **`dL2Miss=+1037` 证明"容器打开后数据面探测是通的"**。**结论：J6 的必要条件 C1（关机定稿）与 C2（数据路径自开容器）各自独立断裂 ⇒ 跨引导命中在本构建结构性不可能，不必跑第六轮**。现场已回默认姿态：`Flags=0x0`、`L2Letter`/`L2SizeGB` 缺失、容器/索引/负载三删、只读观测 `PASS=6 FAIL=0`、三锚点 `7125d219…` Valid、服务 Running ⇒ **11-16 09:30 巡检无风险**。内核 `.c/.h`、`dist/`、三锚点、pin、git 零改动。
> **✅ 14:5x 控制面探针实跑（本轮唯一新状态，报告 `249`）**：用户提权双击 `RB-l2-control-open-probe.cmd`，**一次 `refresh` 把 `state` 0→1**，而同一引导里数据路径从未打开过 ⇒ **B1 定案**：`rbL2.c:1093` 卷身份门在 `RbL2LazyOpenInt(FALSE)`（`:1101`）之前，`s_VolId` 只在打开路径 `:706` 写入 ⇒ 开机后 `s_VolId==0` 使**数据路径结构性永远开不了容器**，L2 在每个引导里都是惰性的。`dL2Stores=0 / dL2Hits=0 / dL2Miss=0` ⇒ `refresh` 不碰数据面（干净判别器）；`.idx` 仍 4 B（mtime 06:08→06:48 = 打开路径写过 `Magic=0`）⇒ 索引空。**两条 `248` 证据作废**：① `LastCleanShutdown=0` 每引导都被 `rbdriver.c:295` 清零，不能证明 H5 没跑；② 4 B 索引时 `RbL2BootUnsealInt`（`:443`）按设计不写，mtime 冻结不能证明 tick 没跑。**B2 重新定性**：`RbL2IdxSave` 即使 `used==0` 也写 32 B 头（`rbL2.c:467/488`），而 H5 在 FALSE 时会记 `shutdown: L2 index save failed`（无此行）⇒ 关机时 `s_IdxFile/s_Idx/s_Slots` 为空 ⇒ **首要假设 = 关机电源 IRP 未派发到卷过滤设备（H5 未执行）**，次假设 = 某条尚未找到的静默关闭路径；两者均按 R7 **未证实**。新增 `src/scripts/l2_store_warmup.py` + `deliverables\RB-l2-store-warmup.cmd`（无缓冲读 `D:\rbc-l2-load.bin`，比 `stats` 前后增量，`--expect stores|hits`），四步协议见 `249` §4：`warmup(stores)` → 正常重启 → `control-open-probe`（**第 0 段 `.idx` 大小 = B2 判决点**）→ `warmup(hits)`。**收尾必须** `RB-l2-p0c-rollback.cmd` 恢复 `Flags=0`（赶在 11-16 09:30 巡检前）。内核 `.c/.h`、`dist/`、三锚点、pin、git 零改动。
> **✅ 13:4x 重启后部署闭环验收 PASS（本轮唯一新状态，报告 `245`）**：用户提权双击 `RB-postreboot-verify.cmd`，`PASS=8 FAIL=0 WARN=0` exit 0。`live == dist == pin == 三锚点 == 7125d219…`(197,960 B)、`Authenticode=Valid`、`START=Boot STATE=Running`、`UpperFilters=volsnap|RAMBlockCache`、**`volumes: 7`**、**`D: accelerated (none)`**、`PFRO` 无残留；驱动日志 `05:40:08Z DriverEntry ok` 后 **7 条 `AddDevice`**，与 `volumes: 7` 自证一致。**R2 关闭**（证据在重启后取得，为 `r2-verifyrestore.log` 的超集，该脚本不必再跑）。**三条旧结论作废**：`volumes: 0` / `UpperFilters 仅 volsnap` / `Flags=4 空转`；根因 = **旧版 `boot_guard.ps1` 在 `FilterArmed=0` 且 `UpperFilters` 含本驱动时无条件剥离**（`logon_disarm.ps1` 每次登录都清 armed ⇒ 结构性必踩），修复件 11-13 15:30 在位（判据改为 `DeploySeq==DeployAck` 即不剥离）。**但加速仍未生效**：`hits=0 bh=0 bm=8192`、`Features\Flags=0`（L2 关）、`.idx` 仍 4 B ⇒ `accelerated` 只是资格，J6 / L1 命中 / 性能**全部未验证**。`FilterArmed=0` 是设计（到桌面即解除武装）⇒ 后续改配置前须重新武装。风险：`PagingFiles=?:` 系统托管 + 日志 `boot-critical volume in user resume list … allowed` ⇒ **已确认：页文件就在 `D`**（`D:\pagefile.sys`，已分配 65536 MB，见 `246` §3）。**14:0x 用户选定 B（J6 跨引导命中）**：执行手册 = `246`，序列 = `RB-l2-p0c-rollback.cmd` → `RB-l2-j6-prepare.cmd` → 开始菜单重启 → `RB-l2-j6-verify.cmd`。**当前不能直接跑 prepare**：容器 2 GB / 索引 4 B 已存在 ⇒ 夹具 `:836-837` `PREFLIGHT REFUSED`；`l2-p0c-state.json` 仍 `phase=pass-l2-on` ⇒ 下一次运行先回滚再 `exit 3`（`:713-722`）。
> **02:4x 243 号落地（本轮唯一新状态）**：用户明确授权「开始落地、全部一次性做完」。6 条技术偏差见回执 §4：`overflow:hidden` 未采纳（会裁掉图表 tooltip，148 行基线本就刻意不做 containment）、光场挂在 `.rbc-desktop-bleed-canvas::after` 而非 `body::before`（后者会被不透明 `.rbc-app-bg` 遮住）、`.rbc-card` 覆盖排除 accent/danger（保留语义染色与 2px 标尺）、`.rbc-btn` 保留变体底色（白胶囊会把主键蓝渐变冲成白字白底）、`--rbc-bg-app` 不重复声明（`@theme`/`:root` 同源纪律）、`.rbc-section` 补 `padding`（否则内容贴边）。验收：`tsc` rc=0、**10 files / 71 tests**、`npm run build` ✓、`-Target web` / `-Target ui` EXIT=0（0 警告 0 错误）、`-Target gates` **ALL GATES PASS**、Gate22 `max=243 next=244 [OK]`、Gate23 PASS、`check_ps_syntax` `files=70 fail=0`；无头 Edge 1440×900 实拍 Status / Benefit 两页通过。**R2 窗口仍未关闭**（live `ae47113c…` vs 锚点 `7125d219…`）、`Flags` 仍 4；内核 `.c/.h`、`dist/`、三锚点、pin、git 零改动。**12:0x 更正**：`l1_perf_orchestrator` 四步实跑得出 dist/live **均为 `7125d219…`**、`status=Valid`、无 pending rename、11:52:37 已重启 ⇒ live 已是生产件；但按 R7（缺 `r2-verifyrestore.log` 原始日志）**仍不开「R2 CLOSED」结论**，只把「live 是旧测试件 `ae47113c…`」这条事实作废。**同一轮实跑得到 `volumes: 0`**（该次读数是否早于 11:52:37 那次重启未能确认；12:2x 只读复核见事实 49）——见 §7 第 1 条与 `244`。**【13:4x 更新】本段"R2 未关闭 / `Flags` 仍 4 / `volumes: 0`"三处判断已被文首 13:4x 段取代：R2 已关闭、`Features\Flags=0`、`volumes: 7`。**
> **22:5x 交付 242 号当前完整源码包（含 UI 源码）**：只读盘点 + 打包，665 文件 / 113,706 行 / 5,670,869 B 未压缩，ZIP 1,980,422 B，sha256 2c61e2a3...；附逐文件清单与回执。UI 源码确认在包内：Web 77 文件、WPF/安装 UI 108 文件、六个业务页面齐全、18 个关键 UI 文件存在性断言全过、未进包文件数 = 0、node_modules 泄漏 0、testzip() = None。238 清单 Web 141 与本包 77 的差异是 238 把 .mimosa 工具台账 JSON 计入分组，非漏收。R2 例外窗口仍未关闭。
> **22:1x 交付 241 号「未照做项与异议清单」**：用户追问是否完全照两份文档改，如实回答「没有」。清单分四类：A 按原文 8 条 / B 目标照做但实现重写 17 条 / **C 完全没做或未接线 14 条** / **D 有技术异议需拍板 10 条**。重点：C01 三通道原子保存未接入 SettingsPage、C02 现场配置一项未改、C14 0 卷空态未给一键挂载、D07 暗色做成 opt-in；D06 的 method:8 语义分歧需团队确认口径。详见 `241-deviations-and-objections-2026-11-14.md`。
> **21:5x 239/240 双文档落地（本轮唯一新状态）**：用户要求「按这两个文档全部完成」。两份指导文档的示意代码逐项核验后**按真实接线重写而非照抄**（同 237 先例）：239 号 Liquid Glass 增量改造（18 个 `--rbc-glass-*` 令牌 / 第三个 SVG 镜面滤镜 / 深海暗色 opt-in 层）、240 号三平面模块（Gate23 `check_ts_proto_sync.py`、`config-orchestrator.ts`、`volume-attach-service.ts`、3 个纯 ASCII PS 脚本、`ThinHostModeGuard.cs`、V11 蓝图）。验收：`ALL GATES PASS`（含新 Gate23）、`-Target ui` 0 警告 0 错误、Web `10 files / 64 tests`、`npm run build` ✓、`-Target web` EXIT=0、Gate22 `max=240 next=241 [OK]`。**R2 例外窗口仍未关闭**（live `ae47113c…` vs 三锚点 `7125d219…`），唯一待用户动作 = 双击 `deliverables/RB-r2-restore-step1.cmd` → 重启一次 → `RB-r2-restore-step2.cmd`。现场 L1 配置变更（Flags=3 等）**未执行**，须用户拍板且先关 R2。内核 `.c/.h`、`dist/`、三锚点、pin、git 全程零改动。
> 归档快照：`207`（11-13 11:25）、`212`（P4）、`227-handover-2026-11-13.md`（11-13 12:35）、`236-handover-2026-11-14.md`（上次重写前的版本，只增不改）。
> 本版按 `AGENTS.md` §1.3 模板全量重写，**自包含**，不依赖外部文档即可接手。
> 本轮交付：`237-step1-verification-and-code-audit-2026-11-14.md`（执行与符合度核验回执）、`237-full-stack-engineering-handbook-2026-11-14.md`（`2.md` 手册原样归档，sha256 `0ec3e712…`）。

**⚠ 19:00 B 路径已进入「重启即生效」状态（当前最紧急）**：用户已在管理员 PowerShell 7 执行 `-Step Arm -AcceptR8Exception -AcceptR2Exception -AcceptWatchDeviation`，窗口输出 `ARMED=True STAGED_SHA256=AE47113C… PENDING_RBC=2`。主线程独立只读取证：`pathB-state.json` 已写（718 B，UTC 2026-11-14T11:00:04Z，10 项快照与现场逐项一致）、`System32\drivers\RAMBlockCache.sys.new` = `ae47113c…`（192,224 B）、`PendingFileRenameOperations` 2 条 RBC 替换项（`*1\??\…sys.new` → `*1!\??\…sys`）、**live 仍为生产件 `7125d219…`（重启前）**、`dist/` / 三锚点 / Setup.exe / 巡检 pin 全部原值、`TestMode=0`、服务 `Start=0` BOOT_START/Running、`LastBootUpTime` 仍 2026-11-13 19:05:26（未重启）。重启前实跑 `-Step Verify` 按预期抛错 `test image is NOT live ... do NOT run the probe`（守卫有效，非故障）。**下一步唯一动作 = 重启一次**；重启会把测试件换进 System32 并由 BOOT_START 加载，正式进入 R2 「已签名但未锚定」例外窗口。必须在 2026-11-15 09:30 巡检前完成 `Verify → 30 分钟探针 → Restore → 第二次重启 → VerifyRestore`。Phase 4 判读仍为 `INCONCLUSIVE`，不因 Arm 改变；内核补丁继续冻结。

**⚠ 19:58 B 路径第二轮真机判读（当前真相）**：用户已完成第一次重启（`LastBootUpTime` 11-14 19:11:40）、`-Step Verify`（`TEST_IMAGE_LIVE=True` / `LIVE_SIG=Valid` / dist 仍 `7125d219…`）与 30 分钟探针（UTC 11:13:29–11:43:31，359 samples @5s）。**B 买到的前置条件已兑现：测试件 `ae47113c…` 确实进了内核。**但探针 `close_deferred` 0→0（delta=0），总判仍是 `INCONCLUSIVE - NO TRIGGER EVIDENCE (R7)`。**决定性新发现**：`C:\ProgramData\RAMBlockCache\logs\driver-20261114.log` 仅 8 行，末行 `11:13:29.568Z WARN [702] l2: refused (no attached volume yet - opens on first miss after attach)`（`rbL2.c:702`）⇒ **L2 容器从未打开**；`close deferred` 位于 `RbL2CloseIntEx`（`rbL2.c:888`），只在 `s_File` 已开且 `s_Ops` 5s 未归零时写入，L2 refused 时该函数根本不会被调用 ⇒ `delta=0` 是结构性必然，**不是** J16 的「正常盘上超时分支不触发」。二进制核验：测试件 UTF-16LE 含 `l2: close deferred` 1 处（生产件同为 1）⇒ 日志点确实编入，非工具漏测。**当前处于 R2 例外窗口**（live `ae47113c…` vs 三锚点/pin `7125d219…`），最高优先级是立即 `-Step Restore` → 第二次重启 → `-Step VerifyRestore`，务必在 2026-11-15 09:30 巡检前完成。详见设计文档 §13。

**📄 20:1x 238 号完整交接报告已交付**：应用户要求产出 `238-project-handover-2026-11-14.md`（项目说明 / 全部源码 / 功能说明 / UI 说明 / 现在的问题 / 解决了什么问题 / 交接下一步），并附 `238-source-inventory-2026-11-14.md`（**522 个源码/配置/文档文件、100,976 行、4,881,742 B** 逐文件清单，15 模块分组）与 `238-RAMBlockCache-source-bundle.zip`（523 条目 / 1,886,367 B / sha256 `8d6e5891…`，`testzip()` 通过、`node_modules` 泄漏 0）。报告基于 `234` 全景增量更新，并更正 `README.md`「WPF 五页」为「WPF 已是 WebView2 壳、页面本体在 Web SPA 六页」（`MainWindow.xaml:9-11`）。**R2 例外窗口未关闭，§2 第 1 步仍为最高优先级**；本轮只写文档，未改任何源码 / `dist` / 三锚点 / pin / git。

---

## §0 一句话状态

**当前（11-17 10:2x，最新）= 现场仍是第二版哨兵诊断件 `85d5231e…` 已部署 + V1 `PASS=9 FAIL=0` + 五处基线闭合 + `Flags=0x0` + L2 三删（**现场自 11-16 起零变更**）；本轮只改源码与文档，**未签名、未部署、未重启、零 git 写**。**SUP-01 四步已全部落码**：① 判读器 `SUP01-VERDICT`（14 个判决码）；② quiesce 第 8 项（判据 7→8，`PersistInFlight` 具备**双向**互斥语义）；③ 双阶段哨兵 `'RBD4'` 回执（与 `'RBD3'` 共用 `seq`，读侧 `parse_receipts`/`pair_view` 已扩）；④ 删死宏 `RB_EPOCH_FLAG`（重编 `.sys` sha 逐字节不变）。**当前构建件**：`src/driver/x64/Release/RAMBlockCache.sys` = **197,632 B / `8e7f1e24…`（未签名）**，`dist/` 仍 **193,760 B / `85d5231e…`（已签名基线，未污染）**。门禁 `check_shutdown_persist_order.py` `result: PASS (0 fail, 0 warn)`，`audit_sweep.py --all --fail-on-high` EXIT=0/HIGH=0，`v11-verify.py` **11 PASS / 0 FAIL**。**下一步（三选一，均需用户拍板）**：(a) **签名 → 同步第四/第五处基线 → 部署 → 一次重启**，然后跑 `RB-postreboot-verify.ps1` 取 `SUP01-VERDICT` 与 `read_shutdown_sentinel.py` 取 `'RBD4'` 回执（这是把本轮全部静态证据变成真机证据的唯一路径，代价 1 次 UAC + 1 次重启）；(b) 先解 `259` 的 A4（`RbRegSetClean(1)` 抹平 `BootFailCount`）再谈 v2，因为 v2 会激活关机回调；(c) 先跑两轮关机实验补 `263` Q2（hybrid：本机 `HiberbootEnabled=0`，需先开快速启动）。**未验证边界（不得宣称）**：`SUP01-VERDICT` 与 `'RBD4'` **真机零记录**；quiesce 第 8 项的双向互斥**从未在真机并发下验证过**（`PersistInFlight` 在真机上恒为 0 也可能是路径没被覆盖，那不等于正确）；`RB_SKIP_IRQL` 仍不可观测（回执也走 `Zw*File`）；J6 跨引导命中、J11、逐字节一致性、哈希冲突、任何性能数字均未验证。详见文首 10:2x 段与 `269`–`272`。

**（上一状态，09:5x）= 现场仍是第二版哨兵诊断件 `85d5231e…` 已部署 + V1 `PASS=9 FAIL=0` + 五处基线闭合 + `Flags=0x0` + L2 三删。** 本轮不做现场变更，只交付两份东西：① `269` 异议与保留意见清单（七条实质异议，含 **A4 v2 阻断项** 与 **D3「巡检无风险」口径更正**）；② 全量源码包 `deliverables\RAMBlockCache-V10.4.3-build19-src-2026-11-16.zip`（799 文件 + `SOURCE-MANIFEST.txt`，含 UI 三子项目）。**下一步不变**：待用户拍板 v2 路线；但按 `269` §F，建议先做 C3 文档归档 + C1 单源 pin（零重启），并在 v2 草案里先解 A4，再谈落代码。**A4 未解时我不同意直接写 v2 diff**：v2 会激活 `RbRegSetClean(1)`，而它同时清 `BootFailCount`，会让开机自愈网结构性失效。`258` 已作废；`259` F2/F3（F3 已条件化）/F4/F7/F10 未解；`263` Q2（hybrid）未回答；`256` 链路已完成。详见文首与 `255`–`269`。

**（上一状态，15:2x）J6 判决收口 —— `249` §4 的四步全部执行完毕，结论 = 「跨引导命中在本构建结构性不可能」，停止真机迭代（报告 `250`）：**

1. **B2-a 成立（关机没有写出索引）**：重启前 `06:48:49Z / 4 B` → 重启后 `06:48:49Z / 4 B`，大小与 mtime 双双未变。`RbL2IdxSave`（`rbL2.c:466`）即使 `used==0` 也无条件写 32 B 头（`:500`/`:512`），写失败必记 `shutdown: L2 index save failed`（`rbmsg.c:254`，日志无此行）⇒ 关机那一刻 `ZwWriteFile` 一次都没执行。**反证机制无问题**：同一代码在 15:13 的 `l2 disable` 路径写出 32 B 头（`Count=0 / BootSeq=13 / VolId` 有效，见 rollback 的 `parse_l2_idx`）⇒ `s_Slots=32756`、`s_VolId`、写盘全正常，差异只在触发点。**机理收敛**：`RbDispatchPower` 只在 `IRP_MN_SET_POWER && Type==SystemPowerState`（`rbmsg.c:232-233`）下执行整段干净关机动作（`RbFlushAllDirty`/`RbHotSnapshot`/`RbL2IdxSaveGuarded`/`RbRegSetClean`），而该组合按 Windows 电源模型只发到设备栈 **PDO**，挂在卷设备之上的过滤器只收 `DevicePowerState` ⇒ **该分支在真机上恒不成立（死代码）**。R7：三条一致性证据只支持"未执行"，机理是代码推断，**未打点确证**。
2. **B1 二次独立复现**：重启后 `pre state=0 / flags=0x4`，`refresh` 后 `state=1`，同引导 `l2:` 日志 0 行；`rbL2.c:1093` 的卷身份门仍在 `RbL2LazyOpenInt(FALSE)`（`:1101`）之前。
3. **B3（新增，判据缺陷，我自己给的判据错了）**：第 4 步 `dL2Stores=0` **不是缺陷** —— L2 唯一写入来源是 core 淘汰回调 `RbFeatOnEvict`（`rbfeat.c:867`），要求 `Hits>=2`（冷块过滤 `:886`），顺序首读只产生冷块 ⇒ 零 store 是设计行为。叠加空索引（`Count=0`）⇒ `--expect hits` 在本工况下**结构性不可满足**，应改三态（MET / INCONCLUSIVE(COLD-START) / INCONCLUSIVE(未到驱动器)）。**`dL2Miss=+1037` 反过来证明"容器打开后数据面探测是通的"**（与 B1 互补）。

**现场已回到默认姿态**：`Flags=0x0`、`L2Letter`/`L2SizeGB` 缺失、容器/索引/负载三者已删除、只读观测 `PASS=6 FAIL=0`、三锚点 `7125d219…` 一致且 `Authenticode=Valid`、服务 Running ⇒ **11-16 09:30 巡检前无需任何动作**。未改内核、未改 `dist/`、未回滚后遗留、未提交 git。

**（以下为 14:3x 旧判读，已被上面 15:2x 段取代，保留供追溯）** J6 第二轮 = `VERIFIER EXIT = 5`（INCONCLUSIVE），两个「结构性」阻断点 = 数据路径无法首次开容器 + 关机时索引未定稿；验证器两条 `Authenticode UNREADABLE` 属工具缺陷（同一次运行同一通道读注册表成功、非提权两引擎均 `Valid`），已修并回归 `PASS=86 FAIL=0`。详见 `248`。

**（已过时 13:5x）** 部署链首次真正闭合——`volumes: 7`、`D: accelerated`、`UpperFilters` 含本驱动、R2 窗口关闭。但缓存层一个字节都没生效：`hits=0`、`Features\Flags=0`（L2 关）、`.idx` 4 B。下一步是二选一（均需拍板）：A 零配置证明 L1 真命中；B 打开 L2 走 J6 跨引导协议（代价 1 次配置改动 + 1 次重启，且明天 09:30 巡检会因 `Flags≠0` 报红）。详见 `245` §7。
**本轮补充**：239/240 两份指导文档均含与真实源码冲突的示意代码（虚构路由、虚构 `RB2F_*` TS 常量、错误的 method 编号语义、错误的 CLI `set` 语法、虚构 filter ID 与 `--lg-*` 变量、含中文的「纯 ASCII」脚本）。全部按真实源码重写后落地，未照抄任何会导致门禁红或运行时 404 的片段。逐项对照见 `240-verification-receipt-2026-11-14.md`。
**「照 `2.md` 去做」的 Step 1（零内核改动包）已按真实源码全部落地并验证：`ALL GATES PASS`、J6 回归网 `PASS=86 FAIL=0`、Web `8 files / 50 tests`、`-Target ctl` / `-Target web` 构建 EXIT=0；手册四段示意代码均与真实接线不符，全部重写而非照抄。Step 3（内核 / CPU 调度）按 Phase 4 冻结边界未执行。J6 跨引导命中仍未测到，Phase 4 真机长时验证仍待用户回传取证日志。**

**【19:5x 已过时，见文首最新段】** 内核仍在跑 C-SLICE 签名件 `7125d219…`（197,960 B，Authenticode Valid），三锚点与两处 `.sys` 同值，`dist/RAMBlockCache-Setup.exe` = `bba5b573…`，**本轮全部未变**。`gates ALL GATES PASS`（23 条 `[ok]`，0 fail / 0 warn），回归网 `PASS=86 FAIL=0`。**内核 `.c/.h`、`dist/`、三锚点、观察期 pin 零改动**；改动集中在工具脚本 / Gate16 / 前端 / `src/ctl`（含两个重编的 exe）。回写 / WBCOAL 全程 OFF（R4/R5/R9 守住）；**未提交 git**（R1，`main...origin/main [ahead 3]`，HEAD `8445ee4`）。

**补充收口（02:3x，本轮第二次）**：T4 取证脚本已内置 `:native` 子程序（两次原生 `sigverify`，写入 `t4-native-verify.log`）；`-Target ui` 6 工程 0 警告 0 错误、`qa_teeth.ps1` `PASS` 均已补跑；`2.md` §3/§4 的冻结期前置技术核验已完成（`237-step1-...md` 附录 A），**结论是手册内核补丁不可照抄**——`s_Draining` 方案会拆掉 `s_Halt` 冻结契约并回退 176/177 已修的 UAF。

**⚠ 14:5x 真机判读（本轮最重要）**：用户已完成首次 30 分钟长时验证，总判 **`INCONCLUSIVE - NO TRIGGER EVIDENCE (R7)`**（`close_deferred` 0→0、359 采样）。**根因是测试补丁从未进内核**：System32 live 仍是生产件 `7125d219…`，安装器只把签名测试件 `ae47113c…` 拷成 `.new` 并挂 `MoveFileEx` 重启替换队列（`ramboostsetup.c:486-500`，日志明写 `live image untouched`）。**既未验证补丁、也未否决补丁**，Phase 4 继续冻结。**实时风险：清理前不要重启**——重启会加载未锚定测试件并让 `TestMode=1` 生效，明日 09:30 巡检会红。恢复脚本 `C:\ProgramData\rb-deploy\phase4-stage\phase4-recover.ps1 -Step Restore` 已备好并验证。详见设计文档 §10。

**✅ 15:0x 清理完成（本轮收口）**：用户已执行 `-Step Restore`，主线程独立只读取证确认 `.new` 已删、`PendingFileRenameOperations` 值不存在、`TestMode=0`、服务 `BOOT_START/Running`、System32 与 `dist/` 均 `7125d219…`、三锚点与巡检 pin 未漂移、git 未提交。**由本轮验证引入的意外副作用已完全清除，本机回到验证前干净生产态，零重启。** `INCONCLUSIVE` 判读不变，Phase 4 继续冻结。另加 D38 防误用开关 `-IsolatedHost`。详见设计文档 §11。

---

## §1 当前任务与进度

| 子任务 | 状态 | 验收判据 | 证据 |
|---|---|---|---|
| J18 / C 方案（哈希槽容器） | ✅ done | 三锚点一致、窗外块可存可命中 | `217`：`MUST-SATISFIED (J1/J2/J4)` |
| C-SLICE（>64KB miss 区间按 64KB 切片） | ✅ **真机 PASS** | `coreMiss>=1` + `dL2h=16 / dL2m=0` | `224` §1：第 5 轮 `dcm=8 / dL2h=16 / dL2m=0`，`p5_verdict.py` exit 0 |
| pin 重锚 / `F/D attached` 改实际拓扑 / A2 解除 | ✅ done | 巡检 `FAIL=0`、QA 12 项 PASS | `225` §2/§4 |
| J6 交付（5 文件 V3 冻结 + 团队 QA） | ✅ done（局部解冻后已复验） | `gates ALL GATES PASS` | `225` §2/§4；`j6_reboot_hit.py` 已按 `228` 解冻，本轮按 `237` 再次改动 |
| **J6 真机（四轮）** | ⚠️ **均 INCONCLUSIVE，一次未测到数据面** | `L2state=1` 且三条判据全过 | `226`/`229`/`232`/`233`；见 §7 第 1–3 条 |
| 30×30 全仓审计 | ✅ 20 轮 / 🟡 4 / ⬜ 2 | 未执行项不得写成已扫 | `221` / `222` |
| **液态玻璃 Phase 1（文档 + 门禁）** | ✅ **done（QA PASS）** | Gate22 有牙、哈希一致、helper 合规 | 工程师交付报告 + QA 终报 A.7 / B |
| **液态玻璃 Phase 2（Web SPA）** | ✅ **done（QA PASS）** | 18/18 令牌消费、`-Target web` EXIT=0、45/45 测试 | QA 终报 A.2 / A.4 / C.1–C.3；本轮测试升至 50/50 |
| **液态玻璃 Phase 3（WPF）** | ✅ **done（QA PASS）** | `-Target ui` 0 警告 0 错误、两份 helper 逐字节相同 | QA 终报 A.3 / C.4 |
| **Phase 4 内核补丁（C-02 / J17 死闩）** | ⛔ **冻结（红队 + 复核双否决）** | 需长时 close 竞态验证通过后才可重编重签 | 红队 `VERDICT: CHANGES`；复核 `VERDICT: UPHELD` |
| **Phase 4 验证准备** | ✅ **done（会话内可做的全部）** | 测试构建可部署、夹具只读、判据 fail-closed | 见 §3 第 9–12 行 |
| **Phase 4 真机长时验证** | ⚠️ **已执行一轮 = INCONCLUSIVE** | 触发证据 + 零 BugCheck + ≥30 分钟 | `phase4-close-race-20261114T061229Z.log`；测试件未进内核，见设计文档 §10 |
| **237 Step 1 零内核改动包** | ✅ **done（本轮）** | gates 全绿 / 回归网 86/0 / Web 50/50 / ctl+web 构建 0 | `237-step1-...md` §3–§4；本文件 §3 第 18–21 行 |
| **Step 3 冻结期前置技术核验** | ✅ **done（本轮，纯静态）** | 逐符号对照 §3/§4，标出编译级错误与契约冲突 | `237-step1-...md` 附录 A |
| R25 缓存一致性 / R26 性能 | ⬜ todo | 需专门条件 / 停 Verifier | 未执行 |
| **239/240 双文档会话内落地** | ✅ done（本轮） | gates 全绿 / 64 测试 / Gate22 [OK] / ui 0 警告 | `240-verification-receipt-2026-11-14.md` §3 |
| **243 iOS 26 全站玻璃 + 三通道接线** | ✅ done（本轮） | gates 全绿 / 71 测试 / 1440px 实拍无裁切 | `243-verification-receipt-2026-11-15.md` §3 |
| **部署落地（重启后验收）** | ✅ **首次全绿（13:42）** | `PASS=8 FAIL=0 WARN=0`、`volumes: 7`、`D: accelerated` | `245` §1；`C:\ProgramData\rb-deploy\postreboot-verify.log` |
| **R2 恢复一键包** | ✅ **窗口已关闭（13:4x）** | `245` §3 六条判据全有证据 | `245` §3（`r2-verifyrestore.log` 不必再跑） |
| **现场 L1 配置变更（L2 flag / 回写）** | ✅ **判决收口：B2-a 成立 + B1 二次复现 + B3 判据缺陷 ⇒ J6 结构性不可能；现场已回滚 `Flags=0`** | `.idx` 重启前后同为 4 B / mtime 冻结；rollback `PASS=6 FAIL=0`、容器/索引/负载三删 | `250` §1–§6 |
| **SUP-01 判读器 `SUP01-VERDICT`（§3.5 的 (Why,Skip) 表 → 可执行）** | ✅ **done（静态）** | 14 个判决码全可达；`WhyPrev==0xFF && SkipPrev!=0xFFFFFFFF` 兜底分支先于 `CFG_CLEAN`；裸前缀行每次都打印 | `RB-postreboot-verify.ps1` 350→523 行 / `d893a61a…`；`Get-Dword` 7 例单测（含 `0xFFFFFFFF`/`-1`/`4294967295`）；删 173 行可逐字节还原原 `17,464 B / e81ee7d7…` |
| **SUP-01 quiesce 第 8 项（`PersistInFlight` 获得真互斥语义）** | ✅ **落码（静态）** | 判据 7→8 项；读点在 pass 链内且能否掉 `pass`；`+8 items` 恰 1 处、`+7 items` 恰 0 处 | 门禁 `sup01 quiesce item8` 指向 `rbrebuild.c:407`；删 `pass = FALSE;` 的变异被 ⑦补 KILL；无死锁三证（见文首） |
| **SUP-01 双阶段哨兵 `'RBD4'`（`272` C-5）** | ✅ **落码（静态）** | 新件含 `0x52424434`、旧 `dist` 不含；读侧 JSON 增 `receipts`/`pairs` 且 `schema` 与退出码契约不变 | `34 44 42 52` 新件恰 1 次 / 旧件 0 次；3×RBD3 与 3×RBD3+1×RBD4 得**字符级相同**的 `PERSIST VERDICT: DEGRADED (rc=4)` |
| **SUP-01 删死宏 `RB_EPOCH_FLAG`** | ✅ **done** | 重编 `.sys` 与删前同 sha；全仓零展开；原位留历史注释防重引入 | 改动 `10:04:45` → 全部 `.obj` `10:05` 重编 → `8e7f1e24…` **逐字节不变**；逆操作还原得回 `b4853df4…` |
---

## §2 下一步（可直接执行）

### 第 0 步（当前权威，01:5x）—— V1 通过、五处基线闭合；下一步是合并成一批的关机实验

**状态**：部署 V1 实质通过；20:10 的 `PASS=6 FAIL=2` 两条 FAIL 已定性为验收器 pin 过期（T3）并修复（pin 更新 + C0 三锚点自检）；11-16 09:30 巡检基线已重锚。**现在不做任何部署 / 签名 / 重启动作。**

**两轮关机实验已判读完毕（`268`），`269` 已出异议清单；下一步 = 待用户在 A/B/C 中拍板，但顺序建议调整**：**先做 C3 文档归档 + C1 单源 pin**（零重启、零内核改动），再写 v2 草案。**A（仍推荐）** 出 v2 生产补丁草案（不落地代码）交红队，但草案首页必须回答三件事：① **A4 clean 语义**（`RbRegSetClean(1)` 不得无条件清 `BootFailCount`）；② **F3 停 tick 时序**（条件性，但仍须显式处理）；③ **B6 设备门去重**（`dev==ControlDevice`）。**B** 先由独立红队复核 B5 判据最小 diff（`records==total` → 按唯一 UTC 秒分组），再正式改 `verdict()`，撤掉双口径过渡态。**C** 启用快速启动单独测 Q2（改 `HiberbootEnabled`，须拍板，实验后改回 0）。**电源预算必须写进草案首页：v2 落地需 4 次电源动作**（部署 1 + 2 干净 + 1 非干净），不能再写「只差一次重启」。证据 `C:\ProgramData\rb-deploy\shutdown-verdict-20261116T004523Z.json/.txt`；`258` 已作废；`259` F2/F4/F7/F10 未解；`263` Q2 未回答；诊断件不改 B2 现状（`.idx` 仍 4 B 属预期）。

**两条已作废的旧指令（不得执行）**：
- `254` 的「`l2 enable` 后不发 refresh、直接读 `D:\` 看 `state 0→1`」—— `rbfeatctl.c:271` 的 enable **自带 REFRESH**，控制面已开容器，测不到 P1。
- 「本次关机 `pwr:` 零行 ⇒ P2 未触发」—— 20:05 关机时内核仍是 15:08 加载的旧映像（无打点代码），零行是**预期**，不构成判决。

**可选（非必要）**：双击一次 `deliverables\RB-postreboot-verify.cmd`，拿修正版在提权态的干净回执（只读、零写入）。V1 结论不依赖这一步。

> 以下 `### 第 1 步` 起为 15:2x J6 阶段的**历史留痕**，已收口，其中的「待用户拍板三个补丁」亦已过期（补丁已落地、签名、部署）。勿照其执行。


### 第 1 步（用户已选 B：J6 跨引导命中）—— 执行手册见 `246`

**⛔ 15:2x 已收口：四步全部执行完毕，判决 = B2-a 成立 + B1 二次复现 + B3 判据缺陷 ⇒ J6 跨引导命中结构性不可能（`250`）。这条链不要再跑第五轮。** 当前唯一待办是「用户拍板三个补丁」（§7 第 34–36 条）。下列命令块保留**仅供追溯**，重跑不会产生新信息：

```
1) deliverables\RB-l2-store-warmup.cmd          # 已跑（stores 输出未回传；判据本身也不成立，见 250 §5）
2) 开始菜单 -> 重启（15:08:04 已完成）
3) deliverables\RB-l2-control-open-probe.cmd    # 已跑 15:11：.idx 第 0 段 = 4 B ⇒ B2-a 成立
4) deliverables\RB-l2-store-warmup.cmd hits     # 已跑 15:12：dL2Stores=0 dL2Hits=0 dL2Miss=+1037
（收尾）deliverables\RB-l2-p0c-rollback.cmd     # 已跑 15:13：Flags=0 / 三删 / PASS=6 FAIL=0
```

**（原四步设计，供追溯）** 它利用"容器此刻已在打开态"这个条件，把 store 侧与关机保存点分开测，且不改任何配置：

**判决结果（15:11 已取）**：第 3 步 `.idx` = **4 B / mtime 冻结在 14:48:49** ⇒ **B2-a 成立**（干净关机未写索引），跨引导命中在本构建结构上不可能。第 4 步实测 `dL2Stores=0 / dL2Hits=0 / dL2Miss=+1037` —— 其中 `dL2Stores=0` 属设计行为（store 唯一来源 `RbFeatOnEvict` 的 `Hits>=2` 冷块过滤），详见 `250` §5。
**语义边界**：第 4 步的命中前面有一次控制面开路 ⇒ 它证明"索引可载、可命中"，**不**证明"数据路径能自行跨引导命中"（后者被 B1 挡住）。完整口径仍是 `dL2Hits>0 & dL2Miss==0 & dCoreMiss≥1` 且无需人工 refresh。
**已完成的步骤留痕**：①清场 14:0x；②备料 14:05–14:11（`VERDICT: FIXTURE-PASS`、`l2s=275 / l2h=772`）；②收尾曾因内联 `Get-FileHash` 失败，已由 `src/scripts/j6_write_manifest.ps1` 重写 manifest（`247`）；③用户 14:26 正常重启一次（`delta=+2819 s` 已证）；④判读 14:28 = `exit 5`（`248`）；⑤控制面探针 14:48 = `state 0→1`（`249`）；**⑥正常重启 15:08:04；⑦探针 15:11 = 第 0 段 `.idx` 4 B / mtime 冻结 ⇒ B2-a 成立；⑧`warmup hits` 15:12 = `dL2Stores=0 dL2Hits=0 dL2Miss=+1037`（判据缺陷，见 `250` §5）；⑨`rollback` 15:13 = `Flags=0` + 三删 + 只读观测 `PASS=6 FAIL=0`（`250` §1.3）**。

**为什么当时必须先清场**（已执行，仅作追溯）：`C:\RAMBoostL2c.bin`(2 GB) 与 `.idx`(4 B) 存在 ⇒ 夹具 `:836-837` 直接 `PREFLIGHT REFUSED`；`l2-p0c-state.json` 仍是 `phase=pass-l2-on` ⇒ 下一次运行先回滚再 `exit 3`（`:713-722`）。现状是 `phase=pass-l2-on` 且 L2 ON —— **这正是要走"重启 → 判读"而不是再跑夹具的原因**。
**风险（已显式接受）**：**页文件在 `D`**（`D:\pagefile.sys` 65536 MB），而 `D` 是唯一加速卷。依据：`CachePagingIo=0` ⇒ `rbio.c:450` 让分页 IRP 直接旁路；`WriteBack=0` 全程不改；目标 LBA 来自 `D:\rbc-l2-load.bin`。停止条件（蓝屏/dump/事件 41/1001/6008）见 `246` §3。
**判据纪律**：`l2s>0` 单独不构成 PASS；必须 `dL2Hits>0` **且** `dL2Miss==0` **且** `dCoreMiss≥1`。`COLD-START`/`CORE-INLINE` = INCONCLUSIVE，**不是驱动缺陷**。J6 有结论后跑 `RB-l2-p0c-rollback.cmd` 恢复 `Flags=0`（**赶在明天 09:30 巡检前**，否则观察期会因 `Flags≠0` 报红）。
**备选 A（未选）**：零配置、零重启证明 L1 命中；需按 `p5b_directed_reread.py` 的 `Stage C` 读法写只读探针（`p5b` 本身依赖 L2 记录头，L2 关闭时无对象）。

#### 历史区（2026-11-14 Phase 4 B 路径记录，**已全部收口，勿再执行其中任何命令**）

**历史状态（19:58）**：第一次重启已完成（`LastBootUpTime` 2026-11-14 19:11:40），重启替换队列已被消费（`PendingFileRenameOperations` ABSENT、`.new` 不存在），`-Step Verify` 给出 `TEST_IMAGE_LIVE=True` / `LIVE_SIG=Valid` / `DIST_SYS_SHA256=7125d219…` / `SERVICE=Running/Boot` / `VERIFIER_TARGET_OK=True SPECIAL_POOL=True`。30 分钟探针（UTC 11:13:29–11:43:31，359 samples）总判 **`INCONCLUSIVE - NO TRIGGER EVIDENCE (R7)`**：`close_deferred` 0→0 (delta=0)、`crash_events=0` (delta=0)、`dumps=5` (delta=0)。

**B 的前置条件已买到，但待测路径不可达**：测试件 `ae47113c…` 确实 live；然而 `driver-20261114.log` 只有 8 行，末行是 `WARN [702] l2: refused (no attached volume yet - opens on first miss after attach)`（`rbL2.c:702`）——L2 容器从未打开。`close deferred` 位于 `RbL2CloseIntEx`（`rbL2.c:888`，`s_Ops` 5s 未归零才写），该函数仅在 `s_File` 已开时经 `:570/:592/:605/:634/:661` 等控制路径进入；L2 refused 时根本不调用。探针的 `rbfeatctl refresh`（`phase4_close_race_probe.ps1:101-103`）只发控制面 REFRESH，不 attach 卷、不产生卷读，懒开条件（attach 后首次 miss）始终不成立。二进制 UTF-16LE 核验：测试件含 `l2: close deferred` 1 处（生产件同为 1）⇒ **不是工具漏测**。首轮的「测试件未进内核」已解决，本轮是新的、独立的前置缺失。

**§4 五条判据逐项**：① 触发证据 ✗（delta=0）；② Verifier Special Pool ✓；③ 定向交错 ✗（仅 359 次 REFRESH，缺卷读负载与 delay 注入，且 L2 refused 使交错对象不存在）；④ 零破坏部分成立（无新增 BugCheck/dump、服务 Running），但 `Features\Flags=0` 子项 ✗（既有 J6 遗留 `Flags=4`，09:51 巡检已 FAIL=1），且 `verifier_harvest_check` / 事件 1001/41/6008 清单未回传，证据不完整；⑤ 连续 ≥30 分钟 ✓（30m02s）。**不得写成 PASS、FAIL、补丁被否决，也不得写成「补丁在正常负载下无触发」。**

**历史（已收口，勿执行）**：当时的最高优先级是"恢复生产态"；该动作已于 2026-11-14 15:0x 由 `-Step Restore` 完成并经主线程独立只读复核（§3 事实 30），R2 已于 2026-11-15 13:4x 关闭（`245` §3）。下面这段命令块与 `RB-r2-restore-step1/2.cmd` **仅作追溯，不要重跑**（`r2-verifyrestore.log` 已被 `postreboot-verify.log` 取代）。

```powershell
$repo = 'C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包'
$b    = 'C:\ProgramData\rb-deploy\phase4-stage\phase4-pathB.ps1'
& $b -Step Restore -Repo $repo -AcceptR8Exception
# 再重启一次
& $b -Step VerifyRestore -Repo $repo   # 9 项全 True 才算回到干净生产态
```

**不要重跑 30 分钟探针**：L2 未打开，重跑不会改变 `delta=0`，只会延长例外窗口。若要真正验证 close-race，需先让 L2 打开（attach 卷 + 产生首次 miss）并补齐 §4 判据 3 的卷读负载与 delay 注入——这属于配置 / 现场变更，触及 R3 / R5 与 J6 遗留现场，**须用户明确拍板后另立方案**，不擅自执行。完整判读见设计文档 §13。


**历史勘误（保留供追溯）**：`deploy_w15.ps1 -TestMode` **禁用**（其 `[2/5] Copy→dist`、`[3/5] sync_anchors.ps1` 在 `:47 if($testMode)` 之前无条件执行，会覆盖生产 `dist/` 与三锚点）；所有命令一律 **PowerShell 7 原生语法**（`copy /Y`/`mkdir`/`cd /d` 是 cmd.exe 语法）。证书 `DF1A0ADA…` 在 `Cert:\LocalMachine\My` 且 `HasPrivateKey=True`，签名须提权。

### 第 2 步（用户拍板，J6 主线）

J6 四轮全部 INCONCLUSIVE，两个独立阻断点：

- **A（工具侧，本轮已落地，真机未验）**：验证器 `4)` 段在 `l2state!=1` 时跳过全部 2041 次定向读 ⇒ 与驱动「首次 core miss 懒开」语义自锁。**修法已落地**：`j6_reboot_hit.py:592` 新增 `sentinel_warmup_read()`，在首次 `sample_stats` 之前、且 `Features\Flags & 0x4` 时做 1 次与所有目标 LBA 不相交的 64KB 卷读（复用 `directed_reread`，`:579` 的 `choose_disjoint_lba` 保证不相交），计数不进 delta 窗口；三条真判据与 `sample_stats` 恰好 2 次调用契约未变。回归网 `PASS=86 FAIL=0`。**R7：真机是否由此触发 `RbL2LazyOpenInt` 尚无证据，不宣称 A 已解除**；且 `226` 轮 `dCoreMiss=+2041 / L2state=0` 提示 `rbfeat.c:823` 的 RB2F_L2 门可能未过，该情形下哨兵无效。
- **B（驱动侧，需完整签名链）**：H5 `RbL2IdxSave` 未定稿索引（`.idx` 恒 4 字节 `00 00 00 00`）。只修 A 最多得 `COLD-START`，要 PASS 必须修 B。

拍板前**不要**跑 prepare/verify 轮询、**不要**发 REFRESH 拿 PASS（`226` §5 第 2 点）。

### 第 3 步（T4 取证，用户操作）

`deliverables\RB-t4-signature-verify.cmd` 已内置 `:native` 子程序（`:64 call` / `:74-86` 实现）：在原有 PowerShell 取证之外，对 `dist\RAMBlockCache.sys` 与 System32 各跑一次**只读原生** `ramboostctl.exe sigverify`，结果追加到 `C:\ProgramData\rb-deploy\t4-native-verify.log`。双击后请**一并回传两个日志**：`t4-verify-YYYYMMDDTHHMMSSZ.log` 与 `t4-native-verify.log`。原生命令已等价实跑（`status=Valid winerr=0 hr=0x00000000`，rc=0），但**提权进程内端到端仍待真机取证**；T4 根因未证实，不宣称闭环（§7 第 5 条）。

### 复跑验证（纯静态，随时可跑，不需提权）

```powershell
$pwsh = "C:\Program Files\PowerShell\7\pwsh.exe"
& $pwsh -File build\build.ps1 -Target gates          # 期望 ALL GATES PASS
PYTHONUTF8=1 python tests/e2e/j6_verifier_prereq_regression.py   # 期望 PASS=86 FAIL=0
PYTHONUTF8=1 python src/scripts/check_docs_numbering.py          # 期望 max=249 next=250 [OK]
```

---

## §3 已验证的事实（带证据来源）

| # | 事实 | 值 | 证据 |
|---|---|---|---|
| 1 | 部署件 / 三锚点 | `7125d2199981177925b2fbb9d2e6a055ab65895afadca98ca6ac0040c7cded47`，197,960 B，Authenticode `Valid` | `sha256sum dist/RAMBlockCache.sys` + `src/driver/x64/Release/…` 同值；`gates` `[ok] signature chain: Valid` |
| 2 | Setup.exe / 锚点文件 | `bba5b57365ee67d86d91c426483df8db5aa1f4903efc18381de8ac0b0b32dd15` / `.sha256` 内容 `SHA256: 7125d219…` | 本轮 `sha256sum` 实测，与改动前一致 |
| 3 | 内核源码基线 | `rbL2.c` = `65b80950e7e57589a82c365f97c4473afe2006969ca3ce64918158c660713b7b`；`rbctl.c` = `1b0ce41fa4834a317a548e56a2b02ce568c544803033fba73536428cdcbce38d` | 测试构建后**逐字节恢复**并复算；本轮未碰内核 |
| 4 | 门禁 | `ALL GATES PASS`，23 条 `[ok]`（20 Python + `check_ps_syntax` + signature chain + `check_signature`），`result: PASS (0 fail, 0 warn)` | `build.ps1 -Target gates`（改动前后各跑一次） |
| 5 | 构建 | `-Target web` EXIT=0（2.35s）；`-Target ui` EXIT=0，**0 警告 0 错误**（6 工程）；`-Target ctl` `CTL BUILD OK` | QA 终报 A.2/A.3 + 本轮实跑 |
| 6 | Web 回归 | `npx tsc --noEmit` rc=0；`npm test` **8 files / 50 tests passed** | 本轮新增 `useVisibilityAwarePoll.test.ts` 5 例后复跑 |
| 7 | J6 回归网 | `RESULT: PASS=86 FAIL=0`，exit 0（基线 63，+23 项断言、零放宽） | `tests/e2e/j6_verifier_prereq_regression.py` 本轮实跑 |
| 8 | Gate21 启发式 | `classes=30 hits=159 MED=53 LOW=106 HIGH=0`（与改动前基线逐项一致，**零新增命中**） | `audit_sweep.py --all --fail-on-high --quiet`（gates 内） |
| 9 | PS 语法门禁 | `files=67 fail=0 (bom_miss=0 syntax_err=0 dup_sw=0)` / `cmd_files=35` | `src/scripts/check_ps_syntax.ps1` |
| 10 | 隔离测试构建（Phase 4） | `6bf486591f61f2efa004fdb53c617c554fabe9e1f339edf14b32a646adfc21c2`，189,952 B，**未签名、非部署候选** | `C:\ProgramData\rb-deploy\phase4-test\RAMBlockCache.sys.phase4-test` |
| 11 | Verifier 前置（实测） | `0x001209BB`：Special Pool(0x1) + Pool Tracking(0x8) + Deadlock(0x20) 已在场，目标 `RAMBlockCache.sys`，`Persistent` | `verifier /querysettings` |
| 12 | 1 分钟只读基线 | `special_pool=ON`、System32 `7125d219…` Valid、service `Running/Boot`、watch_pin 与锚点同值、`close_deferred=0`、`crash_events=0`、`dumps=5 (delta=0)` → `VERDICT: INCONCLUSIVE - NO TRIGGER EVIDENCE`（**正确**：生产驱动未打补丁） | `C:\ProgramData\rb-deploy\phase4-close-race-20261113T161631Z.log` |
| 13 | 编号契约 | `deliverables numbered files: 128 unique numbers: 125 max=237 next=238` / `[OK]` | 237 两份交付物落盘 + 三处声明同步后复跑 `check_docs_numbering.py` |
| 14 | 编号声明三处 | `AGENTS.md:32`、`AGENTS.md:131`、本文件 §7 第 10 条 | 机器校验（Gate22 fail-closed） |
| 15 | 观察期巡检 | 每日 09:30，`validUntil=2026-11-16`，pin 已重锚 `7125d219…`；最近实跑 `FAIL=0 WARN=0 VERIFIER_EVENT=0 / OBSERVATION SILENT / HEALTHY` | `C:\Users\Public\o9\watch\watch-history.tsv` |
| 16 | git | HEAD `8445ee4`、`main...origin/main [ahead 3]`，**未提交** | `git log --oneline -3` / `git status -sb` |
| 17 | 回写姿态 | `WriteBack=0`、`WriteBackMode=0`、`DirtyBytes=0`、WBCOAL 未开 | 巡检报告 + `gates` |
| 18 | Gate16 D18 闭环 | `auxiliary ui/web sources: 12 file(s) verified`；缺文件 / 空数组两场景变异均 `GATE16 FAIL`（exit 1），恢复后 manifest sha256 逐字节一致 `74acb946…` | `237-step1-...md` §4 #2–#5 |
| 19 | Web Step 1 | `npx tsc --noEmit` rc=0；`npm test` 8 files / 50 tests；`npm run build` ✓ 2.35s | 本轮实跑 |
| 20 | ctl 重编与原生验签 | `CTL BUILD OK`；`ramboostctl.exe 46dd5fbd…`(212,480 B) / `rbfeatctl.exe b9e9fc38…`(157,184 B)；`sigverify` 对 dist 与 System32 均 `status=Valid` exit 0，缺失 / 无参数 exit 2 | 本轮实跑；`ctl_signature.c:209`、`ramboostctl.c:732` |
| 21 | 手册归档 | `2.md` → `237-full-stack-engineering-handbook-2026-11-14.md`，38,156 B，两处 sha256 均 `0ec3e712…` | 本轮 `cp` + `sha256sum` |
| 22 | T4 取证接线 | `RB-t4-signature-verify.cmd` 5,267 B，CRLF 86/86、无 BOM、非 ASCII 0；`:64 call :native` / `:74-86` 子程序；结构静态断言 + 两条等价命令实跑 `status=Valid` rc=0 | `237-step1-...md` §4 与 02:3x 补充 |
| 23 | UI / 变异门禁补跑 | `-Target ui` 6 工程 **0 警告 0 错误**（2.30s）；`qa_teeth.ps1` `PASS`，`killed=3/3 (gate series)`、`survived-expected=5/6`、fixed side clean | 本轮实跑 |
| 25 | ASCII stage 就绪 | `phase4-stage\` 三件：sys `6BF48659…`/189,952 B、setup `35132708…`/183,296 B（与源一致）、`phase4-run.ps1` 5,475 B 纯 ASCII / ParseFile 0 错 / `-Step Status` 实跑 | 14:0x PowerShell 7 `Copy-Item` + `Get-FileHash` + `Parser::ParseFile` |
| 26 | 签名失败定性 | `signtool` exit 1「No certificates...」；`Cert:\LocalMachine\My` 含 `DF1A0ADA…`、`HasPrivateKey=True`，`IS_ADMIN=False` ⇒ 根因是会话未提权；stage sys 仍 `6BF48659…`/`NotSigned` | 14:0x 实跑 + 证书存储枚举 |
| 27 | 首次真机长时验证 | 30m05s / 359 samples @5s / `inject_refresh=True` / `special_pool=ON` / `verifier_target_ok=True`；`close_deferred` 0→0、`crash_events=0 (delta=0)`、`dumps=5 (delta=0)` ⇒ `VERDICT: INCONCLUSIVE - NO TRIGGER EVIDENCE (R7)` | `C:\ProgramData\rb-deploy\phase4-close-race-20261114T061229Z.log` |
| 28 | 测试件未进内核（实测） | System32 live = `7125d219…`（197,960 B）；`.new` = `ae47113c…`（192,224 B）；pending 2 条；服务 `Start=0/Running`；`TestMode=1` | 14:4x 只读取证；`ramboostsetup.c:486-500` |
| 30 | 挂起态清理（独立复核） | `phase4-recover.ps1 -Step Restore` 执行后：`.new` 不存在、pending 值 ABSENT、`TestMode=0`、服务 `Start=0/Running`、System32=`dist/`=`7125d219…`、Setup.exe=`bba5b573…`、pin 未漂移 | 15:0x 主线程只读取证；设计文档 §11.1 |
| 31 | D38 防误用守卫 | `phase4-run.ps1` 加 `-IsolatedHost`；未带开关时 `Deploy` fail-closed 抛 `REFUSING Deploy without -IsolatedHost`（覆盖提权门实测命中），`ParseFile` 0 错 | 15:0x 实跑；设计文档 §11.2 |
| 32 | 拍板后新证据 1 | 今日 `watch-20261114-095101.txt:11` 已 `FAIL=1`（`Features Flags=0 -> Flags=4`）；实测 `...\RAMBlockCache\Features\Flags=4`、`L2Letter=67`、`L2SizeGB=2`，L2 容器 2 GB / `.idx` 4 B / 负载 128 MB 均在 = J6 prepare 遗留现场；09:51 早于 14:12 验证，与本轮无关 | 15:1x 只读取证；`o9_watch.ps1:117-118` |
| 33 | 拍板后新证据 2 | pin 取 `o9_fix_deploy_result.txt` 中**最后一条** `SIGNED sha=`（当前 2 条，末条 `7125d219…`）；B 方案完全不写该文件，并把 pin 列入 `VerifyRestore` 复核 | `o9_watch.ps1:49-53`、`phase4_close_race_probe.ps1:82-85` |
| 34 | Path B 执行包 | `phase4-pathB.ps1` 12.5 KB 纯 ASCII / ParseFile 0 错 / `-Step Plan` 实跑 / 未带开关时 Arm 与 Restore 均实测抛错 / 零副作用（`.new`、state 均未生成） | 15:2x 实跑；设计文档 §12.3 |
| 35 | B 路径 Arm 已执行（19:00 独立复核） | `ARMED=True PENDING_RBC=2`；`pathB-state.json` 718 B / UTC 11:00:04Z，10 项快照与现场逐项一致；`.new`=`ae47113c…`(192,224 B)；pending 2 条；**live 仍生产件**（重启前）；`dist/`/三锚点/Setup.exe/pin 全原值；`TestMode=0`、BOOT_START/Running、`LastBootUpTime` 11-13 19:05 未重启；重启前 `-Step Verify` 实测抛错拒绝跑探针 | 19:00 主线程只读取证；`phase4-pathB.ps1:135-161,163-178` |
| 36 | B 路径第二轮真机（测试件已 live） | `LastBootUpTime` 11-14 19:11:40 本地；`Verify`: live=`ae47113c…`、`TEST_IMAGE_LIVE=True`、`LIVE_SIG=Valid`、dist 仍 `7125d219…`、Running/Boot、VERIFIER_OK+SPECIAL_POOL；探针 30m02s / 359 samples、`close_deferred` 0→0、`crash_events=0`、`dumps=5 (delta=0)` ⇒ `INCONCLUSIVE (R7)`；**`driver-20261114.log` 8 行末行 `l2: refused (no attached volume yet)`（`rbL2.c:702`）⇒ L2 容器未打开**；测试件 UTF-16LE 含 `l2: close deferred` 1 处 ⇒ 非工具漏测 | `phase4-close-race-20261114T111329Z.log`、`driver-20261114.log`、19:58 主线程只读取证 |
| 37 | 238 号交接报告交付 | 主报告 + 全量源码清单（522 文件 / 100,976 行 / 4,881,742 B）+ 物理源码包（523 条目 / 1,886,367 B / sha256 `8d6e5891…`）；三组同号不同 slug；Gate22 三处声明同步为 `max=238 next=239` | 20:1x 只读扫描 + `zipfile.testzip()` + 复跑门禁 |
| 38 | 239/240 归档 | `239-full-stack-liquid-glass-guidance-2026-11-14.md`（504 行 / 29,712 B）、`240-full-stack-architecture-guidance-2026-11-14.md`（910 行 / 38,331 B）；Gate22 `max=240 next=241 [OK]` | 本轮 `cp` + 实跑 |
| 39 | Gate23 有牙 | 注入 `131072` → exit 1（2 条 FAIL），恢复后 exit 0 且文件字节级一致；已挂载 `build.ps1:377` | 本轮变异实跑 |
| 40 | Web 全量 | `npx tsc --noEmit` rc=0；`npm test` **10 files / 64 tests**；`npm run build` ✓ 2.13s；`-Target web` EXIT=0 | 本轮实跑 |
| 41 | 编译与门禁 | `-Target ui` **0 警告 0 错误**；`-Target gates` **ALL GATES PASS** / `PASS (0 fail, 0 warn)`；`check_ps_syntax.ps1` `files=70 fail=0` / `cmd_files=37` | 本轮实跑 |
| 42 | 只读实跑 | 三个新 PS 脚本均 EXIT=0，正确报出 R2 窗口与 `Flags=4`；两次 `sigverify status=Valid`；非提权下 `vols`/`stats` 如实报 `open device failed` | 本轮实跑 |
| 43 | 编码合规 | 3 个新 `.ps1` = BOM+CRLF+纯 ASCII（`ParseFile` 0 错）；2 个新 `.cmd` = CRLF+纯 ASCII+无 BOM | 字节级校验 |
| 44 | 243 原文归档 | `243-ios26-liquid-glass-and-fullstack-wiring-2026-11-15.md`（1037 行 / 52,861 B，sha256 `68d4d622…`）；Gate22 `max=243 next=244 [OK]` | 本轮 `cp` + `check_docs_numbering.py` |
| 45 | 令牌契约 | 唯一 `--rbc-lg-*` 18、`--rbc-glass-*` 18、`--rbc-ios-*` 13；6 个语义令牌全部有 `var()` 消费；`liquid-glass.css` 无 `display:` / `gap:` / `contain:paint`；`::after` 保持 `z-index:-1` | 契约测试 9/9 实跑 |
| 46 | 控制面接线 | `SettingsPage.onSaved` 走 `commitSequentialEngineSettings`（SET_CONFIG → `/rb/bootcfg` → `/rb/rbfeat` 且校验 `body.code===0`）；WPF 接入 `ThinHostModeGuard`（导航成功/失败分支） | `tsc` rc=0 + `-Target ui` 0 错误 |
| 47 | 单测 | 新增 6 例串行协调器（R6 / R4 / 仅 SET_CONFIG / bootcfg 载荷 / rbfeat `code!=0` / 首步失败）+ 1 例 19 令牌契约 → **71 tests** | `npm test` 实跑 |
| 48 | 部署门禁 G1（12:0x） | 现场 `Get-FileHash` 不可解析 ⇒ pre-flight 首行 fail-closed（**零副作用**：未写 PFRO / 未覆盖 System32 / 未改 UpperFilters / 未写 FilterArmed / 未注册任务 / 未重启）。六项假设逐条实测排除（5.1 与 pwsh 双引擎均可用、`PSModulePath` 截断仍加载、无影子模块、PATH 唯一 `v1.0\powershell.exe`、引擎唯一 5.1.26100.9818）⇒ **根因未证实**（H1 宿主裁剪该 cmdlet / H2 模块静默加载失败）。已改 `deploy.ps1` + `verify_deploy_signature.ps1`：.NET `SHA256`（`FileShare.ReadWrite`）算哈希、Authenticode cmdlet 缺失回落 **仍强制** 的 `signtool /pa`、横幅打印 `host engine`；BOM+CRLF 已复原。实测双引擎 `parse_errors=0`、文件内真函数体哈希 = pin = `Get-FileHash` = `7125d219…`、`check_ps_syntax` `files=70 fail=0`。**未部署、未重启**；报告 `244` | 本轮双引擎实跑（`244` §4） |
| 49 | 重启后只读复核（12:2x，**未提权**） | 新增 `deliverables\RB-postreboot-verify.cmd`（自提权一次、零写入、日志 `C:\ProgramData\rb-deploy\postreboot-verify.log`）。实测：live=`dist`=`7125d219…`(197,960 B)、`Authenticode=Valid`、`Win32_SystemDriver StartMode=Boot State=Running`（驱动日志 `03:52:40Z DriverEntry ok`，晚于 `03:52:37Z` 开机）、`UpperFilters=volsnap|RAMBlockCache`、无 PFRO 残留、`Flags=0`、`AutoAttach=0`、`ResumeOnBoot=1`、`ResumeLetters=D`、`FilterArmed=1`、`DeploySeq=53`。⇒ **部署件已在位：不必再部署、不必再重启**；"UpperFilters 只有 volsnap" 与 "Flags=4" 两条旧结论**作废**。C5 `vols` 因未提权不可读（rc=3）⇒ `volumes` 仍未知。两个开机守卫计划任务在非提权下不可见 ⇒ **未证实**（沙箱看不到 SYSTEM 任务） | `pwsh -File RB-postreboot-verify.ps1` 实跑（PASS=7 FAIL=1 WARN=2）+ `check_ps_syntax files=71 fail=0` |
| 50 | 重启后验收全绿（13:42，**提权**） | `PASS=8 FAIL=0 WARN=0` exit 0；`live==dist==pin==三锚点==7125d219…`(197,960 B)、`Authenticode=Valid`、`START=Boot STATE=Running`、`UpperFilters=volsnap\|RAMBlockCache`、**`volumes: 7`**、**`D: accelerated (none)`**、`C:` 系统卷默认排除、`E/F/3 个无盘符卷` user-disabled、`PFRO` 无残留；`P` 段 `AutoAttach=0 / ResumeOnBoot=1 / ResumeLetters=D / FilterArmed=0 / BootFailCount=0 / LastBootHealthy=1 / DeploySeq=DeployAck=53 / Flags=0`；驱动日志 `05:40:08Z DriverEntry ok` → **7 条 `AddDevice`** → `05:40:38Z volume attached (hot switch on)`；`stats flags=0 hits=0 miss=1 bh=0 bm=8192 l2s=0 l2h=0 l2m=0`。⇒ **部署链闭合、R2 关闭；但缓存零命中、L2 关** | `C:\ProgramData\rb-deploy\postreboot-verify.log`（用户实跑）；`245` §1 |
| 51 | 只读追加取证（13:5x） | `Features`：`Flags=0`、`L2Letter=67('C')`、`L2SizeGB=2`、`ExcludeDirs`；`C:\RAMBoostL2c.bin` 2,147,487,456 B（mtime 11-13 10:59Z）/`.idx` **4 B**（11-14 06:12Z）；`WriteBack=0 CacheSizeMB=0 AutoMemory=1 AutoUsePct=80 BlockSize=4096 TestMode=0 TestSigned=1`；`PagingFiles=?:` 系统托管；`RB2_VOLSTATUS_MAX=8` 已用 7（余量 1）；三锚点内容复核仍 `7125d219…` | 本会话 PowerShell 7 只读（`.NET RegistryKey` + `sha256sum`）；`245` §2 |
| 52 | `volumes: 0` 根因（高置信，非变异复现） | 旧版 `C:\ProgramData\RAMBoost\boot_guard.ps1` 在 `FilterArmed!=1` 且卷类 `UpperFilters` 含 `RAMBlockCache` 时**无条件剥离**；而 `logon_disarm.ps1` 每次成功登录都写 `FilterArmed=0` ⇒ 结构性必踩 ⇒ PnP 不调 `RbAddDevice` ⇒ `DevList` 空 ⇒ `VOLSTATUS Count=0` ⇒ L2 永不打开 ⇒ `.idx` 停 4 B。修复件 mtime **11-13 15:30**，判据改为 `DeploySeq==DeployAck` 即 `exit 0` 不剥离（脚本注释自带 11:37/15:13 两态记录）。**可证伪预测**：下次重启后（`armed=0 + hasRb + seq==ack`）`UpperFilters` 必须仍含本驱动、`volumes` 不得回 0 | `boot_guard.ps1`/`logon_disarm.ps1` 原文 + `245` §4 |
| 53 | J6 前置核查（14:0x，只读） | ①**页文件在 `D`**：`Win32_PageFileUsage` → `D:\pagefile.sys alloc=65536 MB`，`PagingFiles=?:`；隔离依据 `rbio.c:450`（`CachePagingIo=0` ⇒ `IRP_PAGING_IO` 旁路）②夹具 `:836-837` 要求容器/索引**不存在**，实测两者均在 ⇒ 直接跑 prepare 必 `PREFLIGHT REFUSED` ③`l2-p0c-state.json` = `phase=pass-l2-on`（11-13 11:02）⇒ 再跑会先回滚 + `exit 3`（`:713-722`）④夹具 `Get-Sha256` 是裸 `Get-FileHash`（`:158-162`，失败返回 `$null` ⇒ preflight `$bad++`），在 `%PWSH%`=7.6.10 下可用 ⑤`D:\rbc-l2-load.bin` 128 MB 在、`C:` 余 72 GB、`D:` 余 728 GB | 本会话只读；`246` §1/§3 |
| 54 | 上一轮 B 指令作废 | `l2 enable C 2` + 手工预热读拿不到 `j6-manifest.json` 与 `p5b-blocks-*.json` ⇒ `j6_reboot_hit.py` 无判读对象；B 必须走 `RB-l2-p0c-rollback.cmd` → `RB-l2-j6-prepare.cmd` → 重启 → `RB-l2-j6-verify.cmd` | `246` §2；HANDOVER §2 已改写 |
| 55 | **J6 备料实跑成功**（14:05–14:11，用户提权双击） | `Fixture exit code: 0`、`VERDICT: FIXTURE-PASS`。计数：`l2s=275`、`l2h=772`、`post-p5b-directed dL2h=+274`、1 MB 切片 `dL2h=+16 / dL2m=0` 且该段 `dCoreMiss=+8`（"16 pieces served by RbL2FillSpan"）、`l2state=1`、`ERROR=0`；观测器 `PASS=6 FAIL=0`。产物：`C:\RAMBoostL2c.bin` 2,147,487,456 B、`.idx` 4 B、`D:\rbc-l2-load.bin` 134,217,728 B（mtime 均 14:08）；日志 `l2-p0c-20261115T060826Z.log` 19,175 B；报告 `p5b-blocks-20261115T060826Z.json` 124,638 B；`l2-p0c-state.json` = `phase=pass-l2-on` ⇒ **L2 保持 ON**。⇒ **J6 前置条件成立**；跨引导命中仍未验证 | `C:\ProgramData\rb-deploy\l2-p0c-20261115T060826Z.log` 原文；`247` §1 |
| 56 | manifest 写入失败 + 已修复（G2，14:1x） | 失败点 `行:1 字符:927` = 内联 `$h=(Get-FileHash …)` ⇒ `CommandNotFoundException` ⇒ `manifest write refused (exit=1)`，**发生在夹具已把现场改成 J6 态之后**（最坏失败时机）。同 `244`/G1 缺陷族。修复：新增 `src/scripts/j6_write_manifest.ps1`（.NET `SHA256` + `FileShare.ReadWrite`；`Get-FileHash` 在时仅作交叉校验；横幅打印 `host engine`；新鲜度 fail-closed），`RB-l2-j6-prepare.cmd` 第 90 行内联段删除改调用（138→144 行，纯 ASCII+CRLF），新增 `deliverables\RB-l2-j6-manifest-repair.cmd`（只重写 manifest）。**manifest 已落盘** 1,434 B：`baseline_boot_utc=2026-11-15T05:40:05.5000000Z`、`baseline_boot_unix=1794721205.5`、`expect_sha=7125d219…`、`blocks_json=…060826Z.json`（274 个 64 KB 对齐 LBA，`load_block_lbas` 自校验通过）、`index_prepare magic=0x00000000/header_bytes=4/parser_exit=1`（预期）。四项 fail-closed 反证全部拒写（陈旧日志 / `-StartUnix` 指向未来 / 无非同名 blocks 报告）。`check_ps_syntax files=72 fail=0 cmd_files=39`。**未重跑夹具、未回滚、未重启、未改 `Flags`** | 用户实跑输出 + 本会话实跑（`247` §2–§4） |
| 57 | J6 第二轮判读（14:28，提权） | `VERIFIER EXIT = 5`，`FAIL=0 ENV=0 INCONCLUSIVE=3`。PASS：重启证明（`baseline 05:40:05.5Z` → `current 06:27:04.5Z`，`delta=+2819 s`）、`System32==dist==三锚点==7125d219…`、容器存在（2,147,487,456 B）、索引存在（4 B）。INCONCLUSIVE：`System32`/`dist` 签名 `UNREADABLE`（工具缺陷）、`L2state=0`（真阻断）。`Features\Flags=0x4`；哨兵 64 KB 冷读 `lba=199684390912` 成功且 `coreMiss` 0→2；**`directed_reread` 被 SKIPPED，零卷读** | `C:\ProgramData\rb-deploy\j6-verify-20261115T062818Z.log`；`248` §1 |
| 58 | **B1：数据路径无法首次开容器**（代码级） | `rbL2.c:1093` `if (Extp && Extp->VolId != s_VolId) return NOT_FOUND;` 在 `RbL2LazyOpenInt(FALSE)`（`:1101`）**之前**；`s_VolId` 只在打开路径 `:706` 写入、关闭 `:922` 清零 ⇒ 开机后 `s_VolId==0`，数据路径永久过不了；唯一入口是控制面 `RbL2LazyOpen(TRUE)`（`:850`，REFRESH）。现场印证：该引导日志**零 `l2:` 行**（被拒必留 `refused`），`L2state=0` 而 `coreMiss` 在涨。`rbL2.c:697` 注释自称"探针能带 VolId 重开" ⇒ 与实现冲突，属 `[FIX R6-01]` 引入的回归。**注释写的是设计意图，实现把它切断了** | `rbL2.c:697/706/850/922/1093/1101`；`248` §2 |
| 59 | **B2：索引从未在关机时定稿** | `.idx` 4 B、mtime `2026-11-15T06:08:28Z`（= 备料期打开容器时 Unseal），14:26 关机**未写**；`Parameters\LastCleanShutdown=0` ⇒ `rbmsg.c:258` 的 `RbRegSetClean(1)` 未执行；日志无 `shutdown: L2 index save failed`。机制：`RbL2IdxSave` 在 `rbL2.c:471` 对 `s_IdxFile/s_Idx/s_Slots` 任一为空**静默返回 TRUE**（不写盘不记日志）⇒ 两种候选：B2-a H5 分支未派发到卷过滤设备 / B2-b 容器在关机前已关闭，需 §5 探测 + 一次干净重启复测区分。**索引没定稿 ⇒ 跨引导命中结构上不可能**（`RbL2IdxLoad` 无对象 ⇒ 空索引冷启动） | 文件 mtime + 注册表 + `rbmsg.c:236-258` + `rbL2.c:471`；`248` §3 |
| 60 | **B1 定案：控制面能开、数据路径不能**（14:48Z 实跑） | 提权双击 `RB-l2-control-open-probe.cmd`，**一次 `refresh` 使 `state` 0→1**（`flags=0x4` 全程不变），同引导内数据路径从未打开；`dL2Stores=0/dHits=0/dMiss=0` ⇒ `refresh` 不碰数据面，是干净判别器；`.idx` 4 B，mtime `06:08:28Z→06:48:49Z` = 打开路径写 `Magic=0`；驱动日志到 14:48 前**零 `l2:` 行**（被拒必留 `refused`）⇒ 懒开从未被调用。⇒ `rbL2.c:1093` 卷身份门在 `:1101` 之前 + `s_VolId` 仅 `:706` 写入 ⇒ **数据路径结构性永远开不了容器；`Features\Flags` 的 L2 位在任何机器上都不会自行生效**。修复提案（两行，未落地） | `249` §1；探针 14:48Z 全屏输出 |
| 61 | **`248` 两条证据作废** | ① `LastCleanShutdown=0` 不能证明 H5 没跑：`rbdriver.c:295` **每次开机**先读后清零 ⇒ 引导期间必为 0。② `.idx` mtime 冻结不能证明 tick/BootUnseal 没跑：`RbL2BootUnsealInt`（`rbL2.c:443`）仅在磁盘头 `Magic==RB2_IDX_MAGIC` 时才写那 4 字节 ⇒ 对已是 `Magic=0` 的 4 B 文件按设计不写、mtime 不动 | `249` §2 |
| 62 | **B2 重新定性 + 新增 store 侧只读协议** | `RbL2IdxSave` 即使 `used==0` 也**无条件写 32 B 头**（`rbL2.c:467` 早退 / `:488-489` 写头），而 H5 在 `IdxSaveGuarded` 返回 FALSE 时必记 `shutdown: L2 index save failed`（`rbmsg.c:253`，日志无此行）⇒ 关机时 `s_IdxFile/s_Idx/s_Slots` **为空**。全工程静默关闭只经 `RbL2Close()`（`rbL2.c:933`，`Persist=TRUE`）← `RbFeatShutdown`（`rbfeat.c:625`）← 仅卸载路径（`rbdriver.c:933`）⇒ **首要假设 B2-a：关机电源 IRP 未派发到卷过滤设备，H5 未执行**（未证实，R7）。新增 `src/scripts/l2_store_warmup.py`（无缓冲读 `D:\rbc-l2-load.bin` + `stats` 前后增量，`--expect stores\|hits\|none`）与 `deliverables\RB-l2-store-warmup.cmd`（自提权，纯 ASCII+CRLF 95 行/3,731 B）；四步协议与判决点见 `249` §4。实测：非提权 `stats` 报 `exit=3 (elevation needed?)`、`.idx` 读到 `4 B mtime=06:48:49Z`、无缓冲读 4 MiB/44.6 ms 通道可用；`check_ps_syntax files=73 fail=0 cmd_files=41` | `249` §3–§4；本会话实跑 |
| 63 | **B2-a 成立（干净关机未写索引）** | 探针第 0 段（refresh 之前）`.idx` = 4 B、mtime `06:48:49Z`，与重启前**完全一致**；`RbL2IdxSave`（`rbL2.c:466`）在 `used==0` 时仍无条件写 32 B 头（`:500`/`:512` 截断 EOF）⇒ 若执行过必然变 32 B 且 mtime 变；失败必留 `shutdown: L2 index save failed`（`rbmsg.c:254`，日志无）⇒ **未执行**，不是写失败。反证：15:13 `l2 disable` → `RbL2CloseIntEx(TRUE)` → 同一 `RbL2IdxSave` **成功写出 32 B 头**（`parse_l2_idx`：`Magic=0x32494258 Build=19 SlotCount=32756 Count=0 BootSeq=13 VolId=0x7C764E…`） | `250` §2；`C:\ProgramData\rb-deploy\l2-idx-parse-20261115T071315Z.txt` |
| 64 | **关机保存点机理收敛 = `SystemPowerState` 分支是死代码（R7 未打点）** | `RbDispatchPower`（`rbmsg.c:225-259`）全部关机动作在 `if (MinorFunction==IRP_MN_SET_POWER && Type==SystemPowerState)`（`:232-233`）内：`RbFlushAllDirty`(:239) / `RbHotSnapshot`(:240) / `RbL2IdxSaveGuarded`(:253) / `RbRegSetClean`(:258)。该组合由 Po 只发给设备栈 **PDO**，卷设备的过滤器只收 `DevicePowerState` ⇒ 恒不成立。**连带**：`LastCleanShutdown` 读不到 1 可能不是 `rbdriver.c:295` 清零，而是**从未置 1**（与 `249` 的解释并列，不是替代）；`RbHotSnapshot` 从未在关机执行。**不扩范围**：`RbFlushAllDirty` 未执行**不能**推断关机丢数据（`IRP_MJ_FLUSH_BUFFERS` → `RbDispatchFlush`（`rbio.c:580`）仍由 FS 下发，该路径在关机序列中是否被调用未验证） | `250` §3 |
| 65 | **B3：`--expect hits` 判据缺陷（我方判据错，非驱动缺陷）** | L2 唯一写入来源 = core 淘汰回调 `RbFeatOnEvict`（`rbfeat.c:867`）→ `RbEvictJob`（`:842`）→ `RbL2Store`（`rbL2.c:1153`）；读路径 `RbFeatOnMiss`（`rbfeat.c:819`）只探测不填充。三道门：`RB2F_L2`、`RbL2State()==1`、**`Hits>=2`**（`:886` 冷块过滤）⇒ 128 MiB 顺序首读必然 `dL2Stores=0`（设计行为）。叠加空索引 `Count=0` ⇒ `dL2Hits>0` 结构性不可满足。**反面证据**：`dL2Miss=+1037` 说明探测在 `state=1` 后被调用 1037 次 ⇒ 容器打开后数据面可用。处置：`l2_store_warmup.py` 改三态 + `stores` 模式改"二次读触发淘汰"（未改） | `250` §5 |
| 66 | **A 批次签名完成**（16:25，用户提权双击 `RB-sign-driver.cmd`） | `sign-driver-20261115T082523Z.log`：`elevated=True`、`Successfully signed`、`verify /pa` `errors: 0`/`warnings: 0`、`Authenticode=Valid`（`CN=RAMBoostFS Root`）。产出 **`7d6222f3…c7755` / 192,736 B**；未签名件 `641a0a13…`/190,464 B ⇒ **+2,272 B** = Authenticode 证书 + PKCS#7。旧件备份 `sign-backup-20261115T082523Z`（`7125d219…`/197,960 B）。三锚点全部同步为 `7d6222f3…`。**读法**：`signtool verify` 打印的 `Hash of file (sha256): D91B0243…` 是 signtool 的 PE 摘要口径，与文件整体 SHA256 不同，三锚点用的是后者。 |
| 67 | **补丁构建已部署进 System32**（19:56:34，用户提权双击 `RB-deploy-driver.cmd`） | 前置闸四源同哈希 + 签名 Valid ⇒ `deploy.ps1 exit=0`。`live 7125d219… → 7d6222f3…`（`Copy-Item` 直接写入，未走 `MoveFileEx`）、`UpperFilters=[volsnap, RAMBlockCache]`、`BOOT_START / System Bus Extender / ErrorControl=NORMAL`、`TestSigned=1`、`Signature Signer=(empty)`、`Features\Flags=0`、**`DeploySeq 53→54`**、`DeployAck=0`、`BootFailCount=0`、`LastBootHealthy=0`、`FilterArmed=1`；`RAMBoostBootGuard`(3,520 B) / `RAMBoostLogonDisarm`(3,532 B) 磁盘 XML 核对通过；post-copy `SHA256 match; deployed sys verified`。**同一入口 25 秒后被重复点击一次**（`deploy-apply-20261115T115659Z.log`）⇒ `DeploySeq 54→55`，幂等无害，**勿再点第三次**。 |
| 68 | **部署后未重启 ⇒ 新件未生效 + 观察期 pin 会假 FAIL** | ① `LastBootUpTime=15:08:04`（uptime 289 min）⇒ 运行中映像仍是 `7125d219…` 构建；`System32` 文件已是 `7d6222f3…`（mtime 16:25:23），**只有重启才加载新件**。② 下次引导 `rbdriver.c:303` 判 `depSeq(55)!=depAck(0)` ⇒ `grace=TRUE`、只消费不计失败、`DeployAck→55`；`armed && fails>=1 && !grace` 不成立 ⇒ **本引导自断环不触发**（V10.3 既有语义）⇒ 若新驱动真挂，**勿反复重启**，走 WinRE `src\scripts\offline_rollback.cmd`。③ **`C:\Users\Public\o9\o9_fix_deploy_result.txt` 末条 `SIGNED sha=` 仍为 `7125d219…`**，而 `o9_watch.ps1:53` 取该文件**最后一条**作 pin ⇒ **11-16 09:30 巡检必然报 `System32 sys` drift（假 FAIL）**；处置 = V1 通过后**追加**一条 `SIGNED sha=7d6222f3…`（不改历史、不改脚本）。 |
| 69 | **20:06:14 新引导已加载补丁构建 `7d6222f3…`** | `postreboot-verify.log`（20:10:00 提权）：`last boot=12:06:14.5Z`、日志 `12:06:16.997Z WARN [333] first boot after deploy: grace, fail not counted` + `12:06:16.998Z INFO [1258] DriverEntry ok v10.4.1.19` + 7 条 `AddDevice`；`DeploySeq=55 DeployAck=55 LastBootHealthy=1 FilterArmed=0 BootFailCount=0 Flags=0x0` ⇒ 宽限消费且判健康开机，`boot_guard.ps1`（11-13 15:30 版）未剥 `UpperFilters`，`volumes: 7 / D: accelerated (none)` | `255` §1 |
| 70 | **V1 的 2 条 FAIL = 验收器 T3 基线过期，非部署缺陷** | 20:10 原始 `PASS=6 FAIL=2`，FAIL 仅 C1/C1b；改前 `RB-postreboot-verify.ps1:23` `$PIN=7125d219…`（上一代签名件），而 `sync_anchors.ps1` 只同步三锚点。修 pin 为 `7d6222f3…` + 新增 C0（pin==sidecar==2 锚点，空集/缺失/异常一律 FAIL）+ C1 文案去硬编码；修正版非提权复跑 `C0/C1/C1b/C2/C3a/C3b/C4/C6` 8 项 PASS，C5 由 20:10 提权 `volumes=7` 覆盖。**修正版未在提权态跑过 ⇒ 不宣称单次 9/0** | `255` §2–§4；改前备份 `.workbuddy/patch-251-backup/RB-postreboot-verify.ps1.pre255`（`2c0f3390…`） |
| 71 | **观察期基线重锚完成（11-16 09:30 隐患消除）** | `C:\Users\Public\o9\o9_fix_deploy_result.txt` 追加 1,096 B ASCII+CRLF：`SIGNED sha=7d6222f3… status=Valid`；`new.startswith(old_raw)=True`（历史行逐字节未变）、`o9_watch.ps1` 零改动；只读模拟 `pin == System32 live == 7d6222f3… / match=True`。`o9_watch.ps1:84` 的 `System32 sys` 不再假 FAIL | `255` §5 |
| 72 | **两个判读陷阱定案** | ① 全日志 `pwr:` = **0 行不可判 P2**：20:05 关机时内核仍是 15:08 加载的旧映像 `7125d219…`（无 P2 打点代码），新件只在 20:06 引导进内存 ⇒ 零行是预期，需「关机时新驱动在内存」的一次正常重启。② `rbfeatctl l2 enable` **自带 REFRESH**（`src/ctl/rbfeatctl.c:271`）⇒ `254` 的「enable 后不发 refresh 直接读」V2 指令作废；P1 干净判据必须跨一次「L2 flag 已开的新引导」。**V2/V3 合并到一次重启可同时拿 P1/P2/B2/P4 四个判决** | `255` §6–§7 |
| 73 | **V2/V3 一键入口落地（`256`）：静态/离线验证通过，完整链路未实跑** | 新增 `src/scripts/l2_p1_prepare.py`(10,755 B) + `l2_p1_verify.py`(13,713 B) + `deliverables/RB-l2-p1-prepare.cmd`(2,976 B) + `RB-l2-p1-verify.cmd`(2,738 B)，`.cmd` 纯 ASCII+CRLF / `.py` UTF-8 无 BOM+LF。prepare 前置闸 10 项 fail-closed（四源同哈希 / Valid / `Flags=0` / 三文件 absent / C: ≥3 GiB / `D: accelerated` / 09:30 时限）；verify **第 0 段在读 D: 之前**取 `.idx`(大小+mtime+Count+前 32 B hex) / `pwr:` 行+解码 / pre stats，全程不发 refresh、不写配置。实跑 `prepare --check` **EXIT=0**、`verify --check` 无 baseline **EXIT=2**、判决三分支离线单测 rc **0/1/5** 全过、`py_compile` OK、`check_ps_syntax files=75 fail=0 cmd_files=45`。**内核/`dist/`/三锚点/System32/`Features`/git 零改动，未进入窗口、未重启。** | `256` §0–§4；预检日志 `C:\ProgramData\rb-deploy\l2-p1-prepare-check-20261115T124527Z.log` |
| 74 | **P1 补丁真机生效（分析结论，脚本判 INCONCLUSIVE = B4 判据缺陷）** | `.idx` mtime 从 prepare 的 `13:56:49Z` 变为开机后 `13:59:31Z`（仍 4 B / 头 32 B 全 0）；`RbL2BootUnsealInt` 只在 `magic==RB2_IDX_MAGIC` 时写（`rbL2.c:446`），头是 0 故不写 ⇒ 该写只可能来自 `RbL2IdxUnseal`（`:371`），而它**只在 `RbL2LazyOpenInt` 成功路径**执行（`:813/:819`，`:844` 置 `s_State=1`）。开机后**无 REFRESH**：控制面 `RbL2LazyOpen()` 唯一调用者 = `rbfeat.c:718` 的 `RB2_IOCTL_REFRESH`；`Rb2Init` 只调 `Rb2ReloadFlags()`（`rbfeat.c:542`）；两个守护脚本无 refresh ⇒ 容器由**数据路径** `RbL2LazyOpenInt(FALSE)`（`:1112/:1215`）打开。与旧构建「`state=0`、必须人工 refresh」（`249`）前后对照闭合。verify 的 `pre state=1 / l2m=1 / bm=8192` 一致。**B4**：`pre.state==0` 前提在真机结构性不可满足（开机后自然 IO 约 59 s 抢先打开），判据未改、退出码未改、INCONCLUSIVE 未改写为 PASS | `257` §2；`l2-p1-verdict-20261115T135956Z.json`、`l2-p1-baseline.json` |
| 75 | **P2 有效证据 + 根因升级为「`IRP_MJ_POWER` 未派发」** | ① 二进制实证：`dist/RAMBlockCache.sys`(192,736 B) 内 `pwr: SYSTEM power irp` / `pwr: DEVICE power irp` 的 UTF-16LE 字符串**各 1 次**、`shutdown: L2 index save failed` 也在 ⇒ 打点编译进部署件；② `rbdriver.c:1113` 注册了 `MajorFunction[IRP_MJ_POWER]=RbDispatchPower`；③ 20:06 引导加载的新件一直跑到 21:58 关机（本次关机新驱动在内存，与 `255` 的零行不可判不同）；④ 全 `driver-*.log` 目录 `pwr:` **零命中**、本引导段 `ERROR=0 / l2:=0` ⇒ **`RbDispatchPower` 入口一次都没进**。比 `250` 的「SystemPowerState 分支死代码」更彻底：连 `DevicePowerState` 都没到（卷是逻辑设备栈、不参与 D0–D3 转换；R7：机理为与证据一致的解释，未做 IRP 运行时追踪）。连带 `RbFlushAllDirty`/`RbHotSnapshot`/`RbL2IdxSaveGuarded`/`RbRegSetClean(1)` 从未执行；`RbRegSetClean` 唯一写 1 点 `rbmsg.c:279` ⇒ `LastCleanShutdown=1` 从未置过。**不得称「关机会丢数据」**：`IRP_MJ_FLUSH_BUFFERS`（`rbio.c:580`）关机是否被调用未验证 | `257` §3；`dist` 字符串检索、全部驱动日志 |
| 76 | **B2-a 确认 + 第三次独立反证；J6 未建立** | verify 第 0 段（读 D: 之前）`.idx=4 B / Count=None`，`RbL2IdxSave`（`rbL2.c:466`）在 `used==0` 仍无条件写 32 B 头（`:500`）⇒ 关机未执行；写失败必留 `shutdown: L2 index save failed`（日志无）。反证：rollback 的 `l2 disable` 走 `RbL2CloseIntEx(TRUE)` → 同一 `RbL2IdxSave` 成功写出 `32 bytes / Magic=0x32494258 / Build=19 / SlotCount=32756 / Count=0 / BootSeq=15 / VolId=0x7C764E2AF79F2F76 / Crc calc match` ⇒ 写盘机制、`s_Slots`、`s_VolId` 全正常，差异只在触发点（BootSeq 13→15 与两次引导吻合）。`dL2Hits=0` 属空索引结构性不可命中；`dCoreMiss=+1037` 与 `dL2Miss=+1037` 精确 1:1 ⇒ 容器打开后探测通路正常 | `257` §4–§5；`l2-p0c-20261115T140627Z.log` |
| 77 | **根除提案（未落地）+ rollback 回执** | `IRP_MJ_POWER` 不到卷过滤设备 ⇒ 改 `RbDispatchPower` 条件或迁到 `DevicePowerState` 均无效。正确机制 = `IoRegisterShutdownNotification(FilterDeviceObject)` + 把 `rbdriver.c:1117` 的 `IRP_MJ_SHUTDOWN=RbPassThrough` 换成真正关机分派（PASSIVE_LEVEL、文件系统仍可用，无需 `IoQueueWorkItem` 延迟完成 power IRP），移除路径配对 `IoUnregisterShutdownNotification`；风险 = `RbRegSetClean(1)` 生效后 `rbdriver.c:302-331` 安全网首次上线，须 2 次干净 + 1 次非干净重启单独验证。**须独立红队 + 独立复核 + 用户拍板，未实现/未编译/未部署。** rollback 回执：`Flags=0x0`、L2Letter/L2SizeGB absent、三删、只读观测 `PASS=6 FAIL=0 UNKNOWN=0`、三锚点 `7d6222f3…` Valid、Verifier 加载=1 卸载=0、`boot=21:58:32`、本引导段 `ERROR=0 / l2:=0` ⇒ 11-16 09:30 巡检无风险；独立复核 `Flags=0` 且三文件 `exists=False` | `257` §6–§7；`l2-p0c-20261115T140627Z.log` |
| 78 | **B2 根除补丁草案（`258`，源码零改动）** | 用户选 A。`257` 已证 `IRP_MJ_POWER` 未派发到卷过滤设备 ⇒ 改 `RbDispatchPower` 条件无效，改走 WDM 显式关机通知：`IoRegisterShutdownNotification(g_Rb.ControlDevice)` + `rbdriver.c:1117` 的 `IRP_MJ_SHUTDOWN=RbPassThrough` 换 `RbDispatchShutdown`；把 `rbmsg.c:239-279` 四步持久化抽成 `RbShutdownPersist()`（一次性闩 `s_ShutdownDone`）+ **R7 运行时打点** `shutdown: persist begin/done`；`RbUnload` 删控制设备前 `IoUnregisterShutdownNotification`；注册失败 **fail-closed**。**WDK 约束**：`PASSIVE_LEVEL`；在文件系统刷新之前且 Po 发 `PowerSystemShutdown` SET_POWER 之前派发 ⇒ `ZwWriteFile`/卷 IO 可用；仅关机（休眠/睡眠不触发）；每个注册设备一个 IRP；`Wdm.h`+`NtosKrnl.lib`（`build/sources.manifest.json:104` 已链接）。方案 A 注册控制设备（不在设备栈，1 个 IRP，生命周期=驱动）优于备选 B 注册卷 FiDO（7 IRP + 多条 `RbVolumeRemove` 拆除路径）。**红队 11 条**：FS 可用性、非 PnP 设备注册合法性、`RbFlushAllDirty` 与 FS flush 互等、`s_Ops` 竞争、`RbRegSetClean(1)` 连带 `BootFailCount=0`、闩失败语义、休眠/睡眠不再 flush、fail-closed、`RbUnload` abort 时序、`IoCompleteRequest` 不下传、P2 打点保留。**边界**：`RbL2IdxSave` 的 `h.Count=used`，条目只由 `RbFeatOnEvict`（`Hits>=2`）填充 ⇒ 32 B 定稿 ≠ J6 命中，仍需「二次读触发淘汰 → `Count>0` → 重启 `dL2Hits>0`」独立一轮。验证判据 = 日志 `shutdown: persist` + `.idx ≥32 B` 且 mtime=关机时刻；另需 2 干净 + 1 非干净重启验开机自检首次生效。**本轮源码/`dist/`/三锚点/System32/服务配置/`Features`/git 零改动，未编译/未签名/未部署/未重启。** | `258` §0–§8 |
| 79 | **三路独立红队一致 REJECT `258` 现文（`259`）；机制方向保留** | 用户选「2」。三路只读代理（A WDM 关机语义 / B 并发生命周期 / C 验收纪律）互不通气，均给 `REJECT`；`258` 文首已加醒目作废标记（只增不改）。**三路共证**：① `s_ShutdownDone` 是 `rbmsg.c` 文件内 static，hiberboot 恢复不重跑 `DriverEntry`（`rbdriver.c:1064` 的 `RtlZeroMemory(&g_Rb)` 也不覆盖它）⇒ 闩恒 1、之后每次关机静默不落盘（修法 = **删闩**，控制设备天然一个 IRP）；② `258:115` 的 `RbShutdownPersist(0)` 从 power 侧抢先消费闩，真 `IRP_MJ_SHUTDOWN` 直接 return（修法 = 删 power 侧调用、只留单通道）。**两路共证**：快速启动（Win11 默认关机 = S4 hybrid 不派发 shutdown IRP，而 §7 V3「开始菜单重启」= full shutdown 必触发 ⇒ 验证只覆盖重启）；`RbFlushAllDirty` 全量回写累计无上界 vs 关机 watchdog。**B 独家致命**：`Rb2Tick`（`rbfeat.c:504-525`）无卸载门控、`RbFeatShutdown` 只在 `RbUnload` 调用 ⇒ 关机时仍在跑，`RbL2Periodic:570` 置 `s_Halt` 使 `RbL2IdxSaveGuarded:543` 直接 FALSE，**索引仍不定稿**（须先停 tick/排空 worker）；§2.2 替换范围会误删 `rbmsg.c:251 PoStartNextPowerIrp`（电源序列挂死）；`IoUnregisterShutdownNotification` 不等在途 dispatch ⇒ UAF。**C 独家致命**：§7 V3 结构性假阴性 —— 修好后下一引导 `RbL2BootUnsealInt:448-449` / `RbL2IdxUnseal:371-380` 必改写 `.idx` mtime，重启后查「mtime=关机时刻」真修好也判 FAIL；且 32 B 头可由 `l2 disable` 产生、`persist begin/done` 无条件打 ⇒ 假阳性。`RbRegSetClean(1)`（`rbdriver.c:216-217`）会 `BootFailCount=0` 抹平累积失败，而 `logon_disarm.ps1:9` 的 `healthy=1` 本已一票通过 ⇒ **`257` §6「安全网第一次上线」是高估**；回滚级别 3/4 缺逆向步骤（`$PIN` 改回、第五处追加旧哈希）、级别 4 直接 deploy 会 fail-closed；V4 非干净重启无造法、V5 会删 `.idx` 毁证据；门禁漏 Gate16/18/21/23、README:16、驱动 `/W3` 非 `/W4`。A 判定**注册控制设备 PASS**（WDK 无对象类型限制，OSR 39553/50048 有先例），但「26100 是否真收到 IRP」与「hybrid 是否派发」三路一致写**未确证**，必须靠运行时打点。**更正 4 条既有结论**（`259` §5）。v2 十条最小必改见 `259` §6；下一步三条路线见 §8（推荐 3→1：先出只加 `IRP_MJ_SHUTDOWN` 打点的最小诊断构建）。**本轮源码/`dist/`/三锚点/System32/服务配置/`Features`/git 零改动；三路代理全程只读、未构建/未跑门禁/未部署。** | `259` §0–§8 |
| 80 | **路线 3 落地：B2 关机通道最小诊断件（`260`），编译/回归/门禁全绿，未签名未部署** | 用户选「3」。源码 3 文件 **+60/−1**（备份 `.workbuddy/patch-260-backup/`）：`rb_common.h` 加 `DRIVER_DISPATCH RbDispatchShutdownDiag`；`rbmsg.c` 新增 `RbDispatchShutdownDiag()` = `InterlockedIncrement` + `KeGetCurrentIrql` + `RbLog(1,__LINE__,pack,L"diag: IRP_MJ_SHUTDOWN seen (NO persist performed)")` + `IoCompleteRequest`（pack = `IRQL<<28 | isCtrl<<24 | 计数`）；`rbdriver.c:1117` 换分派、`DriverEntry` 最后可失败动作之后 `IoRegisterShutdownNotification(g_Rb.ControlDevice)`（诊断件**不 fail-closed**，只记日志；生产件必须）、`RbUnload` 删控制设备前注销。**严格不改行为**：无 `RbFlushAllDirty`/`RbHotSnapshot`/`RbL2IdxSaveGuarded`/`RbRegSetClean` 调用、**无 `s_ShutdownDone` 一次性闩**（避 `259` F2）、`RbDispatchPower` 原样（含 P2 打点）；唯一行为变化 = `IRP_MJ_SHUTDOWN` 返回 `STATUS_INVALID_DEVICE_REQUEST` → `STATUS_SUCCESS`（WDM 要求注册设备自行完成）。**实跑**：`-Target driver` BUILD OK（30 源文件全 ok，未签名 `da43c29190d21488d95a94438a4edb44db1293767a0da4b9fb738ce76374bfbd`/190,464 B，三条 diag 宽字符串已确认在二进制）；`-Target core` `compiled=66 skipped=0 / RUN_FAIL=0`；`-Target gates` **ALL GATES PASS**；`check_ps_syntax files=75 fail=0 cmd_files=45`；`check_signature` Valid（`dist` 仍 `7d6222f3…`）；`qa_teeth killed=3/3 PASS`；`qa_w4check cache TU 6/6 warnings=0`（驱动实际 `/W3`，见 `259` C4）。**未签名/未部署/未重启/未改 `dist/`·三锚点·System32·服务配置·`Flags`·git**；现场 `Flags=0x0`、三删。下一步 = `RB-sign-driver.cmd`（1 UAC）→ 同步第四处 `$PIN` + 第五处 `SIGNED sha=` → `RB-deploy-driver.cmd`（1 UAC）→ 重启 → `PASS=9 FAIL=0` + `diag: IoRegisterShutdownNotification(control)` `Status=0` → 两轮 `shutdown /s`（hybrid）/ `shutdown /r`（full）查 `diag: IRP_MJ_SHUTDOWN seen`，按 `260` §3.3 矩阵答 Q1/Q2。**诊断件不改变 B2 现状（`.idx` 仍 4 B 属预期）。** | `260` §0–§5 |
| 81 | **诊断件签名完成 + 第四处基线同步（`261`）；第五处待 V1** | 用户跑 `RB-sign-driver.cmd` `exit 0`（日志 `sign-driver-20261115T161021Z.log`）：源 `da43c291…`/190,464 B → `signtool sign /sm /s My /sha1 DF1A0ADA…BA431 /fd SHA256` → `verify /pa` 0 warn/0 error、`Authenticode=Valid` ⇒ **`2053c33bb59c66693d9ca6f10741c9c58fd12c0b9341d53956d7ed44735594af`/192,736 B**（PE 摘要 `990B9F3C…` 是 signtool 口径，与整体哈希不同属正常）；旧件备份 `sign-backup-20261115T161021Z`；`dist/` + 三锚点 `7d6222f3… → 2053c33b…`；**System32 仍 `7d6222f3…`**（部署独立审批）。**主线程本轮同步**：第四处 `deliverables\RB-postreboot-verify.ps1:28` `$PIN` → `2053c33b…`（BOM+CRLF 保留，17,464 B）、`README.md:17` → `2053c33b…`（Gate22 校验项）；`:16` Setup.exe `bba5b573…` 未变。**第五处 `C:\Users\Public\o9\o9_fix_deploy_result.txt` 末条仍 `7d6222f3…`，按 `255` 同一纪律等 V1 真机验收后追加**（记录代表「已验收基线」，此刻追加 = 拿未部署件重锚观察期；00:1x 距 09:30 约 9 小时）。**复核**：`-Target gates` **ALL GATES PASS**、Gate22 `max=260 next=261 [OK]`、验收器非提权复跑 **`C0 PASS`**（pin==sidecar==2 锚点）、`C2 Valid`；**`C1/C1b` FAIL 是部署前必然状态**（live `7d6222f3…` != pin、dist != live），部署后应转 PASS；`reg.exe` 被宿主黑名单拦（fallback，未重试未绕行）。**本轮内核 `.c/.h` 零改动**；`dist/`/三锚点变更由用户运行的签名入口完成；现场 `Flags=0x0`、三删、git 未提交。逆序回滚八步见 `261` §4。 | `261` §0–§6 |
| 82 | **诊断件 V1 真机验收通过 + 第五处基线闭合（`262`）** | 用户部署 `2053c33b…` 并正常重启（`boot=16:23:09Z`）后跑 `RB-postreboot-verify.cmd` ⇒ **`PASS=9 FAIL=0 WARN=0 / exit 0`**：C0/C1/C1b/C2/C3a/C3b/C4/C5/C6 全 PASS，`live==dist==2053c33b…`/192,736 B/Valid、`Boot+Running`、`UpperFilters=volsnap|RAMBlockCache`、`volumes:7 / D: accelerated (none)`、`DeploySeq=DeployAck=56`、`LastBootHealthy=1`、`FilterArmed=0`、`BootFailCount=0`、`Flags=0x0`、无 PFRO、两守护任务 Ready、stats `flags=0 l2*=0`。**关机通知注册成功**：`driver-20261116.log` 有 `16:23:11.936Z INFO [1270] diag: IoRegisterShutdownNotification(control)` 且**无** `diag: shutdown notification NOT registered`（失败分支 ERROR 级）；`RbLog(0,...,STATUS_SUCCESS,...)` 的 Status=0 不打印，故该行无 `0x00000000` 属正常。**第五处基线兑现**：`C:\Users\Public\o9\o9_fix_deploy_result.txt` 追加 1,281 B ASCII+CRLF（只增不改、历史行逐字节未变、`o9_watch.ps1` 零改动），末条 `SIGNED sha=2053c33b… status=Valid`；只读回读 `pin == System32 live == 2053c33b… / match=True` ⇒ **09:30 巡检不误报**。**下一步（未执行）** = 轮 A `shutdown /s /t 0`（hybrid，手动开机）/ 轮 B `shutdown /r /t 0`（full），各查 `diag: IRP_MJ_SHUTDOWN seen (NO persist performed)`，按 `260` §3.3 矩阵答 Q1/Q2；日志按本地日期切分查 `driver-20261116.log`。**诊断件不改 B2 现状（`.idx` 仍 4 B 属预期），V1 PASS 不等于 B2 已修。****本轮内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/git 零改动**；R8 部署重启已完成，两轮属验证动作。回滚见 `262` §5。 | `262` §0–§6 |
| 83 | **两轮关机实验判读（`263`）：Q1 YES、Q2 未测成、发现日志非同步落盘** | 用户跑 `00:39:16` 开始菜单「重启」与 `00:41:51`「关闭电源」。**Q1 已证**：`driver-20261116.log:27` = `16:39:32.658Z WARN [58] 0x01000001 diag: IRP_MJ_SHUTDOWN seen (NO persist performed)`；pack `0x01000001` = IRQL 0(PASSIVE) / bit24=1(dev==ControlDevice) / count=1；与 Kernel-Power 109 `Power Action Reboot`(00:39:31)、Kernel-General 13 `16:39:32.799Z` 差 0.14 s；三次 `DriverEntry` 均有 `diag: IoRegisterShutdownNotification(control)` 且无失败行 ⇒ **非 PnP 控制设备在 26100 确实收到 `IRP_MJ_SHUTDOWN`**，红队 A 保留意见解除。**Q2 未测成**：`HiberbootEnabled=0`（`HibernateEnabled` absent），两次分别是 1074「关机类型: 重启」/ 109 `Power Action Reboot` 与 1074「关闭电源」/ 109 `Power Action Shutdown Off`，**都是完整关机无 S4 hybrid**；三次 `DriverEntry ok`(16:23:11/16:40:19/16:43:42) 全冷启、`LastBootUpTime=00:43:39` ⇒ `259` F1 既未触发也未能否决。**新发现**：`rblog.c:35-60` 的 `RbLog` **只写内核内存环 `g_Log[512]`、全文无 `ZwWriteFile`**，文件日志由用户态经 `IOCTL_RB_LOGQ(0x809)`（`rbctl.c:1047`）旁路抽取；第二次 ShutdownOff 无 `diag:` 行 ⇒ 「日志没落盘」与「该 action 未派发 IRP」两解并列，**按 R7 不能判成未派发**。**对 v2**：R7 触发证据必须换同步持久化标记（注册表/哨兵文件），且须分别覆盖 Reboot 与 ShutdownOff；`259` F2/F3/F4/F7/F10 仍未解。三条路线 A（启用快速启动再测）/ **B 推荐（第二版诊断件加同步哨兵）** / C（直接进 v2，ShutdownOff 派发列为首要门）待用户拍板。**本轮只读判读，内核/`dist/`/三锚点/System32/服务配置/`Features`/第五处基线/git 零改动**；现场 `live==dist==2053c33b…`、`Flags=0x0`、三删、09:30 无风险。 | `263` §0–§7 |
| 84 | **路线 B 落地：第二版诊断件 + 同步哨兵 + 只读判读脚本（`264`），编译/回归/门禁全绿，未签名未部署** | 用户选 B。只改 `src/driver/rbmsg.c`（**+76/−22**，326→380 行），新增 `src/scripts/read_shutdown_sentinel.py`；`rbdriver.c`/`rb_common.h` 哈希与 `.workbuddy\patch-264-backup\` 完全一致（零改动）。**双同步标记**：① `Parameters\DiagShutdownSeq` 经 `Rb2GetDW`（`rb_common2.h:121`）读-改-写**跨引导累计** + `RbRegSetDW`（`rbdriver.c:76` 同步 `ZwSetValueKey`）；② `C:\ProgramData\rb-deploy\shutdown-sentinel.bin` 用 `FILE_APPEND_DATA|SYNCHRONIZE` + `FILE_OPEN_IF` + `FILE_WRITE_THROUGH` 追加 24 B 记录（`<6I`：Magic `0x52424433` / total / IRQL / isControl / FILETIME 低高 32）。`RbLog` 降为 best-effort（Status 改放哨兵写 NTSTATUS）。**三态**：reg 递增+文件条数匹配 ⇒ IRP 派发且关机 `Zw*File` 可用；reg 递增+文件不足 ⇒ 派发但文件 IO 死；reg 不变 ⇒ 未派发。**严格不变**：无 `RbFlushAllDirty`/`RbHotSnapshot`/`RbL2IdxSaveGuarded`/`RbRegSetClean`、无一次性闩、`RbDispatchPower` 原样、`Flags`/回写/WBCOAL/L2 窗口零改动。**实跑**：`-Target driver` BUILD OK（未签名 **`20eafc1a160950f739a7b314f80e429d514aaab2111d67e84cb4b4c54e9212f7`/191,488 B**，四条关键宽字符串在二进制里）；`-Target core` `RUN_FAIL=0`；`-Target gates` **ALL GATES PASS**；`qa_teeth killed=3/3`；`qa_w4check 6/6`；判读脚本 `py_compile -W error::SyntaxWarning` 无警告、离线五组合单测全过；**部署前基线 `reg=0 / sentinel 0 B / rc=3`**。**未签名/未部署/未重启/未改 `dist/`·三锚点·System32·服务配置·`Features`·第五处基线·git**；`dist` 仍 `2053c33b…` Valid。下一步 = 签名（1 UAC）→ 同步第四处 `$PIN`+README:17（第五处等新版 V1）→ 部署（1 UAC）→ 重启 → `PASS=9 FAIL=0` → 追加第五处 → 两轮 `shutdown /s`/`shutdown /r` → `read_shutdown_sentinel.py` 三态判读（期望 `reg=2/records=2`）。 | `264` §0–§7 |
| 85 | **第二版诊断件签名完成 + 第四处基线同步（`265`）；第五处待新 V1** | 用户跑 `RB-sign-driver.cmd` `exit 0`（`sign-driver-20261115T173345Z.log`）：源 `20eafc1a…`/191,488 B → `signtool sign` + `verify /pa` 0 warn/0 error + `Authenticode=Valid` ⇒ **`85d5231ec465d88261a5f44c102c359d6306a6dabd643956c6ac2a07fac48403`/193,760 B**（PE 摘要 `51887DC9…` 是 signtool 口径）；旧件备份 `sign-backup-20261115T173345Z`；`dist/`+三锚点 `2053c33b… → 85d5231e…`；**System32 仍 `2053c33b…`**。**主线程本轮同步**第四处 `deliverables\RB-postreboot-verify.ps1:28` `$PIN` → `85d5231e…`（BOM+CRLF 原样）与 `README.md:17` → `85d5231e…`；`:16` Setup.exe 哈希未动。**第五处 `C:\Users\Public\o9\o9_fix_deploy_result.txt` 末条仍 `2053c33b…`，按 `255`/`262` 同一纪律等新版 V1 后追加**（当前 System32 与 pin 同为 `2053c33b…`，09:30 巡检现在不误报）。**复核**：`-Target gates` **ALL GATES PASS**、Gate22 `max=264 next=265 [OK]`、验收器非提权复跑 **`C0 PASS`**（pin==sidecar==2 锚点）、`C2 Valid`；**`C1/C1b` FAIL 是部署前必然状态**；`reg.exe` 被宿主黑名单拦（fallback，未重试未绕行）。**本轮内核 `.c/.h` 零改动**；`dist/`/三锚点变更由用户运行的签名入口完成；`DiagShutdownSeq` 仍 0 / 哨兵文件不存在；现场 `Flags=0x0`、三删、git 未提交。下一步 = 部署（1 UAC）→ 重启 → `PASS=9 FAIL=0` → 我追加第五处并回读 → 两轮 `shutdown /s`/`shutdown /r` → `read_shutdown_sentinel.py` 三态判读（期望 `reg=2/records=2`）。逆序回滚见 `265` §4。 | `265` §0–§6 |
| 86 | **第二版哨兵诊断件 V1 真机验收通过 + 第五处基线闭合（`266`）** | 用户部署 `85d5231e…` 并正常重启（`boot=2026-11-15T17:41:19.5Z`）后跑 `RB-postreboot-verify.cmd` ⇒ **`PASS=9 FAIL=0 WARN=0 / exit 0`**：C0/C1/C1b/C2/C3a/C3b/C4/C5/C6 全 PASS，`live==dist==85d5231e…`/193,760 B/Valid、`Boot+Running`、`UpperFilters=volsnap|RAMBlockCache`、`volumes:7 / D: accelerated (none)`、`DeploySeq=DeployAck=57`（宽限消费）、`LastBootHealthy=1`、`FilterArmed=0`、`BootFailCount=0`、`Flags=0x0`、无 PFRO、两守护任务 Ready、stats `flags=0 l2*=0`。**注册成功**：`driver-20261116.log` 有 `17:41:21.968Z INFO [1270] diag: IoRegisterShutdownNotification(control)`，全日志无 `NOT registered`/`ERROR` 行；本引导尚无 `IRP_MJ_SHUTDOWN seen` 属正确（部署后未发生关机），`16:39:32.658Z` 那条属上一代件。**第五处基线兑现**：`C:\Users\Public\o9\o9_fix_deploy_result.txt` 追加 1,507 B ASCII+CRLF（只增不改、`new.startswith(old_raw)=True`、`o9_watch.ps1` 零改动），末条 `SIGNED sha=85d5231e… status=Valid`；只读回读 `pin == System32 live == 85d5231e… / match=True` ⇒ **09:30 巡检不误报**。**部署前哨兵基线干净**：`DiagShutdownSeq` absent、`shutdown-sentinel.bin` 不存在、`Flags=0`、L2 三删 ⇒ 两轮增量可干净归因。**下一步（未执行）** = 轮 A `shutdown /s`（`Power Action Shutdown Off`）/ 轮 B `shutdown /r`（`Power Action Reboot`），随后 `read_shutdown_sentinel.py` 三态判读（期望 `reg=2/records=2`）。**本机 `HiberbootEnabled=0` ⇒ `263` Q2 未回答；`259` F2/F3/F4/F7/F10 未解；V1 PASS ≠ B2 已修（`.idx` 仍 4 B 属预期）。****本轮只读判读 + 一处基线追加**：内核 `.c/.h`/`dist/`/三锚点/System32/服务配置/`Features`/`README.md`/`o9_watch.ps1`/git 零改动；另按系统要求精简重写 `.workbuddy/memory/MEMORY.md`（原文 >14k 字符注入截断）。已部署态八步回滚见 `266` §6。 | `266` §0–§8 |
| 87 | **一次性收口方案（`267`）：A 类零重启工作全做完，B 类关机实验合并成一批** | 用户要求「先把其他的一次性搞完，减少重启次数」。**新增**：`src/scripts/shutdown_experiment_report.py`（12,212 B）+ `deliverables\RB-shutdown-verdict.cmd`（2,684 B，自提权、纯 ASCII+CRLF）；一次双击聚合 ① `DiagShutdownSeq` ② `shutdown-sentinel.bin` 记录 ③ Windows 事件 1074/109/13 自动归因（±180 s 匹配，1074 优先，fail-soft）④ 驱动日志 `diag:` 行（best-effort，`DEPLOY_BOOT_UTC` 之前标 `[historical]`）⑤ `HiberbootEnabled`，落盘 `shutdown-verdict-<utc>.json/.txt`；严格只读（不写注册表/Flags/配置，不 refresh/回滚/重启）。**实跑**：`py_compile -W error` 零警告、`--check` 干净基线 `rc=3`、三态 `rc=0/3/4` + 四种 action 分类 + 三种时间归因离线单测全过。**A 类已做完**：五处基线（`266`）、历史日志防误判、HANDOVER §2 过期标题与 §7 第 8/18/20 条历史留痕标注、结果→决策矩阵。**B 类合并**：方案 1 = 一轮 `shutdown /s`（`263` 已证 Reboot 派发，代价 = Reboot 下文件 IO 未单独验证，按 R7 标注）；方案 2 = 两轮连做（多一次自动重启，coverage 完整）；两案最后都只双击一次判读入口，**中间不用回来找我**。**C 类不并入**：Q2 hybrid（改系统配置会污染判据）、v2 生产补丁（需红队 + 部署重启）、J6/J11/R25/R26/T4/J17、观察期 09:30 收尾。**本轮零重启、零内核 `.c/.h` 改动、零 `dist/`/三锚点/System32/`Features`/系统电源配置/git 改动、零部署。** | `267` §0–§7 |
| 88 | **两轮关机实验判读完成（`268`）：两种电源动作都派发、关机 `Zw*File` 可用** | 用户 08:30–08:34 连做两轮后主线程直接判读（无需用户双击/贴屏）。**`DiagShutdownSeq=2`**；`shutdown-sentinel.bin` 144 B / 6 条 24 B 记录，全 `Magic=0x52424433` / `irql=0`；按 UTC 秒分两组 `00:30:51Z`(3 条) 与 `00:33:33Z`(3 条)，每组 1 条 `isControl=1` + 2 条 `isControl=0`。**事件归因**：1074 `08:30:22`「关机类型: 关机」→ 109 `08:30:48 Power Action Shutdown` → 13 `00:30:51.626Z`；1074 `08:33:18`「关机类型: 重启」→ 109 `08:33:32 Power Action Reboot` → 13 `00:33:33.261Z`，与两组哨兵精确对齐。`LastBootUpTime=08:34:17`、驱动日志 `00:31:51.944Z`/`00:34:19.979Z` 两次 `DriverEntry ok` ⇒ 两次冷启；`HiberbootEnabled=0` ⇒ **Q2 未测成**。**结论**：ShutdownOff 与 Reboot 都派发；6 条同步记录证明关机瞬间 `Zw*File`（`FILE_WRITE_THROUGH`）可用 ⇒ 生产 `RbL2IdxSave` 可行性前提成立，落在 `267` §3 第一格。**B5**：`verdict()` 要求 `records==total`（6≠2）报 `rc=4`，属工具假设错误、非数据损坏；**原判据与退出码未改**，仅在 `shutdown_experiment_report.py` 加 `group_dispatches()`/`corrected_reading()` 只读解读层。**B6（对 v2 最关键）**：`rbdriver.c:1118` 把 shutdown 分派全局挂到所有设备对象 ⇒ 一次关机进分派 **3 次**（1 控制 + 2 卷过滤）⇒ v2 持久化须用 `dev==ControlDevice` 门去重，**天然绕开 `259` F2 静态闩 hiberfile 恒 1**。**B7**：组内 `total` 为 `1,1,1` / `2,1,1`，RMW 非原子或部分 `Rb2Query` 失败；机理未做运行时打点，按 R7 标未确证，不影响结论。工具另修事件查询 UTF-8 编码（中文 1074 消息曾乱码）与归因优先级（优先已分类事件），实跑 `coverage Reboot=YES / ShutdownOff=YES / Hybrid=no / Unattributed=no`；`py_compile -W error` 零警告。证据 `shutdown-verdict-20261116T004523Z.json/.txt`。**`259` F3/F4/F7/F10 未解；全绿 ≠ B2 已修**（`.idx` 仍 4 B、J6 未建立属预期）。本轮零重启/零内核改动/零部署/零系统配置改动。 | `268` §0–§8 |
| 89 | **异议与保留意见清单（`269`）+ 全量源码包** | 用户要求「写出异议 + 附全部源码含 UI」。**A 类（应降级）**：A1「P1 真机生效」是排除法强推断（只 grep 了 `.idx` 写者，未机器穷举 `ZwWriteFile`/`ZwSetInformationFile`）⇒ 应写「强推断」；A2 `volumes:0` 根因从未在旧件复现（旧件 11-13 15:30 已被替换）⇒ 应改「最可能解释」并附全 `UpperFilters` 写点清单；A3「L2 唯一价值=J6」过窄（同引导内命中从未测，R26 未执行、全项目零性能数字）；**A4（v2 阻断项）`RbRegSetClean(1)` 在 `rbdriver.c:213-218` 同时写 `LastCleanShutdown=1` 与 `BootFailCount=0`，开机 `:286` 读/`:295` 清零/`:303` `clean==1⇒fails=0`** ⇒ v2 激活后「驱动未 attach 的引导也能在关机时置 clean」→「失败→干净关机→失败」无限循环、`fails>=2` 永不成立 → **BootLoopGuard/SafeMode 结构性失效**；现在没暴露只因 clean 从未被置 1；A5 B5 双口径（`VERDICT (4)` + `CORRECTED READING`）只能过渡。**B 类（对红队结论）**：B1 更正 `259` F3 严重度为**条件性** —— `RbL2Periodic` 关闭在 `if(s_Reopen&&s_File)`（`rbL2.c:564`），`s_Reopen` 仅 `:630/:656` 置 1、`s_Halt=1` 在 `:629/:655/:883/:904`，单卷且打开路径未拒绝时不触发（`268` 转述失准，处置结论不变）；B2 `s_ShutdownDone` 应升级为通用规则「跨引导必须为 0 的 static 在 hiberboot 上不可信」，而非只删一个闩。**C 类（结构债）**：C1 五处基线靠人同步（`sync_anchors` 只改 3 处，第 4 处 `RB-postreboot-verify.ps1:28 $PIN`、第 5 处 `o9_fix_deploy_result.txt`）→ `255` 已假 FAIL 一次，C0 只检测不消除；C2 6 个新脚本（`deploy_apply.ps1`/`sign_driver.ps1`/`l2_p1_prepare.py`/`l2_p1_verify.py`/`shutdown_experiment_report.py`/`read_shutdown_sentinel.py`）**不在 `build/sources.manifest.json`**；C3 `HANDOVER` 408 行/163,577 B、`deliverables/*.md` 222 份、`MEMORY.md` 两次超注入上限；C4 B3/B4/B5 同源（缺 pre-condition 可达性推演）；C5 包内只有 `.cer`、无私钥 ⇒ 签名件不可复现。**D 类（自我异议）**：D1「本批后不再要求重启」与 v2 需 4 次电源动作冲突；D2 三次把「未确证」与「强推荐」写同段（`258` 教训）；**D3 新发现：`watch-20261115-094106.txt` 实为 `FAIL=3`（System32 `ae47113c…`=R2 例外件 / `Flags=4` / `attached=[] missing=[D]`），而我只验 `pin==live` 就反复写「09:30 巡检无风险」；11-10→11-15 六次运行 FAIL 均 ≥1（除 11-13 11:37 手工复跑）；本会话 `Get-ScheduledTask` 查 `*watch*`/`*o9*` 无匹配、今日无 `watch-20261116-*`，但看不到 SYSTEM 任务 ⇒ 按 R7 记「未见」不记「不存在」**。**源码包**：`deliverables\RAMBlockCache-V10.4.3-build19-src-2026-11-16.zip` = **6,121,373 B（5.84 MiB）/ 799 文件 + `SOURCE-MANIFEST.txt`（逐文件 BYTES/SHA256），zip sha256 `6f0019f6…`**；含 `src/` 全部（driver/core/ctl/common/setup/scripts/tools + **ui 三子项目**：WPF 84 `.cs`+10 `.xaml`、Web 24 `.tsx`+36 `.ts`、native `Cargo.toml`+2 `.rs`）；排除 `node_modules/obj/bin/target/dist/x64/tests-core-build/Assets-payload/.git/.workbuddy*/archive`。**本轮零内核 `.c/.h` 改动、零 `dist/`/三锚点/System32/`Features`/git 改动、零部署、零重启。** | `269` §A–§H |
| 60 | 验证器 T1-B 修复（14:3x） | 提权时两条签名行 `UNREADABLE`，但同通道读 `Features\Flags` 成功、非提权两引擎均 `STATUS=Valid` ⇒ 宿主引擎差异（**根因未证实，R7**）。改 `j6_reboot_hit.py`：同一 `-EncodedCommand` payload 在 5.1 失败后重试 pwsh 7（首个可读状态即用，显式非 `Valid` 仍 FAIL）、失败原因记入 `LAST_SIG_DETAIL` 并以 `[INFO] signature probe` 打印；**明确不引入 signtool 兜底**（第三方退出码可能把 ENV 变成静默 PASS，违反 T2）。回归 `tests/e2e/j6_verifier_prereq_regression.py` → **`PASS=86 FAIL=0`**；非提权复跑两条签名行 `status=Valid`、`stats` 走 ENV | `248` §4；回归实跑 |
| 61 | 新增只读探测入口 | `deliverables\RB-l2-control-open-probe.cmd`（自提权）+ `.ps1`：只发**一次** `rbfeatctl refresh`（重读 Flags + 幂等开容器，**不写配置**），打印 refresh 前后 `flags/state/L2Stores/L2Hits/L2Miss`、`.idx` 大小与 mtime、驱动日志 `l2:` 尾部。用于区分 B1（`state 0→1` ⇒ 控制面能开、数据路径不能）与 B2（`.idx` 不变 ⇒ 无索引可载）。非提权试跑 `exit 2` 且明确提示需提权 | `check_ps_syntax files=73 fail=0 cmd_files=40`；`248` §5 |
| 48 | 视觉冒烟 | 无头 Edge 1440×900 截 Status / Benefit：天空光场、26px 玻璃卡、20px 内槽、正文可读、无裁切；390px 存在 **既有** 横向溢出（`StatusPage.tsx:66 grid-cols-4` + `.rbc-nav-item{flex:0 0 auto}`，非本轮引入） | `C:\ProgramData\rb-deploy\edge-shot\*.png` |
| 29 | 恢复与守卫脚本 | `phase4-recover.ps1`（Status 实跑 PASS）、`phase4-run.ps1` 加 `Assert-TestImageLive()`；两脚本 `ParseFile` 0 错，live 判据单测确认抛 `TEST_IMAGE_NOT_LIVE=True` | 14:5x 实跑 + 语法解析 |
| 24 | Step 3 前置核验 | §3/§4 全部符号逐条对真实源码核验；发现 `s_IdxDirty` 已存在且已废弃、L2 周期实为 **60s**、`s_Idx` 为 `PVOID` 且无 `BlockAddr` 字段、已有 `rb_bspin`/`rb_percpu.h`、`RbL2FillSpan` 是同步循环 | `237-step1-...md` 附录 A（纯静态） |

---

## §4 本轮发现（位置 + 是否已修）

### 4.1 液态玻璃（Phase 1–3，已修/已登记）

| # | 位置 | 说明 | 状态 |
|---|---|---|---|
| D14 | `README.md:17` | 发布基线写 `66d37ada…`，实际部署件是 `7125d219…`，且无任何门禁比对两者 | **已修** + 新增 `check_readme_release_hashes()` |
| D15 | `src/scripts/check_docs_numbering.py:104` | 锚点缺 `SHA256: ` 前缀但保留合法 64-hex 时静默 PASS | **已修**：改 `re.fullmatch(r"SHA256:\s*([0-9a-fA-F]{64})")`，6 场景 + 端到端变异 `TEETH_VERDICT: PASS` |
| D16 | `liquid-glass.css` / `LiquidGlassFilter.tsx` | `rbc-liquid-gooey` 定义了但 CSS 无 `url()` 引用 | **已修**：`.rbc-liquid-pill::before` 真实引用，`App.tsx:170` 建立消费点 |
| D17 | 4 个新 Web 模块 | vitest 0 覆盖 | **已修**：4 个用例文件 → 45/45（本轮再 +5 → 50/50） |
| D18 | `build/sources.manifest.json` | `targets.ui` / `targets.web` 源码清单数组无门禁消费 | **本轮真闭环**：Gate16 §6b 内联校验（见 4.3 D27） |
| D19 | `1.md §5.1.3` 参考实现 | 只要求能提取 64-hex，不强制前缀 ⇒ 与 D15 同源 | 已按用户指令加严，**未改写 `1.md`** |
| D20 | 安装器 `MainWindow.xaml.cs` | 无 WebView2 宿主 | **按 R10 未新建**，仅接入 `AttachLiquidGlassWindow` |

### 4.2 Phase 4 内核补丁（本轮新增，全部未改代码）

| # | 位置 | 说明 | 状态 |
|---|---|---|---|
| **D21** | `1.md §5.3.1` | 补丁引用**虚构符号** `s_InFlight`（真实是 `s_Ops`，`rbL2.c:886`），且把 `:882` 写成 `InterlockedExchange` ⇒ **照抄必然编译失败** | 已按真实代码重写为测试构建草案，**未进生产源码** |
| **D22** | `rbL2.c:886-891` | 超时分支不还原 `haltPrev` ⇒ 一次超时把 `s_Halt` 永久留 1（J17 死闩） | ⛔ **红队 blocker / 复核 `UPHELD`，本轮不修**；需 §2 第 1 步长时验证 |
| **D23** | `rbctl.c:268-272` | 布尔被塞进 `RbLog()` 的 Status 形参（TRUE = `0xFFFFFFFF`） | 草案已备；复核判定「为纯日志字段单开 UAC + 重启 + pin 重置」风险收益不相称 |
| **D24** | `KNOWN_ISSUES.md:409`（J17）/ `175:173` | 项目自设前置：该修法「需独立 close 竞态长时验证」+ Verifier/Special Pool/定向 delay 注入 | **已按前置补验证包**（见 §3 第 10–12 行） |
| D25 | `rbL2.c:549` / `rbfeat.c:718` / `KNOWN_ISSUES.md:419`（J19） | J17 死闩存在**有条件自愈**（REFRESH → `:846` 解闩），属 fail-closed 降级态 | 已核实，构成「可暂不修」的依据之一 |

### 4.3 237 Step 1（本轮新增，均为工具 / 门禁 / 前端 / ctl 侧，零内核改动）

| # | 位置 | 说明 | 状态 |
|---|---|---|---|
| D26 | `2.md` §2.1 | 哨兵示意代码引用 5 个不存在的变量、把读对象写成文件偏移（真实是卷 LBA）、且要求重采样 `pre`（会破坏回归网 `sample_stats` 恰好 2 次契约） | **已按真实卷 LBA + 首次采样前重写**（`j6_reboot_hit.py:579/:592/:863-871`），回归网同步加 mock 与 23 项新断言 |
| D27 | `2.md` §2.3 | 给的 `verify_auxiliary_target_sources()` 是孤立函数，而 Gate16 是顶层脚本，照抄即死代码 | **已内联进 `fails`**（`check_build_manifest.py:343-378`），两场景变异证明有牙 |
| D28 | `2.md` §2.2 | 拟新建 `ctl_sigverify.c`，但 `ctl_signature.c:41` 已有 `cli_signature()`；后者**写注册表**，不能用于只读取证；手册无 CLI 接线 | **已合入现有 TU 加只读 `cli_sigverify()`**（`ctl_signature.c:209`）并注册 `sigverify`（`ramboostctl.c:732`），实跑 4 种输入验证 |
| D29 | `2.md` §2.4 | 只给 hook、无消费点 | **已接 2 处真实轮询**（`App.tsx:53-60`、`trace-store.ts:162-178`）+ 5 例单测 + manifest 登记 |
| D30 | `2.md` §4.3 | `(GROUP_AFFINITY){...}` 复合字面量 MSVC 不支持；`KeSetBasePriorityThread` 第二参是绝对优先级，传 `IO_DISK_INCREMENT` 增量语义错 | **未改代码**，作为 Step 3 冻结的附加依据（静态判读，未编译验证） |
| D31 | `2.md` §6 | 称同步 `HANDOVER-CURRENT.md:172`，该文件实际 163 行，编号声明在 §7 第 10 条 | 按实际位置同步，未照抄行号 |
| D32 | `deliverables/RB-t4-signature-verify.cmd` | 上一轮按 R10 留的尾巴：原生验签只有能力、没有取证接线 | **已接线**：二进制补丁保持 CRLF/ASCII/无 BOM，新增 `:native` 子程序写 `t4-native-verify.log` |
| D34 | `src/scripts/deploy_w15.ps1:35-44` | `[2/5]`/`[3/5]`/`[4/5]` 在 `:47 if($testMode)` 之前无条件执行 ⇒ `-TestMode` 仍覆盖 `dist/` 并同步三锚点；HANDOVER 与设计文档却同时「建议用它」且「严禁覆盖 dist」，自相矛盾 | **未改脚本**（共享部署入口，R10）；已在 HANDOVER §2、设计文档 §9.1 标为禁用并给出替代路径 |
| D35 | 上一条 runbook 命令 | 给出 `mkdir`/`copy /Y`/`cd /d` 等 cmd.exe 语法，与项目「一律 PowerShell 7」冲突，用户在 PS 7.7.0 执行报错 | **已修**：stage 用 PS7 原生命令补齐，新增 `phase4-run.ps1` 覆盖后续四步；设计文档 §9.2 记录 |
| D36 | `phase4-run.ps1` 原 `Deploy` 分支 | 打印的 `DEPLOYED_SYS_SHA256` 实为 stage 文件哈希，制造「已部署」假象，使用户继续跑了 30 分钟无效探针 | **已修**：分列 `STAGE_SIGNED_SHA256`/`LIVE_SYS_SHA256`，新增 live 映像前置门拒绝 Probe；设计文档 §10.5 |
| D37 | `ramboostsetup.exe /TestMode` | 在 BOOT_START 生产驱动驻留时只排队重启替换，却输出 `DONE (TestMode). NO REBOOT NEEDED`，与「测试件已生效」的直觉相反 | 未改安装器（R10）；已由 `Assert-TestImageLive` 与 §10 文档封堵误读 |
| D38 | `phase4-run.ps1` 的 `Deploy` 入口 | 允许在有生产 BOOT_START 驱动驻留的主机上走 `/TestMode`，是本轮两次误判（30 分钟空跑 + 重启替换挂起）的共同入口 | **已修**：新增 `-IsolatedHost` 显式开关，未带即 fail-closed；设计文档 §11.2 |
| D39 | `phase4-run.ps1` → `phase4-pathB.ps1` 的 `Restore` | 原拟复用 `phase4-recover.ps1`，但后者断言 live 必须是生产件，而 B 的 Restore 时 live 恰是测试件 ⇒ 必然抛错 | **已修**：内联 `Clear-RbcPending()` 只清 RBC 条目并保留其它程序条目；设计文档 §12.3 |
| D33 | `2.md` §3/§4 | 内核与 CPU 调度草案未经真实源码核验 | **已做冻结期前置核验**（附录 A），结论「不可照抄」；未改内核 |

### 4.4 239/240 双文档（本轮新增，均为文档断言与真实源码不符）

| # | 位置 | 说明 | 状态 |
|---|---|---|---|
| D40 | `240` 模块 2/3 | 虚构 `POST /rb/config` `/rb/features`；真实路由仅 `/rb/rpc`、`/rb/bootcfg`、`/rb/rbfeat` | **已按真实路由重写** |
| D41 | `constants.ts:39-53` | 文档称「严禁 method=2」「method 8 = 恢复 bootcfg」；真实 `SET_CONFIG=2`、`ATTACH_VOLUME=8`、`GET_VOLUMES=7` | 已纠正 |
| D42 | `index.ts:306-325` | `POST /rb/bootcfg` 只收 `AutoAttach`/`ResumeOnBoot`，文档传的 `ResumeLetters` 被忽略 | 改为逐卷 `attachVolume()` |
| D43 | `240` 模块 1 | 断言 TS `protocol/*.ts` 存在 `RB2F_*` 常量，实际一个都没有 ⇒ 照抄必 `EMPTY_MATCH_SET` | **重写为真实契约** |
| D44 | `ramboostctl.c:158-243` | 文档 `set BlockSize 65536` 语法不存在；真实为 `key=value`（`block`/`tinylfu`/`parallel`） | 已修正 |
| D45 | `239` §3.4 | 示例追加 18 个 `--rbc-lg-*` 会撞契约测试 `size===18`；filter ID 与 hook 变量名均为虚构 | 改用 `--rbc-glass-*` + 第三个独立 filter + 真实指针变量 |
| D46 | `239` §4.2 / `240` 4B | 自称「纯 ASCII」却内嵌中文路径；且假设 `dist/` 有 `rbfeatctl.exe`（真实在 `src/ctl/`） | 用 `$PSScriptRoot` / `targets.ctl.outDir` 修正 |
| D47 | `240` 模块 5 | ARCH-05 声称双端重复轮询；实测 `MainViewModel` 全仓无实例化点 | 类型落盘并编译验证，**按 R10 未接线** |
| D48 | `239` §4.3 / `240` ARCH-06 | 页面路径写错；0 卷时要求「展示本机盘符」无真实来源 | 改为真实 `getVolumes()` + 有卷未加速时一键挂载 |
---

## §5 红线与禁止项

- **R1** 不提交 git，直到用户明确说提交。当前 `ahead 3` + 大量未暂存改动，均**未提交**。
- **R2** 绝不部署未签名/未锚定的 `.sys`；**R3** 默认 `Features\Flags=0` 直写；**R4** WBCOAL 不得启用；**R5** L2 与 WBCOAL 不可同为 1；**R6** BlockSize 白名单禁 131072；**R7** 没有触发证据不算验证；**R8** 一次部署只弹一次 UAC、部署后只重启一次；**R9** 杀软在场时不开回写；**R10** 改共享代码前先看调用方、不扩大范围。
- **禁止**把 `INCONCLUSIVE`（冷启动 / core 内联 / `l2state=0` / PREREQ）写成驱动缺陷；**禁止**为拿 PASS 放宽任何判据；**禁止**把 `FIXTURE-PASS` 或回归网绿灯单独当缓存 PASS。
- **禁止**在取证完成前重复「prepare → 重启 → verify」轮询；**禁止**未拍板就发 REFRESH 拿 PASS。
- **Phase 4 冻结边界**（在 §2 第 1 步判据满足前）：不改 `src/driver/**/*.c|*.h`、不重编、不重签、不覆盖 `dist/`、不动三锚点（`deploy.ps1` / `verify_deploy_signature.ps1` / `dist/RAMBlockCache.sys.sha256`）、不重置观察期 pin、不重启。
- **三锚点内容与语义**：锚点 = **已签名部署件的哈希**；「绿而无效」窗口（改了源码没重签）禁部署。
- 测试构建 `6bf48659…` **不是部署候选**，只允许走 `deploy_w15.ps1 -TestMode`（DEMAND_START，零重启）；**严禁**把它当生产件。
- `reg.exe` 在本次会话被安全策略列入黑名单：**已放弃，未重试、未绕行**；只读注册表走 `Get-ItemProperty -ErrorAction Stop`。
- 提权一律走「用户双击自提权 `.cmd`」（沙箱禁 `Start-Process` 提权、`Add-Type`、进程枚举；看不见 SYSTEM 计划任务、`schtasks.exe` 禁用）。
- **本轮新增边界**：`src/ctl/*.exe` 已重编但 `dist/RAMBlockCache-Setup.exe` 未重打包（手册明确不动 dist）。三锚点语义是 `.sys` 哈希，ctl exe 不在锚点内；这不构成「绿而无效」窗口。

---

## §6 环境与工具链

- 仓库根 `C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包`；**唯一构建入口** `build\build.ps1 -Target core|driver|ctl|ui|web|gates|setup|all`（清单 `build/sources.manifest.json`）。`build_all.bat` / `_build_all.ps1` / `src/driver/_build_manual.ps1` 均已归档 —— 旧教程路径是**失效指令**（`$LASTEXITCODE` 继承会造成假成功）。
- 一律用 `C:\Program Files\PowerShell\7\pwsh.exe`。**Bash 里调用 PowerShell 会被安全策略拦，必须用 PowerShell 工具**。Python 子进程调 `powershell.exe -EncodedCommand` 可用；PowerShell 工具直接传 `-EncodedCommand` 会被工具层拦。
- 编码纪律：`.ps1` = UTF-8 **BOM + CRLF + 纯 ASCII**；`.cmd` = **纯 ASCII + CRLF**；`.ts/.tsx/.css` = UTF-8 **无 BOM**；`build/build.ps1` 刻意纯 ASCII；`C:\Users\Public\o9\o9_watch.ps1` **例外**（纯 ASCII + LF + 无 BOM，**勿改**）。
- 门禁清单唯一源 = `build.ps1` 的 `Invoke-Gates`（含 Gate21 `audit_sweep --fail-on-high`、Gate22 `check_docs_numbering`）。写 `check_*.py` 铁律：**空匹配集不得判 PASS**。
- 签名须在 ASCII stage `C:\ProgramData\rb-deploy` 再拷回；`signtool.exe` = `C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe`；证书 SHA1 `DF1A0ADA…`（`certs/` 内 `.cer`）。
- 驱动构建需手工设 MSVC 环境（cl 19.44，`INCLUDE`/`LIB` 必含 `ucrt\x64`）；`.NET SDK` 仅 `C:\Users\陈\.dotnet\dotnet.exe`；Node 27 alpha 在 `D:\node-v27…`（本机默认 `node v22.22.2 / npm 10.9.7`，`npx tsc --noEmit` 与 `npm test` 实测可用）。
- 关键路径：`C:\ProgramData\rb-deploy\`（L2 日志/CSV/manifest/**phase4-test**）、`C:\Users\Public\o9\watch\`（观察期巡检）、`C:\ProgramData\RAMBlockCache\logs\driver-2026*.log`（驱动日志）、`C:\RAMBoostL2c.bin/.idx`（容器/索引）、`D:\rbc-l2-load.bin`（负载）。
- **坑**：`[IO.File]::ReadAllBytes` 读被驱动打开的文件必炸（默认 `FileShare.Read`）⇒ 用 `FileShare.ReadWrite`，或用 `src/scripts/copy_rb_file_readwrite_share.ps1`；中文路径传给 `powershell.exe -Command` 会乱码 ⇒ 用 `-EncodedCommand` 或临时文件；`verifier /reset` 退出码 0/2 ≠ 内核已停验证；`-DryRun` 不是真 dry-run；`build.ps1` 自清 obj 时中文路径下 genie-trash fail-closed ⇒ 先 `rm -f` 清中间产物；**`rm -f` 删系统临时文件会被沙箱 `SAFE_DELETE_INVALID_PATH` 拦**（残留文件在系统 `%TEMP%`，不进仓库）。

---

## §7 未闭环项

> **⚠ 本表含大量历史留痕（11-13 / 11-14 阶段）。当前权威状态一律以文首、§0、§2 为准；凡是写着旧哈希、旧窗口、「待用户双击」而现场已闭合的条目，均属历史记录，不得照其执行。**

1. **J6 跨引导 L2 命中：四轮全部未测到数据面**。真实 `IdxLoad` 还原、H5 定稿、跨引导 `L2Hits` 增量全未验证。四轮读数：`226`（`L2state=0`，探针零调用）、`229`（`PREREQ-NOT-MET`，零卷 IO）、`232`（`ENV-BLOCKED`，prepare 未重跑）、`233`（`PREREQ-NOT-MET`，`L2state=0`、`coreMiss=1`）。**禁止宣称 PASS。**
2. **J6 阻断点 A（工具侧）**：**修法本轮已落地、真机未验**。`j6_reboot_hit.py:592` 的哨兵预热卷读已接线（详见 §2 第 2 步），回归网 `PASS=86 FAIL=0` 只证明接线正确，不证明真机触发懒开（R7）。残余风险：`rbfeat.c:823` 的 RB2F_L2 门若未过，哨兵读无效。
3. **J6 阻断点 B（驱动侧）**：`.idx` 恒 4 字节 `00 00 00 00`（`RbL2IdxUnseal` 写 Magic=0 的**预期**态，但 mtime 停在 prepare 时刻 ⇒ H5 `IdxSave` 从未定稿）⇒ 即使打开也必然 COLD-START。**只修 A 最多得 COLD-START**；要 PASS 必须修 B（需独立红队 + 重编/重签/三锚点/部署）。
4. **J17 死闩（D22）未修**：`rbL2.c:886-891` 超时不还原 `haltPrev`。红队 blocker + 复核 `UPHELD`，依据是 `KNOWN_ISSUES.md:409` / `175:173` 的前置条件未满足。**验证包已备，真机长时验证待用户执行**；在此之前不得改 `.c/.h`。
5. **T4 仍未证实，取证链路已完整接线**：提权进程内两项 Authenticode 仍 `UNREADABLE` 的根因未证实。本轮已落地只读 `ramboostctl.exe sigverify <path>`（4 种输入实跑验证）**并**把它接进 `RB-t4-signature-verify.cmd` 的 `:native` 子程序（结果写 `t4-native-verify.log`）。子程序结构经静态断言、等价命令经实跑，**但提权进程内端到端未执行**（沙箱禁 cmd.exe）。用户双击后需一并回传 `t4-verify-*.log` 与 `t4-native-verify.log` 才可判闭环（R7）。
6. **J11** 跨引导陈旧索引、**严格逐字节一致性**（J3 只是 checksum marker）、**哈希冲突路径**、**任何性能数字**（Verifier 开着）均未验证。手册 §2.4 / §4.4 的「0.0% CPU/GPU」「93.7% 上下文切换下降」无测量证据，本轮未宣称。
7. **30×30 矩阵**剩 R25 缓存一致性（需专门条件）、R26 性能（需停 Verifier）——未执行，不得写成已扫。
8. **[历史留痕 / 已过期]** 观察期巡检仍 ACTIVE（每天 09:30，`validUntil=2026-11-16`）；**当前 pin 已是 `85d5231e…`（`266` 追加并回读 `pin==live`），`7125d219…` 仅为 11-13 初值**；配置未改。回写本身从未开启，R4/R9 仍生效。
9. **`prepare.cmd:62` 的 `for /f` 批次行**只做过静态验证，未端到端执行。
10. **编号**：`237` 已用（两份同号不同 slug）；**`238` 已用三份同号不同 slug**（`238-project-handover-2026-11-14.md` 主报告 / `238-source-inventory-2026-11-14.md` 全量源码清单 / `238-RAMBlockCache-source-bundle.zip` 物理源码包）；**`276` 已用**（`276-a4d-deploy-v1-2026-11-17.md`：A4-d 签名 `2c1096d8` / 200,416 B + 部署 + V1 `PASS=9 FAIL=0` + SUP-01 `NO_EVIDENCE` 成因分解 + 第五处基线追加）；**`277` 已用**（`277-source-dilemma-fullcode-2026-11-17.md`：全量源码 **448 文件 / 4.90 MiB** + 功能说明 + 困境 D-01..D-08 + 异议 A/B/C/D/E/F 现状 + 待解决项 P0/P1/P2 总表 + 排除项与复现命令；源码为脚本机械嵌入，逐文件带 SHA-256）；**`278` 已用**（`278-anti-fabrication-guide-2026-11-17.md`：防止虚构指南 v1 —— 九形态分类 F-01..F-09 / 五态强制口径 / E0–E4 证据等级 / 句法 8 条 / 门禁七条 / 观测陷阱速查 / 交付前 12 问 / 红队协议 / N-01..N-10 违规登记）；**`279` 已用**（`279-atlas-guide-dilemma-source-2026-11-18.md`：**= `277` + `278` 机械合并总册**，5,162,908 B / 109,406 行 / 4.92 MiB；卷一 = 判据规范「§0–§12」、卷二 = 现状困境「0–6」、卷三 = 全量源码「7–9」448 节；两卷保留原编号以免破坏正文自指；零改写零删节，`277`/`278` 原样保留）；**`280` 已用**（`280-v105-review-2026-11-18.md`：外部 `ramblockcache_v10_5.md` 虚构核查 = 🔴 阻断 7 / 🟠 事实错误 7 / 🟡 数值与绝对化 6 / ✅ 说对 6；最关键三条 = `RbFeatStopTick` 双定义必链接失败、`clean\|\|withheld ⇒ fails=0` 重犯 A4、控制接口 `0x8890/0x801-0x804` 与真实 `FILE_DEVICE_UNKNOWN/0x901-0x905` 不兼容）；**`281` 已用**（`281-v105-landing-verdict-2026-11-18.md`：`ramblockcache_v10_5-1.md` 落地可行性判定 —— 6 个代码块中 **5 个无法编译**（25 个符号不存在：13 个 `g_Rb` 字段、3 个 `RB_DEV_EXT` 字段、4 个刷脏池成员、2 个函数、2 个槽类型、1 个改名）、**1 个语义冲突**（重定义 `rbmsg.c:59-70` 已固化的 `0x01`–`0x07` 为什么码，同值不同义）；另抓两处回归 = 哨兵 `<4sIIQI` vs 真实 `<6I`、`sync_anchors` 全局正则替换 + 无 BOM 写入；**首项增量已落** = `RbStopFlushers` 两阶段并行 join（真实符号 `g_Rb.Flushers[32]`/`Alive`/`Wake`/`Thread`，共享 30s 不削减单线程预算），`-Target driver` BUILD OK / 198,656 B / `496469ed…`，**未签名未部署**；含真实符号映射表与 5 项落地前置条件）；**`282` 已用**（`282-v105-ctl-plane-0906-0907-2026-11-18.md`：V10.5 **排序 1 落地** —— `0x906` 只读关机诊断 / `0x907` 健康提交三处闭合（`rb_common2.h` 16,792 B / `rbctl.c` 72,122 B / `rbfeatctl.c` 32,192 B），`RB2_SHUTDOWN_DIAG_OUT` 24 B 含编译期断言；新增 **Gate25 `check_ctl_codes.py`**（声明→分派→消费→布局→清零写点→码表镜像，七条判据 **16 变异全 KILL**，其中 M6 首轮 survived 暴露真漏洞后补 `forward_chain_vals`），门禁 **26 → 27 条 ALL PASS**；`-Target driver` BUILD OK / **199,680 B / `60ea2c5e…` 未签名**（两次构建同哈希，`/Brepro` 可重现），`rbfeatctl.exe` 160,256 B（无 `/Brepro`，哈希每次不同、**不可作锚点**）；`dist` 与 `System32` 仍 `2c1096d8…`/200,416 B 未动，**零签名零部署零重启零 git 写**；排序 2–5 未落地的阻断原因已逐条写明（§3.2 缺 `BootEpochPrev` 锚、§3.3 需电源循环、§3.4 需索引版本化迁移））；**`283` 已用**（`283-v105-redteam-fixes-2026-11-18.md`：`0x906`/`0x907` 三路独立红队（`redteam-irp` REJECT / `redteam-state` REJECT / `redteam-gates` PASS-WITH-FIXES）与四条阻断项修复 —— ① `0x906` 改读 `ShutdownPersistWhyPrev`/`PersistSkipReasonPrev`（原读 live 键，而 `rbdriver.c:364/:369` 每次 DriverEntry 无条件复位成 `0xFF` ⇒ 恒 NONE）；② `0x907` 顺序改为「留证→回读确认→清注册表→回读→才提交内存」，补 `RbSelfDisableClear()`、单飞闩 `s_HealthCommitLatch`、清零后复核 panic 并写 `HealthCommitContended`；③ `BootEpochLo32` 更名 `EngineEpochLo32` 并明示「不跨引导」（`g_RbBootEpoch` 是镜像内 `.data`，每引导恒 1）；④ Gate25 硬化至 845 行 / 37,279 B（P3 调用计数、P4 剥注释+实参位、P5 断言字面 `? 1 : -1`、P6 文件+宿主函数+语法类、P7 名字→值 dict、转发链锚点缺失即 fail），6+2 变异全 KILL；驱动 **200,704 B / `48e621b1…` 未签名**，27 条门禁 ALL GATES PASS，**零签名零部署零重启零 git 写**）；**`284` 已用**（`284-source-dilemma-ui-liquidglass-2026-11-18.md`：问题清单 D-01..D-10 + 全量源码 **453 文件 / 4,976,510 B 原始字节**（UTF-8 归一 4,948,582 B）+ 两条 UI 需求 —— **U1 液态玻璃可见化**：五条根因（`liquid-glass.css:345` 的 `backdrop-filter` 覆盖了 `:57-61` 的 `url(#rbc-liquid-refract)`、默认浅色白卡背后本就是 48px 模糊雾、`rbc-glass-deep` 仅存在于契约测试即死代码、指针光斑无速度/尾迹/形变、`feTurbulence` `seed=7` 静态），验收 V1–V5 含「必须先实测 Chromium 是否支持 `backdrop-filter: url()`」这一前置阻塞；**U2 指针水波液感**：Canvas 2D 160×90 波场 + `mix-blend-mode: screen` + 反射边界 + 1.2s 空闲停 RAF + reduced-motion 全禁用，验收 W1–W6；机械嵌入零改写，无 BOM + 全 LF）；**`285` 已用**（`285-284-handbook-audit-and-u2-landing-2026-11-18.md`：桌面《284 号手册》逐条核实 **20 条判定（🔴12/🟠2/🟡3/✅3）** —— 统一 ABI/IOCTL 重排/RbRegSetClean 双参/SCM 服务/自造 EXT 结构等 12 条硬错误（照抄 = IOCTL 数值全变 + 复活 A4 + 4 个不存在符号不可编译 + 踩红契约 3 条），**不落**；**像素实测证伪 R1 归因**：headless Edge 157 实测 `backdrop-filter: url(#f)` 单独 sd=127.5（零效果死层）、`blur+url` sd=0.83（模糊保留）⇒ `:345-346` 不是凶手、契约测试在钉死层；**U2 浅水波已落地** = `liquidWaveCore.ts`+hook+2 测试文件+App 一行接线（DAMPING 按实测 0.95=43 帧≈717ms，手册 0.985 实测 2.67s 不达标；色散着色改对称式），**vitest 12 文件/82 测试全过 + tsc rc=0 + vite build 成功 + headless Edge E2E**（懒挂载生效、扫掠后 lit=9368/14400、cyan/magenta=942/983 双向分离、空闲 1.7s `opacity=0/lit=0` 零残留、零 pageerror）；留拍板 = P0 光学层死层处置、P1 D-04/D-05 内核项并入下次部署批次）。**下一个可用编号 = 307**（Gate22 `src/scripts/check_docs_numbering.py` 机器校验，`AGENTS.md:32` / `:131` 与本条三处声明必须同步。**2026-11-24 已同步至 306**：`306-handover-2026-11-24.md`（batch-2 全量推送时点的快照交接册 —— 已部署镜像证据链 / 22 条观测矩阵逐项归因 / 五条被推翻的旧说法 / 红线与不可宣称清单 / 接手第一小时）。**2026-11-21 已同步至 305**：`301-kernel-batch2-fix-design-2026-11-21.md`（内核批次 2 修复设计）与 `305-batch2-observation-matrix-2026-11-21.md`（批次 2 观测矩阵）均已落盘）。**`300` 已用**（`300-bench-hitrate-and-miss-coalescing-2026-11-20.md`：bench `secondHitRate=0.8445` 与 `secondMbps=429.0` 的口径矛盾定案 —— **两者都真，口径不同**：命中率是 `RbBenchByteHitRate`（`bench_policy.c:21-25`）纯除法，分子 `ReadHitBytes`／分母 `ReadBytes` 皆取 `RB_STATS` 字节增量（`ctl_bench.c:420-424`），分母只含「进了 `rb_read` 的字节」（`cache_read.c:24-26/:81-83`、`:157-161`），被 `rbio.c:423-469` 闸门旁路的分页/巨块/方向关流量**既不进分子也不进分母**。`mbpsInstant` 是**累计平均**（`ctl_bench.c:104` `done/secs`）非瞬时值 ⇒ 前 26% 的 1978 MB/s 只说明开头是连续全命中。**新缺陷 D-01（独立于 0x7F）**：bench 每 IRP 8 MB（`ctl_bench.c:53`）> 内联快路径门 1 MB（`rbio.c:523`）⇒ 恒走 worker 并被切成 **64 个 128 KiB 切片串行**（`read_plan.h:16-29` 编译期断言钉死 131072）；`rbio_worker.c:480-486` 对 `miss[]` **逐区间**调 `RbReadMissRange`，而 `:253` 的 >1 MB 直读快路径对 4 KiB 区间**恒不可达**，只能落 `:266-313` 的 32 MB 分片路径按 `mr->len`=4 KiB 单独同步读 ⇒ 5 个不连续 4 KiB miss = **5 次 4 KiB I/O**，不合并。**数值反算（推断级）**：hit 17,487 MB／miss 3,220 MB；miss 侧 ≈ 46.14 s / 824,320 次 ≈ **56 µs 每次 ≈ 73 MB/s**，与「总时间反算」和「单次 I/O 带宽」两路互相吻合 ⇒ 带宽被固定延迟主导。**表述边界**：可称「Verifier 全开 `0x001209bb` 下 43.4 GB 双向读穿过滤器未复现 0x7F」＋「字节命中率 84.45%」，**不得**称 0x7F 已修（缺 ≥900 MB 删除＋同量级复制 ×2 轮写负载）、不得称性能达标、不得把 84% 当产品价值证据、不得把 D-01 当 429 MB/s 的直接观测结论。修法仅列 A（间隙阈值合并，低风险）/ B（整片直读，污染命中率口径，不建议）/ C（IRP 级聚合，触碰 `read_plan.h` 不变量，须过红队），**未落地未选型**。另列 bench 判据补强：`ReadReq/ReadHit` 已在 `rbctl.c:119-120` 但 `cli_bench` 未读 ⇒ 加 `dMissReq/dReadReq` 可自证碎片化，**零驱动改动**。**本轮纯分析：零 `.c/.h`、零重编零签名零部署零重启、零 `dist/`/三锚点/`System32`/`Features`/git 写**。**同日订正 4 处**（架构师裁决 `deliverables/design/D-01-miss-coalescing-verdict-2026-11-20.md` 指出、team-lead 独立复核后落笔）：① §4.3 原写「无直接计数器」**错** —— `RB_STATS2.Misses` 就是 miss I/O 片数计数器（`rbfeat.c:919` 的 `Rb2Count(1,1)` 在 `g_Rb2Flags` 门**之前**，Flags=0 也计 → `Rb2StatsFill` `:80` `o->Misses=Rb2CntSum(1)` → `0x901` → `rbfeatctl.c:576-579` 打印 `miss=%I64u`；全仓 `RbFeatOnMiss` 仅 `rbio_worker.c:256`/`:289` 两个调用点）⇒ `dMisses` **零改动**即可把 82 万次从推断升硬证据，**不必动 `RB_STATS` 布局**（原 §8.2 的「协议面改动」结论作废）；② §7 原「建议先 A」**被推翻** —— 原估算隐含「顺续读更快」未核算，用同一 `firstMbps=145.8 MB/s` 反解盈亏平衡需 **580 MB/s**，差 4 倍，阈值↓越接近现状、阈值=0 恰是现状 ⇒ 本机「碎片 4KiB 读」已近最优；A 另有一条原漏列的隐性成本 = `RbStageGet` 懒涨不缩（`rbio_worker.c:113-119`）致 32 worker × 128 KiB = **4 MB 非分页池永久占用**；③ B **双重否决**（`T_B=930µs` vs 现状 `293µs` 慢 3.2×；且同时污染 `RB_STATS2.BytesMiss` 与 `RB_STATS.ReadHitBytes` 两处口径）、C 否决（≤32MB 聚合放大更糟；跨切片零放大版要求 miss 成簇，本 bench 顺序读+84% 命中下 miss 由首遍淘汰决定、不成簇，否则 `mcnt` 会是 1–2 而非 5）；④ **正解 = 候选 D（同一切片内 miss 并行发起，QD 提升）**：读放大 **1.00×**、口径完全不动，只改 `rbio_worker.c:480-486` 一处循环 + 2 个 static，**不改 `RbReadMissRange`**（回滚 = 删新函数+恢复循环），必须保留 `RbFeatOnMiss` 逐区间调用（`rbfeat.c:921` L2 自门 `Len<=1MB`，合并成一次大调用会变 L2 语义）；收益天花板 = miss 侧 48.5→22.2 s 即 **2.18×**，实际落 **1.63×（保守）~ 4.09×（若随机 4KiB 带宽可叠加）必须由 QD 曲线实测定档，不得先宣称 4×**。**落地顺序改为 P0（零改动量化 `dMisses`）/ P1（盘 QD 曲线）先行，P0 若实测 ≈165,661（≈1/切片）则 D-01 的「碎片化」前提本身要推翻、D 也不用做。****`299` 已用**（`299-7f-fix-byte-verification-and-gate-g1-2026-11-20.md`：0x7F 修复件字节级验证 + Gate8 G1 收口 + 送签判定 —— 线上 `dist` 仍 `2dce9d72`/202,976 B 崩溃件（01:42、01:47 两次崩溃 = **修复未部署**，非修复无效）；新编 `Release` `25268e3d`/202,240 B/23:47 已含修复；**字节指纹双向对照** `sub rsp,0x590`(1424B) dist×1 → Release×0，同时 `mov eax,0x18a0`(RbStartIoWorkers 6328B) 两边均×1 ⇒ `__declspec(noinline)` 精准、非无差别缩帧；`frame.log` 入口帧 1480→**120 B**、无帧落 [1400,1600]、667/667 自洽；门禁 30 步 ALL PASS；**G1 已修**（`check_stats_contract.py` 8d 循环变量 `m_dio` 在空匹配集时未绑定 ⇒ `NameError`，删 2 行后干净 FAIL；变异实证：rc 前后同为非 0，**只有诊断文案可区分**）；**不关 Driver Verifier**（slack 修复后 +1,128 B，无需靠关它买余量；关掉后不崩在两种情形下读数相同不可归因）；三处哈希曾分别报 `feca9a7a`/`115f55f0`/实为 `25268e3d` ⇒ **送签哈希必须执行方当场重算**；本轮零签名零部署零重启零注册表写）。**`288` 已用**（`288-u3-layered-glass-wave-landing-2026-11-19.md`：U3 分层液态玻璃 + 跨层波耦合落地 —— 5 新增 / 7 修改，全在 `src/ui/web`；**16 文件 / 113 用例**全过、`tsc` rc=0、`vite build` 成功（CSS 49.64 kB）、**26 条门禁 ALL GATES PASS**；手册 4 处不落地（`[data-theme="dark"]` 死令牌 / 严禁 `url(` 与既有契约冲突 / `-SkipDriver` 参数不存在 / 裸挂 `window` message 开闸）；**修掉两个既有缺陷** = ① U2 死层（`--rbc-impact-glow` 等四变量只写不读）② vitest forks 池拆解超时（**既有** `liquidWaveCore.test.ts` 单文件 2/10 挂在无任何本轮改动时同样复现，threads 池 10/10 稳，已在 `vite.config.ts` 钉 `pool:'threads'`）；**零内核改动、零签名、零部署、零重启、零 git 写**，`dist` 仍 `2c1096d8`/200,416 B）。`235` 亦为同号双 slug；`244`（部署门禁 G1）/ `245`（重启后闭环验收）/ `246`（J6 前置核查与手册）/ `247`（J6 manifest 写入器 G2）/ `248`（J6 第二轮判读：两个阻断点）/ `249`（控制面开路确认 B1 + B2 重新定性 + store 协议）/ `250`（J6 判决：B2-a 成立 + `rbmsg.c:232` 机理收敛 + B3 判据缺陷，结论 = 跨引导命中结构性不可能）/ `251`（L2 根除补丁：P1 B1 两处 + 打开后复检、P2 `RbDispatchPower` 打点、P3 判据三态，含红队 8 点与回滚预案；**A 批次已落地** = `-Target driver` BUILD OK / core `RUN_FAIL=0` / gates ALL GATES PASS / W4 clean / teeth PASS，未签名未部署）/ `252`（一键提权签名入口：`src/scripts/sign_driver.ps1` + `deliverables/RB-sign-driver.cmd`，自提权 → signtool 签 → `dist\`+sidecar → 三锚点回读四等断言，失败自动回滚 dist 与锚点；`-Check` 预检实跑 EXIT=0；**仅就位，未执行签名、未部署**）/ `253`（签名实跑完成 `7d6222f3…`/192,736 B/Valid/三锚点同步 + 部署入口 `src/scripts/deploy_apply.ps1` + `deliverables/RB-deploy-driver.cmd`：前置闸四源同哈希 + 部署子进程 + 转录日志 + 后置快照；`-Check` GATE PASS，**未部署**）/ `254`（补丁构建已部署进 System32：`7d6222f3…` 替换 `7125d219…`、`DeploySeq 53→55`（用户连点两次，第一次才是替换）、`UpperFilters` 保留、`Flags=0`、**未重启故运行中映像仍是旧件**；含宽限语义与观察期 pin 假 FAIL 隐患）/ `255`（V1 重启验收判读：两条 FAIL = 验收器 pin 过期 T3，修 pin + 新增 C0 三锚点自检、复跑 8 项 PASS；观察期基线重锚；纠正「pwr: 零行」与「enable 自带 REFRESH」两个判读陷阱，给出 V2/V3 合并协议）/ `256`（V2/V3 一键入口落地：`l2_p1_prepare.py` + `l2_p1_verify.py` + 两个自提权 `.cmd`；prepare --check EXIT=0、verify --check fail-closed EXIT=2、判决三分支离线单测 rc=0/1/5 全过；**完整链路未实跑，R7 不宣称真机可用**）/ `257`（V2/V3 真机判决：P1 生效但判据 B4 误判 INCONCLUSIVE、P2 根因升级为 `IRP_MJ_POWER` 未派发、B2-a 确认、J6 未建立；含 `IoRegisterShutdownNotification` 根除提案与 rollback 回执）/ `258`（B2 根除补丁草案：WDK 权威约束 + 方案 A 注册控制设备的 5 处可 apply diff + 备选 B + 红队 11 条 + 五级回滚 + 门禁/第四第五处基线清单 + 「32 B 定稿 ≠ J6 命中」边界；**源码零改动**）/ `259`（三路独立红队评审：一致 REJECT `258` 现文，机制保留；三路共证 hiberfile 闩恒 1 + power 抢闩，独家发现 `Rb2Tick` 吞定稿、`PoStartNextPowerIrp` 误删、V3 结构性假阴性、`RbRegSetClean` 抹计数；含 v2 十条最小必改与 4 条既有结论更正）/ `260`（路线 3：B2 关机通道最小诊断件，源码 +60/−1、编译回归门禁全绿、未签名未部署；含「不改行为」边界、两轮关机判读矩阵、pack 解码、第四/第五处基线同步清单）/ `261`（诊断件签名完成 `2053c33b…`/Valid、三锚点同步、第四处 `$PIN` + README:17 已改、第五处待 V1；门禁全绿、C0 PASS、C1/C1b 部署前预期 FAIL；含逆序回滚八步与部署链路）/ `262`（诊断件 V1 真机 `PASS=9 FAIL=0`、关机通知注册成功、第五处基线追加并回读 `pin==live`、09:30 巡检风险消除；含两轮关机实验指令与已部署态回滚）/ `263`（两轮关机实验判读：Q1 YES 已证控制设备收到 `IRP_MJ_SHUTDOWN`、Q2 因 `HiberbootEnabled=0` 未测成、发现 `RbLog` 非同步落盘导致第二次无日志不能判「未派发」；含 A/B/C 三条路线）/ `264`（路线 B：第二版诊断件双同步标记 + 只读判读脚本，编译/回归/门禁全绿、部署前基线 `reg=0`、未签名未部署；含三态判读矩阵与签名部署链路）/ `265`（第二版诊断件签名完成 `85d5231e…`/Valid、三锚点同步、第四处 `$PIN`+README:17 已改、第五处待新 V1；门禁全绿、C0 PASS、C1/C1b 部署前预期 FAIL；含逆序回滚与部署链路）/ `266`（第二版哨兵诊断件 V1 `PASS=9 FAIL=0`、注册成功、第五处基线追加并回读 `pin==live`、09:30 巡检风险消除；含两轮关机实验指令、三态判读、已部署态八步回滚）/ `267`（一次性收口：A 类零重启工作全做完 = 一键判读入口 + 事件自动归因 + 历史日志标注 + 过期状态修正 + 结果决策矩阵；B 类关机实验合并成一批并给出一轮/两轮两方案；C 类不并入的理由；**零重启、零内核改动、零部署**）/ `268`（两轮关机实验判读：ShutdownOff 与 Reboot 都派发、6 条同步哨兵证明关机 `Zw*File` 可用；新发现 B5 判据假设错误、B6 一次关机进分派 3 次（v2 须 gate on ControlDevice、无需静态闩）、B7 `total` 非原子；工具新增只读解读层并修事件编码/归因，原判据 rc 未改；含 v2 决策落点与 A/B/C 拍板项）各一份 / `269`（异议与保留意见清单 A1–A5 / B1–B2 / C1–C5 / D1–D3 / E 未验证 / F 处置顺序；**含 v2 阻断项 A4：`RbRegSetClean(1)` 清 `BootFailCount` 导致 BootLoopGuard 结构性失效**；**D3 更正「09:30 巡检无风险」只验了 pin 一项**；附全量源码包 `RAMBlockCache-V10.4.3-build19-src-2026-11-16.zip` 799 文件 5.84 MiB）。**最新项目全景 = `238` 主报告**（`234` 为 11-13 基线版，状态已过时）；**最新状态 = `269`**（判决 `250`，方案 `251`，签名入口 `252`，签名完成+部署入口 `253`，部署实跑 `254`，V1 重启验收 `255`，一键入口 `256`，V2/V3 真机判决 `257`，B2 草案 `258` 已作废，红队评审 `259`，诊断件 `260`，签名+基线 `261`，V1+基线闭合 `262`，两轮判读 `263`，第二版哨兵件 `264`，第二版签名+基线 `265`，V1 通过+基线闭合 `266`，一次性收口方案 `267`，两轮实验判读 `268`，**异议清单+源码包 `269`**，A4 收口判定 `273`）。
11. **液态玻璃遗留（非阻断）**：安装器无 WebView2 宿主（R10 未新建）；`build/sources.manifest.json` 的 `sources` 数组**现已由 Gate16 §6b 消费**（D18 闭环）。
12. **复核剩余 3 条非阻断 WARN**（`228` §3）：stdout/stderr 拼接、`pre=None` 分支无回归用例、`t1_live` 强绑定本机已部署签名。方向安全（误红不误绿），按 R10 未修。
13. **仍待用户的真机复验**：J6 Step 2 重启复验、T4 取证（两个日志）回传、Phase 4 B 路径复验（见第 18 条）。在此之前不得宣称任何「阻断点已解除 / 缺陷已修复 / 性能收益」。
14. **Step 3 内核补丁不可照抄（附录 A）**：`s_Draining` 方案会拆掉 `s_Halt` 冻结契约并回退 176/177 的 UAF 修复；§3.2 的 `s_IdxDirty` 重复定义且周期实为 60s；§3.3 有编译级错误与 32GB 越界；§4.1/§4.2 是第三套重复抽象；§4.4 前提不成立（真实 `RbL2FillSpan` 是同步循环）。解冻后按附录 A.7 的最小路径走：先给 H5 保存路径加可区分日志定根因，再决定改法。
15. **Phase 4 首轮判读 = INCONCLUSIVE**（2026-11-14 14:12–14:42 UTC 06:12–06:42）：`close_deferred` 增量 0，因测试件 `ae47113c…` 从未进内核（System32 live 始终 `7125d219…`）；既未验证也未否决补丁，红队 `CHANGES` + 复核 `UPHELD` 维持、Phase 4 冻结。**不得**写成 PASS / FAIL / 驱动缺陷。逐判据与根因链见设计文档 §10。
16. **✅ 挂起副作用已解除（15:0x）**：`phase4-recover.ps1 -Step Restore` 已执行并经主线程独立只读取证——`.new` 已删、`PendingFileRenameOperations` 值 ABSENT、`TestMode=0`、服务 `BOOT_START/Running`、System32 与 `dist/` 均 `7125d219…`、三锚点与巡检 pin 未漂移。**本机回到验证前干净生产态，零重启**；原「清理前禁止重启」约束不再适用。详见设计文档 §11。
17. **工具链现状**：`phase4-run.ps1` 已加 live 映像前置门（D36）、`Sign` 幂等分支、`-IsolatedHost` 部署开关（D38）；`phase4-recover.ps1` 可复用。`Sign` / `Deploy` / `Probe` / `Restore` 均须管理员 PowerShell 7 窗口。R7：无 `close deferred` 增量即 INCONCLUSIVE。
18. **[历史留痕 / 已由后续部署链自然闭合] ✅ 已拍板 B（15:0x）**：用户在看到 A/B 权衡后明确选择 **B**（本机完整签名链）。已交付 `C:\ProgramData\rb-deploy\phase4-stage\phase4-pathB.ps1`（六步、`ParseFile` 0 错、`Plan` 只读实跑、守卫实测命中、零副作用），详见设计文档 §12。**方案较 §10.6 收窄**：只换 System32 live 映像，`dist/`、三锚点、README、Setup.exe、巡检 pin、git 全程零改动，`ALL GATES PASS` 可保持；R8 两次重启仍是结构性代价，R2/观察期偏离需三个显式 `-Accept*` 开关。**19:58 更新**：Arm → 第一次重启 → `Verify`（测试件已 live）→ 30 分钟探针均已完成，第二轮仍判 `INCONCLUSIVE (R7)`，根因是 L2 容器从未打开（新发现，见 §3 事实 36 与设计文档 §13）。**未 Restore、未第二次重启、未提交 git**；当前处于 R2 例外窗口内，须立即恢复。观察期 `validUntil=2026-11-16` 仍 ACTIVE；T4 取证日志与 J6 Step 2 复验亦待用户。
19. **239/240 双文档**：两份原文已归档，原文示意代码**未照抄**；按真实源码重写的全部产物已落盘并通过全量门禁。详细差异与验收输出见 `240-verification-receipt-2026-11-14.md`。
20. **[历史留痕 / 不要再执行]** R2 恢复（`RB-r2-restore-step1/2.cmd`）属 11-14 的 Phase 4 例外窗口；§7 第 16 条已记「挂起副作用解除、零重启」，此后 11-15/11-16 又完成三轮正规签名→部署→重启→V1 验收（`254`/`262`/`266`），现场 `live==dist==三锚点==四/五处基线==85d5231e…` Valid。**该窗口已闭合，禁止再跑这两个脚本。**
21. **现场配置仍未改，但"Flags=4 遗留"已不存在**：`Features` 现值 `Flags=0` / `L2Letter=67('C')` / `L2SizeGB=2`（L2 配置在、开关关）；`WriteBack=0`、`CacheSizeMB=0`、`AutoMemory=1`、`AutoUsePct=80`、`BlockSize=4096`。打开 L2 或回写**须用户拍板**，且打开后明天 09:30 观察期巡检会因 `Flags≠0` 报红（`validUntil=2026-11-16`，属最后一轮）。开回写前必须先确认 `D` 上无活动 pagefile（§7 第 32 条）。
22. **新增但未接线/未部署**：`config-orchestrator.ts` 未接入 SettingsPage 保存按钮（避免改变生产保存路径）；`ThinHostModeGuard.cs` 前提不成立未接线；`bridge_watchdog.ps1` 未注册为计划任务；V11 Minifilter 骨架仅作设计资产落 `docs/v11-minifilter-blueprint/README.md`。

23. **241 号异议清单待拍板**：全部未做项与异议项见 `241-deviations-and-objections-2026-11-14.md`；用户拍板前不擅自接线、不改现场配置、不改观察期判据、不改 method 编号口径。

24. **242 号源码包已交付**：当前时刻全量源码（含 UI）见 242-RAMBlockCache-source-bundle-2026-11-14.zip；逐文件清单 242-source-inventory-2026-11-14.md；交付回执 242-source-bundle-receipt-2026-11-14.md。20:1x 的 238 号包已过时，勿再用。
25. **243 号已落地（本轮）**：六条技术偏差与逐项证据见 `243-verification-receipt-2026-11-15.md` §4；文档 3.3 / 3.4 / 4.2 的示意代码按真实符号落地，`LiquidGlassFilter` 5 条断言与契约 8 条断言**一条未放宽**。
26. **控制面保存路径已改变**：`SettingsPage.onSaved` 现在一次提交 engine config + 开机策略（仅当 `bootCfg` 查询已就绪时）。查询未加载时点保存不会写 `{0,0}` 清空用户的开机策略。
27. **`-ApplyL1Fast` 已废弃**：`l1_perf_orchestrator.ps1` 改为 `-Mode AuditOnly|ObserveBaseline|L1Fast`；`AuditOnly` 只读实跑 EXIT=0，R2 窗口打开时另外两档会 `throw` 拒绝。观察期基线**仍未写入**（`Flags` 仍 4）。
28. **视觉未全页验收**：只拍了 Status / Benefit 宽屏；Volumes / Diagnostics / Emergency / Settings 未逐页截图；390px 横向溢出来自既有固定列网格与 `flex:0 0 auto` 导航，**不得**写成「响应式 PASS」。
29. **✅ R2 窗口已关闭（13:4x）**：判据与证据见 `245` §3——`live == 三锚点 == dist == 7125d219…`、`Authenticode=Valid`、服务 `Boot/Running` 且**重启后**驱动日志有 `DriverEntry ok` + 7 条 `AddDevice`、`PFRO` 无本驱动条目、`TestMode=0`。`r2-verifyrestore.log` 是其子集，**不必再跑** `RB-r2-restore-step1/2.cmd`。边界：只关"live 与锚点失配"这类例外窗口，不含 J6 / 性能 / 缓存功能。
30. **✅ 已解除（13:4x）：卷类 `UpperFilters` 现含本驱动，`volumes: 7`**。当时的观测（`UpperFilters` 仅 `volsnap`、`volumes: 0`）是**旧版 `boot_guard.ps1` 误剥离**的结果，不是安装器缺陷；`deploy.ps1` 在 ~12:1x 重新写回 `UpperFilters` + `FilterArmed=1` + `DeploySeq=53`，13:40 重启后 7 个卷栈全部 `AddDevice`。根因链与可证伪预测见 `245` §4（下次重启后 `UpperFilters` 必须仍含本驱动、`volumes` 不得回 0，否则该修法被证伪）。**注意**：`volumes>0` 只证明拦截面建立，缓存命中仍未发生（`hits=0`）。
31. **已修 l1_perf_orchestrator.ps1 的 BlockSize 单位缺陷**：ramboostctl 的 block= 键单位是 KB（ramboostctl.c:229-243，白名单 {4/8/16/32/64} KB），原脚本传字节 -> 4096B 被当 4096KB 越界回退 4096B（ObserveBaseline 靠回退侥幸正确），而 -BlockSize 32768 等恒被夹回 4K，参数完全失效。现改为 block=4 与 block=(/1024)。check_ps_syntax files=70 fail=0、ParseFile 0 错、纯 ASCII+BOM+CRLF（109 行）、AuditOnly 实跑 EXIT=0。
32. **风险（已确认并显式接受）**：**页文件就在 `D`** —— `Win32_PageFileUsage` → `D:\pagefile.sys alloc=65536 MB`，`PagingFiles=?:`（系统托管）；`D` 同时是唯一被加速卷。隔离依据：`CachePagingIo=0` ⇒ `rbio.c:450` 让 `IRP_PAGING_IO` 直接旁路；`WriteBack=0` 全程不改；J6 目标 LBA 来自 `D:\rbc-l2-load.bin` 的 extents。**残留风险**：非分页读若触到页文件 extents 并被 L2 跨引导命中，会返回上一轮数据（设计假设，未验证）。**停止条件**：任一 BugCheck / 新 dump / 事件 41·1001·6008 ⇒ 立即停，不回滚前不重跑。彻底规避 = 移出页文件（`C:` 仅余 72 GB，页文件 64 GB）或改测 `F:`（需 attach + 改包装脚本）⇒ 本轮不选（R10）。另：`FilterArmed=0` 是"到桌面即解除武装"（`logon_disarm.ps1`）⇒ 改配置+重启期间无自动回滚网是预期状态。`RB2_VOLSTATUS_MAX=8` 已用 7，余量 1 卷。
33. **B 已选定（14:0x），执行手册 = `246`**：`RB-l2-p0c-rollback.cmd`（清场，约 10 s）→ `RB-l2-j6-prepare.cmd`（4–5 min，`-KeepOnPass` 留容器/索引/负载 + 写 `j6-manifest.json`）→ **开始菜单重启**（H5 `IdxSave` 定稿 `.idx`；严禁断电/硬复位）→ `RB-l2-j6-verify.cmd`（只读判读）。判据：`dL2Hits>0 & dL2Miss==0 & dCoreMiss≥1`；`COLD-START`/`CORE-INLINE` = INCONCLUSIVE（exit 5），**不得写成驱动缺陷**。有结论后跑 rollback 恢复 `Flags=0`，**赶在明天 09:30 巡检前**。备选 A（未选）＝零配置证明 L1 命中，需新写只读探针。**→ 14:3x 已执行完毕，结果见第 34/35 条。**
34. **⛔ 阻断 1：数据路径无法在开机后首次开容器（已由 14:48Z 探针实证，待评审后修）**。`rbL2.c:1093` 的卷身份门在懒开调用（`:1101`）之前，而 `s_VolId` 只在打开路径 `:706` 写入 ⇒ 开机后 `s_VolId==0`，数据路径永远过不了这道门；一次 `refresh` 即把 `state` 0→1（控制面 `:850`）。**后果**：`Features\Flags` 的 L2 位在任何机器上都不会自行生效 —— L2 在每个引导里都是惰性的，这也解释了历史上 `l2h` 常为 0。**建议补丁（未实施）**：`vid = InterlockedOr64(&s_VolId,0); if (Extp && vid != 0 && Extp->VolId != vid) return NOT_FOUND;`，`:1175` 同款；安全性论证见 `248` §2，实证见 `249` §1。**须独立红队 + 独立复核 + 用户拍板**，本轮不动内核（R10）。
35. **⛔ 阻断 2 已证实 = B2-a 成立（15:11 判决）**：重启前后 `.idx` 均为 `4 B / mtime 06:48:49Z`（大小 + mtime 双冻结）⇒ 关机时 `ZwWriteFile` 未执行；`RbL2IdxSave` 在 `used==0` 时仍写 32 B 头（`rbL2.c:466/500/512`），失败必留 `shutdown: L2 index save failed`（`rbmsg.c:254`，日志无）⇒ **不是写失败，是没执行**；反证 = 15:13 `l2 disable` 路径**写出 32 B 头**。**机理收敛（R7 未打点）**：`rbmsg.c:232-233` 的 `Type==SystemPowerState` 条件按 Windows 电源模型恒不成立（Po 只把 SystemPowerState SET_POWER 发给 PDO，卷过滤器只收 `DevicePowerState`）⇒ `:239-258` 整段（含 `RbFlushAllDirty`/`RbHotSnapshot`/`RbRegSetClean`）是死代码。**在 C1 修好前 J6 无法通过**（无索引可载 ⇒ 每次冷启动）。**两条 `248` 旧证据仍作废**：`LastCleanShutdown=0`；4 B 索引时 `RbL2BootUnsealInt` 按设计不写。
36. **✅ 恢复默认姿态已完成（15:13）**：`RB-l2-p0c-rollback.cmd` 输出 `Flags=0x0`（L2 位已清）、`L2Letter`/`L2SizeGB` 缺失、`C:\RAMBoostL2c.bin` / `.idx` / `D:\rbc-l2-load.bin` 三删、只读观测 `PASS=6 FAIL=0`、`ROLLBACK COMPLETE`。**11-16 09:30 巡检前无需任何动作**。观察期 `validUntil=2026-11-16`，属最后一轮。
37. **L2 已无任何生效路径**：`Flags=0` + 容器已删 ⇒ 数据面、控制面、持久化三者当前全不可用；任何"L2 已生效/已加速"的说法在 C1+C2 修好前都不成立，`l2s>0` 也不构成 J6 PASS。要复测必须重新走 `RB-l2-j6-prepare.cmd`（夹具/负载已删，需重新备料 4–5 min）。
38. **三项补丁：P1/P2/P3 已落地并编译通过（15:4x），P4 未动（R10）**：① **P1（B1，已落地）**：`rbL2.c:1093` 入口改「`s_VolId!=0` 才校验」+ 懒开后二次复检（`RbL2LazyOpenInt` 之后按新 `s_VolId` 拒掉不匹配请求、不计 `L2Miss`）；`:1175`（`RbL2Store`）同款放行、不加复检（Store 只在 `RbFeatOnEvict` 里，core 有 chunk 必有读 ⇒ 容器已开，属次路径）。② **P2（B2 打点，已落地，只读）**：`RbDispatchPower` 在 `PoStartNextPowerIrp` 前插 20 行，因 `RbLog` 只有 4 参数（`rb_common.h:469`）把三字段打包进 `Status`：`pack=(Minor&0xF)<<28|(ShutdownType&0xFFF)<<16|State&0xFFFF`，节流 = 每 `(Minor,Type)` 前 2 次。③ **P3（B3 判据，已落地）**：`l2_store_warmup.py` 三态（PASS / INCONCLUSIVE(COLD-START) / INCONCLUSIVE(未到驱动器)），退出码 `0/1/5` 对齐夹具 `UNCOVERED=5`。④ **P4（B2 行为修改）未实施**：须先取 V3 的 `pwr:` 解码结论，再改 `DevicePowerState` 分支或换 `IoRegisterShutdownNotification`，且必须延迟完成 power IRP + 工作项（`DevicePowerState` 可能 DISPATCH，直接做 `Zw*File` 会蓝屏）。**P1/P2/P3 落地后须走：签名 → `sync_anchors.ps1` → `deploy.ps1`（一次 UAC、一次重启，R2/R8）。**

39. **SUP-01 四步全部只有静态证据，真机零记录（不得写成已验证）**：① `SUP01-VERDICT` **一次真机输出都没见过** —— 判读器的 14 个分支只有离线单测与 `(Why,Skip)` 表对照，没有一条来自真机注册表读数；② `'RBD4'` 回执**零记录** —— `shutdown-sentinel.bin` 里目前只有 `'RBD3'`（甚至可能一条都没有，取决于是否发生过关机），`parse_receipts`/`pair_view` 只在构造的测试文件上跑过；③ **quiesce 第 8 项的双向互斥从未在真机并发下验证过** —— 门禁 ⑦ 只证明「读点在 `pass` 链内、且 10 行内能否掉 `pass`」，**证不了真撞上时是一方等待**；`PersistInFlight` 在真机上恒为 0 也**可能**只是路径没被覆盖过，那不等于正确。④ `RB_SKIP_IRQL` 仍不可观测（回执同样走 `Zw*File`、同样要求 PASSIVE），双阶段**没有**解决这件事，别混为一谈。
40. **`RB_EPOCH_FLAG` 已于 2026-11-17 删除**（原位 `rb_common.h:413-422` 留注释）。**编号件 `270` / `271` 与 `v11-虚构核查清单.md` 里对它的提及是历史记录，只增不改、不得据其认为宏仍存在**。今后判「本引导」一律读 `RB_SKIP_*` / `*Prev` 键 / `'RBD4'` 回执的实际取值；**不要再引入只定义不使用的宏**（删的就是一个「看起来有引导隔离」的假证据）。`g_RbBootEpoch` 唯一读者 = `rbmsg.c:391`。
41. **`Get-FlagsInt` 对 bit31 存在潜在假阴性（已知未修，R10 不扩大范围）**：`RB-postreboot-verify.ps1` 的 `Get-FlagsInt` 走 `[Convert]::ToInt32(...,16)`，值 ≥ `0x80000000` 时会以 Int32 负数回绕，调用方再按 `<absent>` 处理 ⇒ **bit31 置位的 `Flags` 会被报成「键不存在」**。当前 `Flags=0x0` 与 L2 位（bit2）不触发；本轮新增的 SUP-01 段已一律改用返回 `[uint32]` 的 `Get-Dword`，**未回改旧调用点**（改它会动到既有 PASS/FAIL 判据）。修它必须单独一轮 + 判据回归。
42. **文档校验器的覆盖缺口（显式化，不是缺陷）**：`v11-verify.py` 的 `DOCS` 只有 **6 份**（`ramblockcache_v11.md` + `sup01..sup05`）。**`v11-虚构核查清单.md` 不在其中** ⇒ 它既不被「编码」判据检查（BOM/CRLF），也不被「残留串扫描」的 12 个模式扫到。这是**刻意**的：该文件是时间序审计记录，按设计保留历史错串，纳入扫描会逼人改写历史。它的编码由维护者手工保证（11-17 实测：UTF-8 无 BOM、纯 LF、`CR=0`）。
43. **本轮行号基线（供接手人核对，勿再转抄）**：`rb_common.h` **735 行 / 48,940 B / `b0ddb82e`**；`rbmsg.c` **785 / 48,529 / `df75015b`**；`rbdriver.c` **1,394 / 76,081 / `712949ee`**；`rbrebuild.c` **796 / 44,645 / `31fda06c`**；`check_shutdown_persist_order.py` **2,666 / 166,567 / `3e59d13c`**；`read_shutdown_sentinel.py` **486 / 22,322 / `3c7bbab1`**；`RB-postreboot-verify.ps1` **523 / 26,452 / `d893a61a`**；构建件 `x64/Release/*.sys` **197,632 / `8e7f1e24`**（未签名）；`dist/*.sys` **193,760 / `85d5231e`**（已签名基线）。**任何文档里的行号在下一轮改动后都会整体漂移** —— `v11-verify.py` 的 `TRIPLES`（89 条）可用 `C:\Users\陈\rbqa\remap_anchors.py --repo <仓> --verify <v11-verify.py>` 重映射（**该工具已修两处静默 bug：文件解析必须避开 `.workbuddy/*-backup/`；正则必须同时接受单/双引号 needle，并用「tuple 形行数 == 解析数」自检**）。
44. **⚠ `v11-verify.py` 的「行号区间可解析」只校验「界内 + 两端非空行」，不校验内容 —— 它会把错行号洗成「已验证」**。11-17 实证：`REF` 的字符类原为 `[\w.]*`、**不含 `-`**，于是 `RB-postreboot-verify.ps1` 被从 `verify.ps1` 处重新起头截断 ⇒ `resolve("verify.ps1")` 返回 `None` ⇒ `src is None → continue`，**7 条引用长期静默跳过**（`sup01` 3 条 `:427-430`、`ramblockcache_v11` 2 条 `:28`、`sup04` 2 条 `:28`），`checked` 因此少 7（174 → 补 `-` 后 181）。**补上正则之后这 7 条才第一次被校验，而其中 4 条的行号是错的**（`:28` 是 `$ErrorActionPreference = 'Continue'`，`$PIN` 在 **`:35`**）—— 判据只查「非空」所以照样 PASS。**教训**：① 判据的**标签必须自述其范围**，`行号区间可解析` 已改为明写「仅界内 + 两端非空；内容由三元组负责」；② **不要不加核验地补一张"正在跳过"的表**，补之前先看被跳过的那些到底对不对；③ 同一个「静默跳过」形状在本仓出现过不止一次（另见 `resolve` 无此键即 `continue`）。
45. **A4 收口判定（`273`，本轮）**：A4 的**写侧已闭合** —— `RbRegSetClean` 不再写 `BootFailCount`（`rbdriver.c:244-247`），且「本引导曾挂过卷」的卷数门在函数体内（`:230-240`），`LastCleanShutdown=1` 的唯一调用点仍是 `rbmsg.c:708`。**但 A4 未闭合**，残留四条：**A4-b** 门禁只钉一半（本轮补 I1–I4 + 15 个变异全 KILL）；**A4-c** `healthy` 单票清零（`rbdriver.c:410`）—— 主要危害是**登录后崩溃的失败在下次开机被抹掉**，`BootLoopGuard` 对会话内崩溃失明（attach-BSOD 振荡只在 `armed=0` 稳态可达，deploy 起点被 `boot_guard.ps1:62-68` 摘链截断）；**A4-d（新发现，最硬）** `RbRegSetClean` 返回 `VOID`，`rbmsg.c:707-710` 无论 clean 有没有真写进去都 `return WHY_CLEAN`，而唯一真值 `LastCleanWithheld` 在 `:375` 开机即被抹掉 ⇒ **用户态读器永远看不到 WITHHELD**，SUP-01 会把「被扣」读成「干净」；**A4-e** `s_BootAttachedOnce` 是 per-image-load 而非 per-boot（hiberboot 恢复会保留）。**建议顺序：先修 A4-d（让 withheld 可见，需重编+红队），再评估 A4-c 的 C-2（healthy 改为「冻结」而非清零）**；`C-1（withheld 当否决票）已撤回` —— `Engine==NULL` 时 withheld 也不写，对目标场景是空操作。`check_a4_clean_gate.py` 176→**390 行**（`f6da21cff263`→`bea2d573a953bc90`），`ALL GATES PASS`、`audit_sweep --fail-on-high` EXIT=0、`.c/.h` 零改动、`dist` 仍 `85d5231e…`。详见 `273`。

46. **A4-d 落地：被扣的 clean 必须让用户态看得见（`274`，本轮；**未签名/未部署/未重启/零 git 写**）**。原状：`RbRegSetClean` 返回 `VOID`，`rbmsg.c` 的关机持久化**无条件** `return RB_PERSIST_WHY_CLEAN` ⇒ 卷数门扣留时用户态仍读到「干净」。本批改两个面（都**只改报告，不改 clean 写不写的任何判据**）：
   - **D1 如实报**：`RbRegSetClean` → `BOOLEAN`（IRQL 不合与扣留都 `FALSE`，写成功 `TRUE`）；唯一调用点改 `if (!RbRegSetClean(1)) { 闩置 DONE; return RB_PERSIST_WHY_WITHHELD; }`。新增 `RB_PERSIST_WHY_WITHHELD 7UL`、`RB_SKIP_CLEAN_WITHHELD 9UL`、外层日志第四条（level 1，不再打成「NOT clean (1=dirty 2=frozen 3=busy)」的假文案）。
   - **D2 hiberfile 陈旧闩**：`ALREADY` 出口之前先用 **`Rb2GetDW(L"Parameters", L"LastCleanWithheld", …)`** 读一次；若上一次持久化实际被扣，则报 7 而不是 5。**不能**用 `RbRegGetDW`——它是 `rbdriver.c:89` 的 `static`，`rbmsg.c` 看不见（草案 v1 就栽在这，红队①抓出）。
   **落地文件与基线（第 43 条的行号基线自此作废，以本条为准）**：`rb_common.h` **737 行 / 49,172 B / `aa11383d`**（BOM+CRLF）；`rbdriver.c` **1,400 / 76,646 / `527f6ea7`**（BOM+CRLF）；`rbmsg.c` **812 / 50,839 / `8010eed3`**（无 BOM+CRLF）；`check_a4_clean_gate.py` **609 / 34,179 / `bdbe1411`**（无 BOM+LF）；`check_shutdown_persist_order.py` **2,669 / 166,838 / `17af63e9`**。**编译件** `x64/Release/RAMBlockCache.sys` = **198,144 B / `a5efaa71`（未签名）**；**`dist/` 仍 193,760 B / `85d5231e`（未污染）**。
   **门禁**：`check_a4_clean_gate.py` 由 5 条 `[OK]` 扩到 **10 条**（新增 I5 返回类型/裸 `return;`、I6 调用点必须消费且块内返回+置闩 DONE、I7 why 码全覆盖且非 CLEAN 不得映射 `RB_SKIP_NONE` 且值互异、I8 `ALREADY` 前钉住 `Rb2GetDW` 原语与子键、I9 日志必须有 withheld 支、I10 skip 码互异且 9 号被引用），**并同步改了三条既有判据**（`DEF` 放宽 `(?:VOID|BOOLEAN)`、`DECL` 加 `BOOLEAN`、`:191` 从 `return\s*;` 收窄为 `return\s+FALSE\s*;`）——不改这三条则补丁落地即红，且 `DEF` 失效会让 I1 静默死、I3 白名单失效。**13 个变异体全 KILL**（含 M9 `case→RB_SKIP_NONE`、M10 skip 撞 8、M11 case→`RB_SKIP_ALREADY`、M12 漏改 IRQL 守卫、M13 扣留出口漏置 DONE）。`check_shutdown_persist_order.py` 的 `need` 表加 `WHY_WITHHELD`、覆盖计数由硬编码 7 改为随表长（现 8）。`ALL GATES PASS`（25 条 `[ok]`）、`signature status: Valid`（三锚点未动）、`audit_sweep --fail-on-high` EXIT=0、`check_docs_numbering` `max=274 next=275`。
   **外部文档校验器滞后**：`C://Users//陈//Desktop//v11-verify.py`（不在包内，`e722cc29`）实跑 **7 PASS / 55 FAIL**，失败项全是**它自己文档基线里的行号/哈希/计数**（例：期望 `rbmsg.c` `df75015b`/785、`check_a4` 176 行、deliverables 最大 272）。**未修**（另批，需 `C://Users//陈//rbqa//remap_anchors.py` 重映射 89 条三元组）。**不得**把这份 FAIL 读成代码破裂，也**不得**把它的 PASS 读成代码正确。
   **明确未解（不得宣称 A4 已关闭）**：A4-b（读侧 `:410` 判据裸奔）、A4-c（`healthy` 单票）、A4-e（`s_BootAttachedOnce` 是每次映像加载）。**新登记残留**：① `ShutdownPersistMode != FULL` 的出口既不写 clean 也不写 withheld ⇒ hiberfile 恢复会话的下一次 FULL 关机仍会报 `ALREADY`（粘性读看不见，因为 key 是 0）；② `FROZEN` 在认领 CAS 之前 return、不碰闩与 key ⇒ 若上次被扣、本次冻结，再下一次会报 `WITHHELD`（方向对、"为什么"错）；③ `RbRegSetDW` 无返回值，注册表写失败时粘性退化为报 `ALREADY`；④ `RbRegSetClean` 的 `FALSE` 不区分「IRQL 不合」与「被扣」（当前唯一调用点已由 PASSIVE 守在先，实际不可达）。**真机证据仍为零**：`WHY_WITHHELD=7`/`SkipReason=9` 从未写出过；本机跑的仍是 `85d5231e`。**`read_shutdown_sentinel.py` 的 `PERSISTED_OK` 在其 D3 修好前不得作验收证据**（它假设 `LastCleanWithheld` 跨引导存活，而 `rbdriver.c:375` 每次开机清零 ⇒ 恒真）。**下一步（需用户拍板）**：(a) 签名→同步第四/第五处基线→部署→一次重启，取 `(clean, withheld, Why)` 三元组与 `'RBD4'` 回执；(b) 先做批次 2（判读器 + `RB-postreboot-verify.ps1` 码表补 (7,9)），否则主验收器对 A4-d 打 `UNKNOWN`。详见 `274`（含实现回执 §11）。
47. **批次 2：验收器先能判出 A4-d（`275`，本轮；**未签名/未部署/未重启/零 git 写，无内核改动**）**。起因是一处**用户态的同族缺陷**：`read_shutdown_sentinel.py` 的 `PERSISTED_OK` 建立在 `LastCleanWithheld` 上，而该键被 `rbdriver.c:381` 每次开机清零 ⇒ 任何「有过控制设备派发」的关机都被判成 `rc=0`，**包括 DIRTY / FROZEN / CFG_CLEAN**。这正是 A4-d 在用户态的复刻：没有证据却宣告干净。改法：权威判据换成 **`(ShutdownPersistWhyPrev, PersistSkipReasonPrev)` 成对读数**（`rbdriver.c:354-355` 先抄 Prev，`:364/:369` 才复位本体），与 `RB-postreboot-verify.ps1` 的 SUP-01 判读**同源同码**；`--baseline`/`advanced` 降级为 WARN（成对读数描述「上一次关机」，不需要本循环观测到派发）；`LastCleanWithheld`/`LastCleanShutdown` 继续读、继续打印，但标注「开机复位值，仅供参照，永不参与判定」。**故意收严**：`rc=0` 只给字面 `(0x00, 0xFFFFFFFF)`=`CLEAN`；`ALREADY`(5,5) 从「算干净」降为 `DEGRADED`(4)——它证明的是「更早某次派发写过 clean」，hiberfile 恢复后闩本身陈旧（`274` D2）；`DEGRADED` 语义不变（证据不足/需人工看，**不是失败**），`WITHHELD` 语义不变（**不是失败**）。**码表 15 行**（`CLEAN`/`WITHHELD`/`DIRTY`/`FROZEN`/`BUSY`/`IRQL_UNWRITABLE`/`ALREADY`/`CFG_CLEAN`/`NO_EVIDENCE`/`FALLBACK_STOPTICK_FAIL`/`FALLBACK_CFG_CLEAN`/`FALLBACK_FROZEN`/`FALLBACK_OTHER`/`KEY_ABSENT`/`UNKNOWN`）；PS 侧补 `$W_WITHHELD(7)` + `$S_CLEAN_WITHHELD(9)` + `WITHHELD` 判决行，否则被扣的关机打 `SUP01-VERDICT: UNKNOWN`。
   **本条废止第 46 条末尾的结论**「`read_shutdown_sentinel.py` 的 `PERSISTED_OK` 恒真、修好 D3 前不得作验收证据」—— 判据已换成成对读数，`rc=0` 现在要求字面 `CLEAN` 对。**仍未变的边界**：真机从未出现 `(7,9)`，且现役件 `85d5231e` 不含 `*Prev` 写点，实跑只能得到 `KEY_ABSENT`。
   **新增 Gate24 `check_sup01_tables.py`**（13,263 B / 294 行 / `3c530bcf` / 无 BOM + LF），四条 fail-closed：G1 C 侧（每个 WHY 除 `_NONE` 恰一个 case、跳过名已定义、对与值均不重复）；G2 PS 侧（`elseif (($whyPrev -eq $W_x) -and ($skipPrev -eq $S_y))` 行集合 == C 对集 ∪ 唯一 `(0xFF, 0xFFFFFFFF)`）；G3 Python 侧（`PAIR_CODES` 与 PS **键集与码名逐项相等**、`ALL_CODES` 每个码名在 PS 中以 `'CODE'` 字面出现）；G4 反向（PS 每个 `$code = 'X'` 必须属于 `ALL_CODES`）。**为什么值得加**：A4-d 的成因就是「驱动加了 7/9、两个读者都不知道」；不加门禁，下一个人加 why 码必然复发。**8 个变异体全 KILL**、**16 组离线用例全命中**、**两个读者交叉一致 16/16**（把 PS 判决链单独抽出在 PS7 里跑同一组输入，输出与 Python `classify_pair()` 逐项相同 —— 独立实现行为一致，不只是常量相等）、**`[Parser]::ParseFile` 3723 tokens PARSE OK**。
   **基线**：`read_shutdown_sentinel.py` **662 行 / 30,679 B / `80f65d02`**（无 BOM + LF，`schema` 2→3，`verdict()`/`parse()`/`pair_view()` **一行未动**）；`RB-postreboot-verify.ps1` **538 行 / 27,549 B / `98e1f169`**（BOM + CRLF）；`build/build.ps1` 23,340 B / `aa41be62`（注册 Gate24，**ASCII-only 未破**）。**零改动**：`rbmsg.c` `8010eed3` / `rbdriver.c` `527f6ea7` / `rb_common.h` `aa11383d` / `dist/*.sys` `85d5231e` / `x64/Release/*.sys` `a5efaa71`。**门禁**：`ALL GATES PASS`（**26 条 `[ok]`**）、`signature status: Valid`（三锚点未动）。**真机只读实跑**（现役件 `85d5231e`）：`*Prev` 两键 **ABSENT** ⇒ `KEY_ABSENT` / `DEGRADED` / **rc 4** —— 正确，因为部署件早于 SUP-01；它同时证明 **v2 的 `PERSISTED_OK` 在这台机器上从未有过真实证据**。**实现期自捉两处**：① 门禁首跑 13 条假 FAIL = `read()` 未归一化 CRLF 致 `[ \t]*$` 全失配（被「空匹配集 fail-closed」救回，否则门禁会永远绿）；② 新 `.py` 被 `write_text()` 写成 CRLF 违反契约，且**全仓没有任何门禁检查 `.py` 的行尾**，只能靠字节复核。**不得宣称**：真机出现过 `(7,9)`；`274` 的 R1/R2 被修好；hiberfile 路径被验证。**下一步（需用户拍板）**：(a) 签名 → 同步第四/第五处基线 → 部署 → 一次重启，取 `SUP01-VERDICT` 与 `'RBD4'`；(b) 先跑两轮关机实验补 `263` Q2。
48. **批次 2 红队回执：门禁补 G5/G6，第 47 条的 Gate24 基线与变异数作废（`275` §8，本轮；未签名/未部署/未重启/零 git 写）**。独立红队结论 `AGREE-WITH-CHANGES`，方向被认可，但指出**「门禁钉住三方」是高估**：G1–G4 钉住的是**表**，没钉住 **rc 映射**与**兜底分支**，而这两处才是决定绿/红的地方。**四个实证漏洞**：① 把 `CODE_VERDICT` 里 `DIRTY` 那类映射改成 `rc=0`（**正是 A4-d 的原始形态**）全绿 —— G1–G4 从不读 `CODE_VERDICT`、也从不调 `classify_pair()`；② PS 的三条兜底分支是 `-ne` + 嵌套 `if`，`ROW` 正则看不见，把 `-ne` 改 `-eq` 或把 `$S_STOPTICK` 换成 `$S_CFG_CLEAN` 全绿；③ G1 的 `if cases:` 让「case 集为空」静默跳过，且 `default:` 返回值从不检查；④ `CODE_ASSIGN` 只认单引号，`$code = "OK_CLEAN"` 隐形。
   **已补**：**G5**（对 `ALL_CODES` 逐码算**生效** rc —— 含 `VERDICT_DEGRADED` 兜底，只有 `CLEAN` 可为 0；再用 `classify_pair()` 跑 9 条表项 + 5 个探针）；**G6**（`($whyPrev -eq $W_NONE) -and ($skipPrev -ne $S_NONE)` 恰 1 处、三臂 `STOPTICK/CFG_CLEAN/FROZEN → FALLBACK_*`、首个 `else` 是 `FALLBACK_OTHER`）；G1 改 `if not cases: FAIL` + 检查 `default: return RB_SKIP_NONE;`；G3/G4 接受双引号；`sys.dont_write_bytecode = True`（验收工具不该产生 `.pyc`）。**Gate24 现 6 条判据**：**22,459 B / 451 行 / `7b8384b8`**（无 BOM + LF）—— **第 47 条写的 13,263 B / 294 行 / `3c530bcf` 作废**。`read_shutdown_sentinel.py` 因两处文案与 `:346` 引用修正，现 **31,005 B / 667 行 / `50b2fefa`**（第 47 条的 30,679 / `80f65d02` 作废）。**变异 8 → 15，15/15 KILL**（M9 `VERDICT_DEGRADED` 改 rc0、M10 `classify_pair` 全返 `CLEAN`、M11 兜底门 `-ne`→`-eq`、M12 兜底臂 `STOPTICK`→`CFG_CLEAN`、M13 双引号码名、M14 `default` 改 `SKIP_DIRTY`、M15 C case 改数字 —— 前四条正是红队点名的漏洞）。
   **文档订正 6 处**（都在 `275`，未动历史条目正文）：① §0.1「今天恒绿」限定为「跑 `274` 及之后代码的机器」（本机四键 ABSENT，v2 走 `DEGRADED`，**碰巧**不假绿）；② §2.3 关于 `ALREADY` 的说法被真机数据推翻 —— `shutdown-sentinel.bin` 144 B / 6 条 `'RBD3'`、两次关机各 **1 条** `isControl=1` ⇒ 控制设备每次关机只派发一次，**冷启动不会产生 `(5,5)`**，唯一来源是 hiberfile 恢复；并补其后果：`HiberbootEnabled=1`（Win11 默认）的机器上**恢复会话后的关机永远拿不到 `rc=0`**（**R-e**）；③ F5 的「Why 保持 0xFF」加「仅冷启动」限定（resume 时兜底出口会写 `(旧 why, 8/6/2)`）；④ F15 的 `build.ps1:376` 改为 `:20`/`:384`；⑤ §4 表「7 个变异」改为 15；⑥ §7.2 用例数拆开写成 9+4+2+1。
   **新增登记（本批不修）**：**R-d**（成对读数**无 epoch/时间戳** ⇒ resume + 本会话未走到持久化 + 控制设备未注册，三条件同时成立时可给出 `rc=0` 而这次关一次 flush 都没做；**现成锚是 `rec2[4] = g_RbBootEpoch`（`rbmsg.c:399`），两个读者都没用**）；**R-b2**（`*Prev` 两次写都可能失败且 `RbRegSetDW` 返回 `VOID` ⇒ 旧对**两键自洽**、可能正是 `(0x00, 0xFFFFFFFF)` ⇒ 假绿，比「半对」隐蔽）；**R-e**（上）；**`rc=6` 首次真正可达**，外部 `if rc != 0: 判失败` 的封装会误判。**不得宣称**：`rc=0` 是「本次关机干净」的**充分**证据（受 R-d/R-b2 限制）；`verdict()`「一行未动」（禁 git、无改前副本，只能证契约与 5 个分支形状未变）；真机出现过 `(7,9)`。**门禁**：`ALL GATES PASS`（26 条 `[ok]`）、`signature status: Valid`、`dist/*.sys` 仍 `85d5231e`。**下一步仍是 (a)**：签名 → 同步第四/第五处基线 → 部署 → 一次重启。
