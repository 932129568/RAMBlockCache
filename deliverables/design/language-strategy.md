# RAMBlockCache 语言选型与 Rust 迁移评估

调研日期：2026-12-20

## 结论

Rust 应作为新系统逻辑和可独立验证模块的优先实现语言。是否把全项目迁移为 Rust，应按模块决定。浏览器端仍需要 JavaScript 运行时，当前 React 用户界面继续用 TypeScript 能直接利用既有浏览器生态。Windows 内核文件系统 minifilter 是最高风险边界。Microsoft 的 `windows-drivers-rs` 已提供 WDM、KMDF、UMDF 绑定及示例，但项目 README 明确称其仍处于早期阶段，尚不推荐生产使用。对于本项目驱动，先进行可丢弃的编译和 ABI 验证，再决定内核端迁移节奏。

当前按用户要求集中改造 V13，再统一测试修正。新版本已替换只读引擎、读规划和缓存淘汰，并保留原有 C 驱动构建。具体实现、证据和待验证内容见 [V13 交接](v13-rust-core.md)。下文保留初始调研，文件数量为改造前的快照。

## 当前技术构成

以下为当前仓库已跟踪与未跟踪的源码、脚本和测试文件扩展名计数。生成目录、依赖目录、编译输出目录已排除。数量不是代码行数或维护成本。

| 语言或类型 | 文件数 | 当前主要位置与职责 |
|---|---:|---|
| Python | 105 | 测试编排、基准、扫描和构建辅助工具 |
| C | 93 | V11 WDM 卷过滤驱动、缓存引擎、协议、测试宿主与基准 |
| TypeScript | 66 | React Web UI、桥接协议和业务逻辑 |
| PowerShell | 63 | Windows 构建、驱动签署部署、验证、诊断 |
| TSX | 53 | React 页面和交互组件 |
| C/C++ 头文件 | 37 | 共用协议、内核和原生宿主接口 |
| C# | 20 | 旧控制器测试、安装器 |
| C++ | 14 | Win32/WebView2、D3D11、DirectComposition 原生宿主 |
| Rust | 9 | Rust 桥接守护进程和模块 |
| CMD/BAT | 17 | Windows 启动与安装入口 |
| HLSL | 7 | 原生玻璃和图像处理着色器 |

主产品是 Windows 内核驱动加 WebView2 控制台和本机桥接。语言选择需要服从 Windows ABI、内核 IRQL、FltMgr 生命周期、Web 平台和着色器工具链。

## 分模块评估

| 模块 | 当前语言 | Rust 适配 | 建议 |
|---|---|---|---|
| V11 卷块过滤驱动 | C / WDM | 低到中。Rust 能减少悬空指针、越界和数据竞争，但 WDM 回调、IRQL、锁规则、IRP 和对象引用仍需要 unsafe。Rust 本身不能证明文件系统时序正确。 | 保留可工作的 C 基线。先建立独立 Rust driver prototype，确认目标 WDK/EWDK、绑定覆盖、链接、INF/CAT、HLK/静态分析和启动恢复。通过兼容矩阵后迁移单一低风险回调，进行差分和实机故障注入，再决定核心读写路径。 |
| V12 minifilter 遥测/读路径 | C / FltMgr | 低到中，风险高。minifilter 回调、MDL 映射、PostOperation、延迟 work item、stream context 与取消流程都是 unsafe 边界。第三方样例说明可写 Rust minifilter，但不是生产成熟度证据。 | 先做只读遥测或旁路原型，验证真实 FltMgr 注册与卸载。不得与 .8/.11 共用服务名、注册表键或部署目录。缓存读命中只有通过并发、短读、取消、映射 I/O、sections、写入撤销和重启测试后才能迁移。 |
| V11/V12 共用缓存核心 | C | 高。LRU/TinyLFU、字节计数、锁和回填适合 Rust 所有权及原子模型。可用相同 C ABI 暂时维持驱动连接。 | 优先候选。选一个独立小模块先 Rust 化，或以 `#[repr(C)]` 静态库建立 C ABI 原型。按现有 C 测试语料双跑，逐字节比较命中/未命中、回写顺序、统计和失败路径，再进行相同机器与固定负载性能比较。 |
| 读写规划和预读 | C | 高。数据结构边界明确，已有独立用户态测试。 | 作为缓存核心之后的迁移候选，保持算法不变，只改变实现语言。按块大小、短读、稀疏区间和无效区间差分验证。 |
| Rust bridge daemon | Rust | 已是 Rust。 | 保留并继续补强。检查异常处理、协议解析、并发限流和返回长度契约。给 Rust binary 保持脱离管理员 UI 的回环服务测试。 |
| Web 控制台 | React / TypeScript / TSX / CSS | 低。Rust 可编译到 WASM，但 DOM、WebView2、React 组件和浏览器工具链仍依赖 JS/TS；WASM 会增加 JS 互操作层。 | 保留 TypeScript/React。把纯计算、解析或校验逻辑按需移到 Rust/WASM，前提是基准显示收益且 API 维护成本下降。页面状态、可访问性、动画继续用原生 Web 技术。 |
| 旧 WPF 控制器 | C# / XAML | 旧测试与安装器仍有相关代码。 | 当前控制台走 host-native-v11、WebView2、React 和 Rust 桥接。保留有引用的旧测试与安装器，避免新增平行控制台。 |
| 原生 WebView2 / D3D11 / DComp 宿主 | C++ | 中。Rust 可调用 Windows API，但现有 COM、D3D 和 WebView2 封装及示例较成熟于 C++。 | 先保留 C++。对新建的纯逻辑组件或图像处理算法单独做 Rust/C++ 同负载比较。若采用 Rust COM crate，先核对 WebView2 SDK 覆盖、窗口消息生命周期、DirectComposition 资源释放和 ABI。HLSL 保留为着色器语言。 |
| 安装器 | C#、原生 C、PowerShell | 中。Rust 可做 CLI/服务或静态小安装引导，但签名校验、UAC、驱动安装及恢复链是主要成本。 | 不先移植稳定的安装入口。用语言无关的安装事务测试将安装、服务注册、过滤器实例、重启恢复和卸载回滚固定下来，再比较 Rust 安装器的体积、冷启动、签名与回滚行为。 |
| 构建、验证及测试工具 | Python / PowerShell / CMD / C | 低到中。工具需要操纵 Visual Studio、WDK、Windows 服务和签名工具。 | 保留 PowerShell 作为 Windows 编排入口。纯跨平台解析、数据比较和离线工具可逐个评估 Rust。现有 Python 统计分析适合先保持。淘汰脚本前需证明入口与 CI 无引用。 |

## Windows 内核 Rust 的证据和约束

- Microsoft 维护的 [windows-drivers-rs](https://github.com/microsoft/windows-drivers-rs) 提供 `wdk-sys` FFI、`wdk` 安全封装、分配器、panic 处理和构建支持，README 列出 WDM、KMDF、UMDF 和 Win32 服务使用方向。README 仍将项目描述为早期阶段，并提示 crates.io 配置的测试范围有限。
- Microsoft 的 [Windows Rust Driver Samples](https://github.com/microsoft/Windows-rust-driver-samples) 展示用 EWDK、Clang、Rust 和 cargo-make 构建样例。样例证明技术路径存在，不证明本项目的 WDM 卷过滤和数据缓存已达到发布要求。
- Microsoft [Windows 11 Rust 内核说明](https://learn.microsoft.com/en-us/windows/iot/iot-enterprise/whats-new/windows-11-iot-enterprise-ltsc-2024) 说明 Windows 11 24H2 已包含 Rust 实现的 GDI region。操作系统内部采用 Rust，不等同于公开 WDK 对第三方 Rust minifilter 提供同等稳定承诺。
- [Microsoft WDM 与 KMDF 对比](https://learn.microsoft.com/en-us/windows-hardware/drivers/wdf/differences-between-wdm-and-kmdf) 指出 WDM 直接操作系统服务和结构，框架模型处理较多请求生命周期。项目当前 V11 使用 WDM 卷过滤，V12 使用 FltMgr minifilter，迁移必须按各自驱动模型分别证明，而不能只证明 Rust 编译成功。
- 社区 Rust minifilter 示例可以作为 API 探索参考，不能替代 WDK 契约和验证套件。当前参考之一为 [Apriorit filesystem-kernel-filter-rs](https://github.com/apriorit/filesystem-kernel-filter-rs)。

## 建议的迁移决策规则

1. 先建立语言无关的行为契约。固定协议字节、状态机、磁盘可见内容、数据回写顺序、失效语义和错误码。
2. 在现有 C 核心上冻结一批确定性回放测试，记录随机种子、请求轨迹、输出字节、统计和最终磁盘镜像。
3. 以 Rust 重写一个边界最清晰的缓存核心组件。通过同一测试轨迹作逐事件差分，检查 Release、ASan/UBSan、Miri（适用部分）和 Windows 目标编译。
4. 用相同 CPU、内存、Windows、驱动版本、缓存冷热状态和读写轨迹跑配对性能测试。分别看吞吐、p50/p95/p99、CPU、非分页池、锁竞争和长尾；正确性无回归是性能结论的前提。
5. 通过 C ABI 桥接，先让现有 C 驱动调用 Rust 静态库。该阶段不同时改变 IO 策略。ABI 稳定后再评估驱动主体 Rust 化。
6. 单独创建 Rust WDM/minifilter 可丢弃原型，用独立服务、实例 altitude、注册表配置和测试卷。至少验证目标 OS 支持矩阵、Driver Verifier、HLK/WHQL 流程、静态分析、签名目录、卸载、蓝屏转储和启动回滚。
7. 每个迁移模块保留旧实现到差分验证完成，并经评审后删除。旧代码仍可编译或用于测试时，不将其视为废弃文件。
8. 只有在稳定性、性能、维护成本和工具链全都得到实测证据后，决定是否继续迁移。若 Rust 驱动基础设施或 ABI 覆盖不够，保留小范围 C unsafe 边界并用 Rust 测试外围逻辑，优先保证正确运行的驱动。

## 推荐顺序

1. Rust bridge daemon 已落地，完善 API/二进制协议与并发、超时、服务重启测试。
2. 评估并迁移读规划、采样统计等不依赖内核的纯核心模块。
3. Rust 重写一个缓存引擎组件，和现有 C ABI 集成及差分测试。
4. 用本地 EWDK 验证独立 Rust minifilter/WDM 原型，完成系统恢复和签名流水线审查。
5. 仅在第 3、4 阶段都证明可行后，分阶段迁移驱动。UI、HLSL 和 Windows 自动化工具各按生态分工选择语言。

当前建议为“Rust-first 系统逻辑，按模块迁移”，而不是把 Rust 当成唯一语言目标。最终是否达到全 Rust，应由 Windows 驱动支持、全量行为差分、硬件矩阵和可回滚发布链共同决定。
