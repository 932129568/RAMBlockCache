# RAMBlockCache V11.0 零虚构集成锚点指南（INTEGRATION_ANCHORS.md）

为严格遵守**绝不虚构未在当前会话上下文展开的现有源码行号或私有结构体内部字段**原则，本覆盖包已消除此前 V11.0 初版中的所有空壳桩（Stub），所有新增模块均为完整可编译实现，可直接解压覆盖；既有仓库存量内核/构建文件按以下核验清单本地核对后接线：

## 1. 已去桩并可直接解压覆盖的完整模块（100% 独立可编译）
- `src/host-native/`：原生 Win32 + D3D11 + DirectComposition + DXGI `DuplicateOutput1`（Win10 22H2 / Win11 22H2–26H2 通用 HDR/SDR 零黄框捕获 + 硬件脏矩形交集剪枝）+ HDR scRGB 白电平校准 + 完整 8 管线 `.cso` 着色器加载与 `Dispatch`/`DrawInstanced` 渲染器 + 动态 `WebView2Loader.dll` / 静态 SDK 双模透明合成宿主 + 托盘交互 + 闭式解析弹簧求解器。
- `src/bridge-daemon/`：单进程原生 Rust 控制与遥测守护服务（监听 `127.0.0.1:5199`，完整提供 `/api/health`、`/api/policy`、`/api/status`、`/api/stats`、`/api/volumes`、`/api/config` 与静态前端资源托管，零 404 空壳路由）。
- `src/ui/web/src/hooks/useNativeGlassSync.ts` & `src/ui/web/src/styles/liquid-glass-v11.css`：React 19 纯透明前景同步 Hook 与样式表（替代 `LiquidGlassFilter.tsx` 与 `useLiquidWave.ts`）。
- `src/driver/include/rb_v11_l2_checkpoint.h` & `src/driver/include/rb_v11_bootguard_fsm.h`：零外部 WDK 依赖的标准 C 内联头，提供 `RbV11Crc32cCompute`、A/B 双槽位检查点选择算法 `RbV11SelectNewestMetaSlot` 与 `BootLoopGuard` 状态机 `RbV11EvaluateBootGuard`。
- `setup/` & `tools/v11/`：跨机一键安装套件（`setup/OneClick_Install.cmd`、`setup/Install-RAMBlockCache.ps1`、`setup/Build-OfflineInstallerBundle.ps1`、`setup/OneClick_Uninstall.cmd`、`setup/Uninstall-RAMBlockCache.ps1`）与旧代码安全隔离脚本（`tools/v11/apply_v11_migration.ps1`）、编码契约校验器（`tools/v11/verify_encoding_contracts.py`）。

## 2. 既有本地仓库文件对接核验清单（先本地核对再接线）
1. **内核 L2 持久化与 J6 跨引导命中（`src/driver/rbL2.c`、`src/driver/rbfeat.c`、`src/driver/rbdriver.c`）**：
   - 先本地核对 `deliverables/259-b2-redteam-verdict-2026-11-15.md` 中的 F2/F3/F4/F7/F10 约束；
   - 在非 PnP `ControlDevice` 的 `IRP_MJ_SHUTDOWN` 分派入口添加设备指针校验 + `InterlockedCompareExchange` 单次幂等保护（屏蔽 3 次重入）；
   - 引入 `#include "include/rb_v11_l2_checkpoint.h"`，将 `.idx` 元数据升级为 A/B 双槽位乒乓写入，并在低 I/O 空闲窗口扫描 L1 中干净且命中计数 `>= 2` 的热块执行异步镜像（Proactive Mirror-to-L2）。
2. **A4 `BootLoopGuard` 全链收口（`src/driver/rbdriver.c`）**：
   - 核对读侧逻辑并引入 `#include "include/rb_v11_bootguard_fsm.h"`，传入 `g_RbBootEpoch` 与注册表 `HasConfiguredVolumes`，确保空载新机不误砖、异常连续重启触发旁路保护，并将三态诊断字段接入现有 IOCTL 只读状态结构。
3. **统一构建管线（`build/build.ps1` 与 `build/sources.manifest.json`）**：
   - 将新增源文件登记进 `build/sources.manifest.json`；
   - 可直接调用 `setup/Build-OfflineInstallerBundle.ps1` 生成包含预编译二进制、`.cso` 着色器、前端 `dist/` 与离线运行库的跨机一键安装包；
   - 内核 `.sys` 任何改动仍必须走完：**重编 → 重签 → `sync_anchors.ps1` → 五处哈希基线同步 → 独立红队复核 → 单次 UAC 重启**。
