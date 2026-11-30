# RAMBlockCache V11.0 审核纠偏与一键安装优化日志（ITERATION_10_CHANGELOG.md）

本日志记录对 V11.0 覆盖包初版的红队去虚构审计（V11.0-v2）及跨机一键安装流程优化结果：

## 第一部分：初版覆盖包虚构/未接线项红队审计与修复（5 项实质修复）
1. **修复 `GlassRenderer` 空壳着色器管线（`glass_renderer.hpp` / `glass_renderer.cpp`）**：
   - 初版 `Initialize` 与 `RenderFrame` 仅保存了设备指针并设置视口，未加载 `.cso` 着色器也未发起任何 `Dispatch` / `DrawInstanced`。
   - **V2 修复**：完整实现 `blur_lds_1d.cso`、`dual_kawase_down/up.cso`、`wave_sim.cso`、`apca_reduce.cso`、`liquid_glass_vs.cso`、`liquid_glass_standard/premium_ps.cso` 加载（含运行时 `D3DCompileFromFile` 回退）、StructuredBuffer 卡片上传、GPU 零回读 APCA 亮度归约拷贝、512×512 乒乓浅水波模拟与实例化玻璃绘制。
2. **修复 `DesktopCaptureService::InitWgcCapture` 空壳路径（`desktop_capture.cpp`）**：
   - 初版在 Win11 (`Build >= 22000`) 分支进入空实现 `InitWgcCapture` 却未创建 `sharedCopySrv_`，导致 Win11 下 `AcquireLatestFrame` 恒返回 `false`。
   - **V2 修复**：统一采用 Win10 22H2 与 Win11 22H2–26H2 均原生支持的 `IDXGIOutput5::DuplicateOutput1`（支持 `R16G16B16A16_FLOAT` HDR 与 `B8G8R8A8_UNORM` SDR、无黄框、原生 `GetFrameDirtyRects` 脏矩形 ROI 剪枝），内置 1×1 安全回退纹理与 `DXGI_ERROR_ACCESS_LOST`（UAC/锁屏切换）自动重建机制。
3. **修复 `WebViewHost` 空壳 COM 包装（`webview_host.hpp` / `webview_host.cpp`）**：
   - 初版所有方法均为空注释。
   - **V2 修复**：实现静态 SDK (`WebView2LoaderStatic.lib`) 与动态运行时加载 (`WebView2Loader.dll` 自动探测 Edge/WebView2 Runtime 目录) 双模绑定，完整接入 `CreateCoreWebView2EnvironmentWithOptions` -> `CreateCoreWebView2CompositionController` -> `put_RootVisualTarget(webVisual)` -> 透明背景 `{0,0,0,0}` -> `WebMessageReceived` 回调与 Win32 鼠标/滚轮输入转发。
4. **修复 `rbc-bridge-daemon` 404 桩路由与 `DriverBridgeClient` 空返回（`main.rs` / `driver_bridge_client.cpp`）**：
   - 初版对 `/`、`/api/status`、`/api/volumes` 等路由返回 `404 route_not_mapped_in_standalone_stub`，会导致 WebView2 首页加载 404。
   - **V2 修复**：Rust 守护进程完整实现 `/api/health`、`/api/policy`、`/api/status`、`/api/stats`、`/api/volumes`、`/api/config` 读写以及 `web/` 静态前端资源安全托管（防目录穿越），并增加 `\\.\RAMBlockCache` 内核设备只读探针；C++ `DriverBridgeClient::GetStatusJson()` 接入真实 WinHTTP 查询。
5. **完善 `main.cpp` 消息闭环与托盘控制**：
   - 接入 `RBC_GLASS_ROI_SYNC` JSON 卡片同步解析、默认启动玻璃卡片、系统托盘菜单（演示模式切换/重启守护进程/退出）及守护进程自动拉起。

## 第二部分：跨机一键安装流程优化（`setup/` 套件）
1. **双模式智能安装（`setup/OneClick_Install.cmd` + `setup/Install-RAMBlockCache.ps1`）**：
   - 支持**模式 A（目标机预编译包一键部署）**与**模式 B（开发机源码覆盖 + 自动编译部署）**，双击 `OneClick_Install.cmd` 自动申请 UAC 提权、解除 Mark-of-the-Web 拦截并绕过 ExecutionPolicy 限制。
2. **运行库自动检测与离线/在线自举**：
   - 自动检测并静默安装 **Microsoft Edge WebView2 Evergreen Runtime** 与 **VC++ 2015–2022 Redistributable**（优先使用 `setup/redist/` 离线安装包，无离线包时自动走 TLS 1.2 下载安装）。
3. **幂等升级、驱动安全门控与一键卸载回滚**：
   - 覆盖前自动停止旧进程/服务避免文件占用锁死；自动初始化 `BootLoopGuard` 注册表安全基线（`HasConfiguredVolumes=0`）；自动校验 `.sys`/`.inf` 签名与 `TestSigning` 状态；注册系统控制面板卸载项与 `setup/OneClick_Uninstall.cmd`，安装结束自动探活 `http://127.0.0.1:5199/api/health` 并输出完整安装日志。
