# 309 · V11 原生宿主启动即崩（0xC0000005）根因报告

- 日期：2026-12-04
- 对象：`src/host-native/build/RAMBlockCacheHost.exe`（287,744 B / 2026-12-04 01:33 构建）
- 结论：**确定性根因，一条空指针守卫缺失**；非环境问题、非 WebView2 缺失
- 纪律：本报告只诊断，未修改任何源码

---

## 0. 摘要

双击 `RAMBlockCacheHost.exe` **启动即闪退**（用户观感「启动不了」），无窗口、无提示。

异常 `0xC0000005`（访问冲突），模块 = 自身，偏移 `0x4813`。

**根因**：`DCompCompositor::Resize()` 缺少空指针守卫，而 `WM_SIZE` 在
`compositor.Initialize()` **之前**就到达（`CreateWindowExW` 同步派发），
于是对未初始化的 `context_`（`nullptr`）调用 `OMSetRenderTargets`。

V10 的同类实现有 `!swapChain_` 守卫；V11 重写时**丢失了该守卫**。

---

## 1. 现象与取证

### 1.1 运行现象

- 启动后进程存在约 1 秒（23 MB），随即 `MainWindowTitle` 为空并退出
- 无窗口出现 ⇒ 崩溃发生在 `ShowWindow()` 之前

### 1.2 Windows 事件日志

```
Application Error (Id=1000), 02:13:29
  出错应用程序名称： RAMBlockCacheHost.exe，版本： 0.0.0.0
  出错模块名称：     RAMBlockCacheHost.exe
  异常代码：         0xc0000005
  错误偏移：         0x0000000000004813
  出错进程 ID：      0x53C0

Windows Error Reporting (Id=1001), 02:13:37
  事件名称: APPCRASH
  P4: RAMBlockCacheHost.exe  P7: c0000005  P8: 0000000000004813
  dump: C:\ProgramData\Microsoft\Windows\WER\Temp\WER.30718fc6-...tmp.mdmp
```

镜像基址 `0x140000000` ⇒ 崩溃 VA = **`0x140004813`**（落在 `.text`，范围 `0x140001000`+`0x2D000`）。

---

## 2. 反汇编定位（`dumpbin /disasm`）

`0x140004813` 所在函数与指令：

```asm
00000001400047E9: 48 83 EC 30        sub   rsp,30h
00000001400047ED: 48 8B D9           mov   rbx,rcx                  ; rbx = this
00000001400047F0: 45 85 C0           test  r8d,r8d                ; height == 0 ?
00000001400047F3: 0F 84 9B 00 00 00  je    140004894                ;   -> return
00000001400047F9: 3B 51 08           cmp   edx,dword ptr [rcx+8]    ; width == width_ ?
00000001400047FC: 75 0A              jne   140004808
00000001400047FE: 44 3B 41 0C        cmp   r8d,dword ptr [rcx+0Ch]  ; height == height_ ?
0000000140004802: 0F 84 8C 00 00 00  je    140004894                ;   -> return
0000000140004808: 89 51 08           mov   dword ptr [rcx+8],edx    ; width_  = width
000000014000480B: 44 89 41 0C        mov   dword ptr [rcx+0Ch],r8d  ; height_ = height
000000014000480F: 48 8B 49 28        mov   rcx,qword ptr [rcx+28h]  ; rcx = this->context_
0000000140004813: 48 8B 01           mov   rax,qword ptr [rcx]      ; <<< 崩溃：context_ == NULL
0000000140004816: 45 33 C9           xor   r9d,r9d                  ; arg4 = 0
0000000140004819: 45 33 C0           xor   r8d,r8d                  ; arg3 = nullptr
000000014000481C: 33 D2              xor   edx,edx                  ; arg2 = nullptr
000000014000481E: FF 90 08 01 00 00  call  qword ptr [rax+108h]      ; arg1(ecx) = 0
```

三条独立线索互相印证：

| 线索 | 值 | 解释 |
|---|---|---|
| 比较字段偏移 | `[rcx+8]` / `[rcx+0Ch]` | `width_` / `height_` |
| 指针字段偏移 | `[rcx+28h]` | `context_`（见 §3 布局计算） |
| 虚表偏移 | `0x108 / 8 = 33` | `ID3D11DeviceContext` 第 33 个方法 = `OMSetRenderTargets` |
| 三个实参 | `(0, nullptr, nullptr)` | `OMSetRenderTargets(0, nullptr, nullptr)` 签名完全一致 |

---

## 3. 成员布局验证（x64）

`dcomp_compositor.hpp` 私有成员顺序：

```cpp
HWND        hwnd_            = nullptr;   // +0x00  (8)
uint32_t    width_           = 0;         // +0x08  (4)
uint32_t    height_          = 0;         // +0x0C  (4)
bool        hdrEnabled_      = false;     // +0x10  (1)
bool        captureExcluded_ = true;      // +0x11  (1)
                                          // +0x12  padding (6)
HANDLE      frameWaitable_   = nullptr;   // +0x18  (8)
ComPtr<ID3D11Device>        device_;      // +0x20  (8)
ComPtr<ID3D11DeviceContext> context_;     // +0x28  (8)  <<< 与 [rcx+28h] 吻合
```

⇒ 反汇编里 `[rcx+8]`/`[rcx+0Ch]`/`[rcx+28h]` 与 `width_`/`height_`/`context_` **逐项对上**。

---

## 4. 调用时序（真正的触发条件）

`main.cpp` 的实际顺序：

```cpp
// :266
HWND hwnd = CreateWindowExW(...);        // ← 同步派发 WM_CREATE / WM_SIZE
...
// :291
if (!state.compositor.Initialize(hwnd, 1280, 820, isHdrActive)) {   // ← 之后才初始化 D3D/DComp
    CoUninitialize();
    return 2;
}
```

`MainWndProc` 处理：

```cpp
// main.cpp:175-183
case WM_SIZE: {
    if (state && wParam != SIZE_MINIMIZED) {
        uint32_t w = LOWORD(lParam);
        uint32_t h = HIWORD(lParam);
        state->compositor.Resize(w, h);   // ← 此时 context_ 仍为 nullptr
        state->webview.Resize(w, h);
    }
    return 0;
}
```

`AppState state{}` 是**零初始化**，因此 `context_ == nullptr`、`width_ = height_ = 0`。
`CreateWindowExW` 首次布局发出 `WM_SIZE(1280, 820)`：

1. `width == 0 || height == 0` → false（1280/820）
2. `width == width_ && height == height_` → `1280 != 0` → false
3. 继续执行 → `context_->OMSetRenderTargets(0, nullptr, nullptr)` → **NULL 解引用**

---

## 5. 与 V10 的差异（守卫丢失）

```cpp
// V10  src/ui/native-host/src/glass_window.cpp:421
void LiquidGlassWindow::Resize(uint32_t physWidth, uint32_t physHeight) {
    if (physWidth == 0 || physHeight == 0 || !swapChain_ || shuttingDown_) return;  // ← 有守卫
    ...
    d3dContext_->OMSetRenderTargets(0, nullptr, nullptr);
```

```cpp
// V11  src/host-native/src/dcomp_compositor.cpp:95
void DCompCompositor::Resize(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0 || (width == width_ && height == height_)) return;  // ← 少了 !context_ / !swapChain_
    ...
    context_->OMSetRenderTargets(0, nullptr, nullptr);
```

**这就是 V10 能跑、V11 启动即崩的唯一结构性差异。**

---

## 6. 影响面

| 组件 | `Resize` 是否有空守卫 | 结论 |
|---|---|---|
| `DCompCompositor::Resize`（V11） | ❌ 无 | **崩溃点** |
| `WebViewHost::Resize`（V11，`:371`） | ✅ `if (impl_->controller && ...)` | 安全 |
| `LiquidGlassWindow::Resize`（V10，`:421`） | ✅ `!swapChain_` | 安全 |

⇒ 仅一处需要修。修好后 `WM_SIZE` 早到、晚到都不会崩。

---

## 7. 修复建议（最小改动，可直接应用）

在 `src/host-native/src/dcomp_compositor.cpp:95` 的守卫里补两个空指针条件：

```cpp
void DCompCompositor::Resize(uint32_t width, uint32_t height) {
    // 早于 Initialize() 的 WM_SIZE 必须安全返回：此时 context_/swapChain_ 均为空。
    if (!context_ || !swapChain_ || width == 0 || height == 0 ||
        (width == width_ && height == height_)) {
        return;
    }
    ...
}
```

说明：
- 用 `swapChain_` 而不只是 `context_`，与 V10 语义对齐（`swapChain_` 才是"可 Resize"的完整前提；
  只判 `context_` 会在 `swapChain_` 未建时于 `ResizeBuffers` 处再次空引用）。
- 该修改不改变任何正常路径行为：`Initialize()` 成功后两者均非空，后续 `WM_SIZE` 行为不变。

**顺带建议（非阻塞）**：`main.cpp:295-296` 对 `capture.Initialize` / `renderer.Initialize`
的返回值未检查（`compositor.Initialize` 有检查）。虽然二者内部都有 fallback/`pipelineReady_` 守卫，
但建议统一加 `if (!...Initialize(...)) { /* 记录并降级 */ }`，以免将来新增路径再次出现同类静默失败。

---

## 8. 复现方式

```powershell
# 直接双击，或：
Start-Process "C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包\src\host-native\build\RAMBlockCacheHost.exe"
# 检查：
Get-WinEvent -FilterHashtable @{LogName='Application'; Id=1000; StartTime=(Get-Date).AddMinutes(-2)} |
  Where-Object { $_.Message -match 'RAMBlockCacheHost' } | Select-Object -First 1 -ExpandProperty Message
# 期望看到: 异常代码 0xc0000005 / 错误偏移 0x4813
```

## 9. 证据边界

- 崩溃指令、字段偏移、虚表偏移三者与源码逐项对应 ⇒ 根因是**确定性结论**，不是推测。
- 未做的事：未用 cdb 解析 minidump（本机无调试器符号路径），未编译验证补丁。
  补丁应用后应以「启动出现窗口 + 事件日志无 1000」为验收判据，而不是只看编译通过。
