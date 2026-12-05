# 338 — `337` 自签名部署与 V12 构建链闭环修复

- **日期**：2026-12-06
- **对应文档**：`deliverables/337-self-signed-deployment-for-personal-use-2026-12-06.md`

---

## 1. 解决 `337` 指出的五项核心问题

1. **打通 V12 Minifilter 构建链（`337` §5.2）**：
   - `build/sources.manifest.json` 新增 `targets.minifilter`（`src/minifilter/RAMBlockCacheFlt.sys`，链接 `fltmgr.lib`），并同步修正 `src/minifilter/RAMBlockCacheFlt.vcxproj` 的 `src/core/` 源文件列表（移除不存在的 `cache_lfu.c`/`cache_io.c`，接入 `read_plan.c`）。
   - `build/build.ps1` 新增 `-Target minifilter`（`Build-Minifilter`），支持一键编译 `RAMBlockCacheFlt.sys` 并生成 `.sha256` 校验文件。
2. **一键防呆部署与防泄密脚本（`337` §3、§4.1–§4.5、§5.3、§6）**：
   - 新增 `deliverables/RB-friend-deploy.cmd` + `deliverables/RB-friend-deploy.ps1`（支持 `-Mode Install|Repair|Uninstall`、`-Track V11|V12`）：
     - **私钥防泄密门**：检测到同目录存在 `*.pfx` / `*.p12` 立即中止，杜绝签名私钥外流。
     - **Secure Boot 预检**：调用 `Confirm-SecureBootUEFI` 提前拦截开启状态，避免 `0xC0000428`。
     - **V11 / V12 严格互斥**：安装任一驱动前检测另一服务是否已存在，存在则 fail-closed 拒绝安装。
     - **双证书库导入 + `testsigning` 修复**：自动导入 `.cer` 至 `Root` 与 `TrustedPublisher`，并支持 Windows 大版本更新重置 `testsigning` 后的 `-Mode Repair` 一键恢复。
     - **朋友电脑安全姿态锁定**：对 V11 强制写入 `Features\Flags=0`（直写）、`WriteBack=0`、`CachePagingIo=0`、`SyncReadFill=1`。
