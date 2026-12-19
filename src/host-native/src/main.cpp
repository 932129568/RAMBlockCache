#include "dcomp_compositor.hpp"
#include "desktop_capture.hpp"
#include "hdr_calibration.hpp"
#include "glass_renderer.hpp"
#include "webview_host.hpp"
#include "driver_bridge_client.hpp"
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <objbase.h>
#include <vector>
#include <string>
#include <cwchar>
#include <cmath>
#include <algorithm>
#include <system_error>
#include <thread>

namespace {

constexpr wchar_t kWindowClassName[] = L"RAMBlockCache_V11_LiquidHost";
constexpr UINT kTrayMsgId = WM_APP + 101;
constexpr UINT kBridgeCompleted = WM_APP + 102;
constexpr UINT kWebViewCompleted = WM_APP + 103;
constexpr UINT kWebViewProcessFailed = WM_APP + 104;
constexpr UINT kCmdToggleDemoMode = 4001;
constexpr UINT kCmdRestartDaemon  = 4002;
constexpr UINT kCmdResetWindow    = 4004;
constexpr UINT kCmdExit           = 4003;
constexpr UINT_PTR kDragTimerId   = 101;
constexpr UINT_PTR kConsoleLoadTimer = 102;
constexpr UINT_PTR kConsoleRetryTimer = 103;
constexpr UINT kConsoleLoadTimeoutMs = 15000;
constexpr UINT kConsoleRetryDelayMs = 750;
constexpr int kAppIconId          = 101;
constexpr SIZE kPreferredWindowSize{1280, 820};
constexpr SIZE kMinimumWindowSize{720, 480};

// Per-monitor v2 uses physical pixels here, including negative monitor origins.
constexpr SIZE FitToWorkArea(SIZE desired, const RECT& work) {
    return { std::min(desired.cx, work.right - work.left),
             std::min(desired.cy, work.bottom - work.top) };
}

RECT DefaultWindowRect(HMONITOR monitor) {
    MONITORINFO info{sizeof(MONITORINFO)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) {
        if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &info.rcWork, 0)) {
            info.rcWork = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        }
    }
    const RECT& work = info.rcWork;
    const SIZE size = FitToWorkArea(kPreferredWindowSize, work);
    const LONG x = work.left + (work.right - work.left - size.cx) / 2;
    const LONG y = work.top + (work.bottom - work.top - size.cy) / 2;
    return { x, y, x + size.cx, y + size.cy };
}

enum class ConsolePhase { Waiting, Loading, Ready, RetryDelay, ProcessRetryDelay, Failed, Notified };

struct AppState {
    rbc::DCompCompositor compositor;
    rbc::DesktopCaptureService capture;
    rbc::GlassRenderer renderer;
    rbc::WebViewHost webview;
    std::jthread bridgeWorker;
    rbc::DisplayColorInfo colorInfo;
    HMONITOR currentMonitor = nullptr;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> lastCleanDesktop;
    bool wasCaptureExcluded = true;
    int lastSentPolarity = -1;
    NOTIFYICONDATAW trayIcon{};
    LARGE_INTEGER qpcFreq{};
    LARGE_INTEGER lastQpc{};
    LONG lastWinX = 0;
    LONG lastWinY = 0;
    bool inRender = false;
    bool hasJsGlassCards = false;
    bool bridgeSettled = false;
    bool bridgeAvailable = false;
    ConsolePhase console = ConsolePhase::Waiting;
    bool retriedConsole = false;
    bool webViewFailed = false;
    bool retriedWebViewProcess = false;
    LPARAM webViewGeneration = 0;

    bool InitializeCapture() {
        lastCleanDesktop.Reset();
        wasCaptureExcluded = true;
        return capture.Initialize(compositor.GetDevice(), currentMonitor, colorInfo.isHdrActive);
    }

    void UpdateFallbackGlass(uint32_t width, uint32_t height) {
        if (hasJsGlassCards || !width || !height) return;
        renderer.UpdateCards({
            { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 14.0f, 16.0f, 22.0f, 0, 0.0f }
        });
    }
};

void InitializeConsoleWebView(HWND hwnd, AppState& state);

float ExtractJsonFloat(const std::wstring& obj, const wchar_t* key, float defVal) {
    std::wstring needle = std::wstring(L"\"") + key + L"\":";
    size_t pos = obj.find(needle);
    if (pos == std::wstring::npos) return defVal;
    pos += needle.size();
    while (pos < obj.size() && (obj[pos] == L' ' || obj[pos] == L'\t')) ++pos;
    wchar_t* endPtr = nullptr;
    float v = wcstof(obj.c_str() + pos, &endPtr);
    return (endPtr && endPtr != obj.c_str() + pos && std::isfinite(v)) ? v : defVal;
}

std::vector<rbc::GlassCardInput> ParseGlassRoiMessage(const std::wstring& json) {
    std::vector<rbc::GlassCardInput> cards;
    if (json.find(L"RBC_GLASS_ROI_SYNC") == std::wstring::npos) return cards;
    size_t arrStart = json.find(L"\"cards\"");
    if (arrStart == std::wstring::npos) return cards;
    size_t cursor = json.find(L'[', arrStart);
    if (cursor == std::wstring::npos) return cards;

    while (cursor < json.size()) {
        size_t objStart = json.find(L'{', cursor);
        if (objStart == std::wstring::npos) break;
        size_t objEnd = json.find(L'}', objStart);
        if (objEnd == std::wstring::npos) break;
        std::wstring slice = json.substr(objStart, objEnd - objStart + 1);
        rbc::GlassCardInput c{};
        c.x = ExtractJsonFloat(slice, L"x", 0.0f);
        c.y = ExtractJsonFloat(slice, L"y", 0.0f);
        c.width = ExtractJsonFloat(slice, L"width", 0.0f);
        c.height = ExtractJsonFloat(slice, L"height", 0.0f);
        c.cornerRadius = std::clamp(ExtractJsonFloat(slice, L"cornerRadius", 18.0f), 0.0f, 128.0f);
        c.bezelWidth = std::clamp(ExtractJsonFloat(slice, L"bezelWidth", 24.0f), 1.0f, 128.0f);
        c.glassDepth = std::clamp(ExtractJsonFloat(slice, L"glassDepth", 30.0f), 0.0f, 128.0f);
        c.profileType = static_cast<uint32_t>(ExtractJsonFloat(slice, L"profileType", 0.0f));
        c.capsuleMergeK = ExtractJsonFloat(slice, L"capsuleMergeK", 0.0f);
        if (c.width > 1.0f && c.height > 1.0f) {
            cards.push_back(c);
        }
        cursor = objEnd + 1;
    }
    return cards;
}

bool LaunchLocalDaemonIfNeeded(std::stop_token stop) {
    rbc::DriverBridgeClient client;
    if (stop.stop_requested()) return false;
    if (client.PingReady(120)) return true;
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) == 0) return false;
    std::wstring dir(exePath);
    size_t slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return false;
    dir.resize(slash);

    const std::wstring candidates[] = {
        dir + L"\\rbc-bridge-daemon.exe",
        dir + L"\\..\\..\\bridge-daemon\\target\\release\\rbc-bridge-daemon.exe",
        dir + L"\\..\\..\\..\\bridge-daemon\\target\\release\\rbc-bridge-daemon.exe",
        dir + L"\\..\\bridge-daemon\\target\\release\\rbc-bridge-daemon.exe",
    };
    std::wstring daemonExe;
    for (const auto& c : candidates) {
        if (GetFileAttributesW(c.c_str()) != INVALID_FILE_ATTRIBUTES) {
            daemonExe = c;
            break;
        }
    }
    if (daemonExe.empty() || stop.stop_requested()) return false;

    if (GetEnvironmentVariableW(L"RBC_WEB_ROOT", nullptr, 0) == 0) {
        const std::wstring webCandidates[] = {
            dir + L"\\web",
            dir + L"\\..\\..\\ui\\web\\dist",
            dir + L"\\..\\..\\..\\ui\\web\\dist",
        };
        for (const auto& w : webCandidates) {
            std::wstring idx = w + L"\\index.html";
            if (GetFileAttributesW(idx.c_str()) != INVALID_FILE_ATTRIBUTES) {
                SetEnvironmentVariableW(L"RBC_WEB_ROOT", w.c_str());
                break;
            }
        }
    }

    std::wstring workDir = daemonExe;
    size_t dSlash = workDir.find_last_of(L"\\/");
    if (dSlash != std::wstring::npos) workDir.resize(dSlash);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(daemonExe.c_str(), nullptr, nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW | DETACHED_PROCESS, nullptr, workDir.c_str(), &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    bool available = false;
    for (int attempt = 0; attempt < 30 && !stop.stop_requested(); ++attempt) {
        available = client.PingReady(100);
        if (available || WaitForSingleObject(pi.hProcess, 100) != WAIT_TIMEOUT) break;
    }
    CloseHandle(pi.hProcess);
    return available;
}

void StartBridgeWorker(HWND hwnd, AppState& state) {
    if (state.bridgeWorker.joinable()) return;
    try {
        state.bridgeWorker = std::jthread([hwnd](std::stop_token stop) {
            bool available = false;
            try { available = LaunchLocalDaemonIfNeeded(stop); } catch (...) {}
            if (!stop.stop_requested()) PostMessageW(hwnd, kBridgeCompleted, available, 0);
        });
    } catch (const std::system_error&) {
        PostMessageW(hwnd, kBridgeCompleted, FALSE, 0);
    }
}

void RestartConsole(HWND hwnd, AppState& state) {
    KillTimer(hwnd, kConsoleLoadTimer);
    KillTimer(hwnd, kConsoleRetryTimer);
    state.console = ConsolePhase::Waiting;
    state.bridgeSettled = false;
    if (state.webViewFailed) InitializeConsoleWebView(hwnd, state);
    StartBridgeWorker(hwnd, state);
}

void ConsoleLoadFailed(HWND hwnd, AppState& state) {
    KillTimer(hwnd, kConsoleLoadTimer);
    if (!state.retriedConsole && !state.webViewFailed) {
        state.retriedConsole = true;
        if (SetTimer(hwnd, kConsoleRetryTimer, kConsoleRetryDelayMs, nullptr)) {
            state.console = ConsolePhase::RetryDelay;
            return;
        }
    }
    state.console = ConsolePhase::Failed;
}

void ConsoleProcessFailed(HWND hwnd, AppState& state, rbc::WebViewHost::ProcessFailure failure) {
    KillTimer(hwnd, kConsoleLoadTimer);
    if (failure == rbc::WebViewHost::ProcessFailure::Browser) {
        // Drop messages from the retired controller before constructing its replacement.
        ++state.webViewGeneration;
        state.webview.Shutdown();
        state.webViewFailed = true;
    }
    // A retiring browser may also report loss of its renderer.
    if (state.console == ConsolePhase::ProcessRetryDelay) return;

    KillTimer(hwnd, kConsoleRetryTimer);
    // A page can acknowledge readiness immediately before crashing again.
    // Only a deliberate reconnect opens another automatic recovery attempt.
    if (!state.retriedWebViewProcess) {
        state.retriedWebViewProcess = true;
        if (SetTimer(hwnd, kConsoleRetryTimer, kConsoleRetryDelayMs, nullptr)) {
            state.console = ConsolePhase::ProcessRetryDelay;
            return;
        }
    }
    state.console = ConsolePhase::Failed;
}

void WatchConsoleLoad(HWND hwnd, AppState& state) {
    state.console = ConsolePhase::Loading;
    if (!SetTimer(hwnd, kConsoleLoadTimer, kConsoleLoadTimeoutMs, nullptr)) ConsoleLoadFailed(hwnd, state);
}

void NavigateConsoleWhenReady(HWND hwnd, AppState& state) {
    if (state.console == ConsolePhase::Waiting && state.bridgeSettled) {
        if (!state.bridgeAvailable || state.webViewFailed) {
            ConsoleLoadFailed(hwnd, state);
        } else if (state.webview.IsReady()) {
            WatchConsoleLoad(hwnd, state);
            if (state.console == ConsolePhase::Loading && !state.webview.Navigate(rbc::kConsoleUrl)) {
                ConsoleLoadFailed(hwnd, state);
            }
        }
    }
    if (state.console != ConsolePhase::Failed || IsIconic(hwnd) || !IsWindowVisible(hwnd)) return;
    state.console = ConsolePhase::Notified;
    if (state.bridgeAvailable && state.webViewFailed) {
        if (MessageBoxW(hwnd, L"内置浏览器未能启动。要在默认浏览器打开控制台吗？",
                        L"RAMBlockCache", MB_YESNO | MB_ICONWARNING) == IDYES && IsWindow(hwnd)) {
            if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd, L"open", rbc::kConsoleUrl, nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
                MessageBoxW(hwnd, L"无法启动默认浏览器。可从托盘菜单重新连接控制台。",
                            L"RAMBlockCache", MB_OK | MB_ICONWARNING);
            }
        }
        return;
    }
    const wchar_t* reason = state.bridgeAvailable
        ? L"控制台页面加载失败。可以重试，或稍后从托盘菜单重新连接。"
        : L"本地桥接服务未就绪。可以重试，或稍后从托盘菜单重新连接。";
    if (MessageBoxW(hwnd, reason, L"RAMBlockCache", MB_RETRYCANCEL | MB_ICONWARNING) == IDRETRY &&
        IsWindow(hwnd) && state.console == ConsolePhase::Notified) {
        state.retriedConsole = false;
        state.retriedWebViewProcess = false;
        RestartConsole(hwnd, state);
    }
}

bool IsWindowFullyOccluded(HWND hwnd) {
    if (IsIconic(hwnd) || !IsWindowVisible(hwnd)) return true;

    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
        return true;
    }

    RECT selfRect{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &selfRect, sizeof(selfRect)))) {
        GetWindowRect(hwnd, &selfRect);
    }

    for (HWND prev = GetWindow(hwnd, GW_HWNDPREV); prev != nullptr; prev = GetWindow(prev, GW_HWNDPREV)) {
        if (!IsWindowVisible(prev) || IsIconic(prev)) continue;
        BOOL prevCloaked = FALSE;
        DwmGetWindowAttribute(prev, DWMWA_CLOAKED, &prevCloaked, sizeof(prevCloaked));
        if (prevCloaked) continue;

        LONG exStyle = GetWindowLongW(prev, GWL_EXSTYLE);
        if ((exStyle & WS_EX_TRANSPARENT) || (exStyle & WS_EX_LAYERED)) continue;

        RECT roughRect{};
        if (GetWindowRect(prev, &roughRect)) {
            if (roughRect.right < selfRect.left || roughRect.left > selfRect.right ||
                roughRect.bottom < selfRect.top || roughRect.top > selfRect.bottom) {
                continue;
            }
        }

        RECT otherRect{};
        if (FAILED(DwmGetWindowAttribute(prev, DWMWA_EXTENDED_FRAME_BOUNDS, &otherRect, sizeof(otherRect)))) {
            otherRect = roughRect;
        }

        if (otherRect.left <= selfRect.left && otherRect.top <= selfRect.top &&
            otherRect.right >= selfRect.right && otherRect.bottom >= selfRect.bottom) {
            return true;
        }
    }
    return false;
}

void ShowTrayContextMenu(HWND hwnd, bool captureExcluded) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING | (captureExcluded ? 0 : MF_CHECKED),
                kCmdToggleDemoMode, L"演示/截图可见模式 (Toggle Demo Capture)");
    AppendMenuW(menu, MF_STRING, kCmdRestartDaemon, L"重新连接本地控制台");
    AppendMenuW(menu, MF_STRING, kCmdResetWindow, L"重置窗口尺寸并居中");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdExit, L"退出 RAMBlockCache Host");

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
}


void RenderOneFrame(AppState& state, HWND hwnd, bool forceMoveDirty, bool syncPresent = true) {
    if (state.inRender || IsIconic(hwnd) || !IsWindowVisible(hwnd)) return;
    state.inRender = true;

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    float dt = static_cast<float>(now.QuadPart - state.lastQpc.QuadPart) /
               static_cast<float>(state.qpcFreq.QuadPart);
    if (dt < 0.0f || dt > 0.1f) dt = 0.016f;
    state.lastQpc = now;

    RECT winRect{};
    GetClientRect(hwnd, &winRect);
    MapWindowPoints(hwnd, nullptr, reinterpret_cast<LPPOINT>(&winRect), 2);

    const bool moved = (winRect.left != state.lastWinX || winRect.top != state.lastWinY);
    state.lastWinX = winRect.left;
    state.lastWinY = winRect.top;

    HMONITOR activeMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (activeMon && GetMonitorInfoW(activeMon, &mi)) {
        if (activeMon != state.currentMonitor) {
            state.currentMonitor = activeMon;
            state.colorInfo = rbc::QueryMonitorColorInfo(activeMon);
            state.InitializeCapture();
        }
    }
    const float relOriginX = static_cast<float>(winRect.left - mi.rcMonitor.left);
    const float relOriginY = static_cast<float>(winRect.top - mi.rcMonitor.top);

    ID3D11ShaderResourceView* desktopSrv = nullptr;
    bool dirty = false;
    const bool isExcluded = state.compositor.IsCaptureExcluded();
    if (isExcluded) {
        state.capture.AcquireLatestFrame(winRect, &desktopSrv, dirty);
        if (desktopSrv != state.lastCleanDesktop.Get()) {
            state.lastCleanDesktop = desktopSrv;
        }
    } else {
        desktopSrv = state.lastCleanDesktop.Get();
        if (!desktopSrv) {
            desktopSrv = state.capture.GetFallbackView();
        }
    }
    dirty |= (isExcluded != state.wasCaptureExcluded);
    state.wasCaptureExcluded = isExcluded;

    if (auto* rtv = state.compositor.GetRenderTarget()) {
        if (state.renderer.RenderFrame(rtv, desktopSrv,
                                       state.capture.GetScreenWidth(), state.capture.GetScreenHeight(),
                                       relOriginX, relOriginY,
                                       state.compositor.GetWidth(), state.compositor.GetHeight(),
                                       state.colorInfo.sdrWhiteScale, dt, dirty || moved || forceMoveDirty)) {
            state.compositor.EndFrameAndPresent(!syncPresent);
            const int curPol = state.renderer.IsDarkPolarity() ? 1 : 0;
            if (state.webview.IsReady() && curPol != state.lastSentPolarity) {
                state.lastSentPolarity = curPol;
                wchar_t msgBuf[192]{};
                swprintf_s(msgBuf,
                           L"{\"type\":\"RBC_APCA_POLARITY\",\"payload\":{\"polarity\":\"%ls\",\"avgLumaY\":%.3f,\"demoVisibleMode\":%ls}}",
                           curPol ? L"dark" : L"light",
                           state.renderer.GetLastAvgLumaY(),
                           state.compositor.IsCaptureExcluded() ? L"false" : L"true");
                state.webview.PostJsonMessage(msgBuf);
            }
        }
    }
    state.inRender = false;
}

void InitializeConsoleWebView(HWND hwnd, AppState& state) {
    state.webViewFailed = false;
    const LPARAM generation = ++state.webViewGeneration;
    if (!state.webview.Initialize(
        hwnd,
        state.compositor.GetDCompDevice(),
        state.compositor.GetWebVisual(),
        [&state, hwnd](const std::wstring& json) {
            if (json.find(L"rbc-window-drag") != std::wstring::npos ||
                json.find(L"rbc-win-drag") != std::wstring::npos) {
                ReleaseCapture();
                SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                return;
            }
            if (json.find(L"rbc-window-control") != std::wstring::npos) {
                if (json.find(L"\"minimize\"") != std::wstring::npos) {
                    ShowWindow(hwnd, SW_MINIMIZE);
                    return;
                }
                if (json.find(L"\"maximize\"") != std::wstring::npos) {
                    ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                    return;
                }
                if (json.find(L"\"close\"") != std::wstring::npos) {
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                    return;
                }
            }
            if (json.find(L"rbc-win-min") != std::wstring::npos) {
                ShowWindow(hwnd, SW_MINIMIZE);
                return;
            }
            if (json.find(L"rbc-win-max") != std::wstring::npos) {
                ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                return;
            }
            if (json.find(L"rbc-win-close") != std::wstring::npos) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
                return;
            }
            if (json == L"\"rbc-entry-failed\"") {
                if (state.console == ConsolePhase::Loading) ConsoleLoadFailed(hwnd, state);
                return;
            }
            if (json.find(L"rbc-web-ready") != std::wstring::npos) {
                // [FIX 2026-12-12] A successful Navigate() only queues the request.
                if (state.console != ConsolePhase::Waiting && state.console != ConsolePhase::ProcessRetryDelay) {
                    KillTimer(hwnd, kConsoleLoadTimer);
                    KillTimer(hwnd, kConsoleRetryTimer);
                    state.console = ConsolePhase::Ready;
                    state.retriedConsole = false;
                }
                state.lastSentPolarity = -1;
                state.webview.PostJsonMessage(
                    IsZoomed(hwnd)
                        ? L"{\"type\":\"rbc-window-state\",\"maximized\":true}"
                        : L"{\"type\":\"rbc-window-state\",\"maximized\":false}");
                RenderOneFrame(state, hwnd, true, false);
                return;
            }
            if (json.find(L"RBC_SET_TRANSLUCENCY") != std::wstring::npos) {
                const float t = std::clamp(ExtractJsonFloat(json, L"value", 0.35f), 0.10f, 0.85f);
                state.renderer.SetUserTranslucency(t);
                RenderOneFrame(state, hwnd, true, false);
                return;
            }
            auto parsed = ParseGlassRoiMessage(json);
            if (!parsed.empty()) {
                state.hasJsGlassCards = true;
                static bool s_sentInitialWinState = false;
                if (!s_sentInitialWinState && state.webview.IsReady()) {
                    s_sentInitialWinState = true;
                    state.webview.PostJsonMessage(
                        IsZoomed(hwnd)
                            ? L"{\"type\":\"rbc-window-state\",\"maximized\":true}"
                            : L"{\"type\":\"rbc-window-state\",\"maximized\":false}");
                }
                state.renderer.UpdateCards(parsed);
            }
        },
        [hwnd, generation](bool ready) { PostMessageW(hwnd, kWebViewCompleted, ready ? TRUE : FALSE, generation); },
        [&state, hwnd](bool starting) {
            if (starting) {
                if (state.console == ConsolePhase::ProcessRetryDelay ||
                    state.console == ConsolePhase::Failed || state.console == ConsolePhase::Notified) return;
                KillTimer(hwnd, kConsoleRetryTimer);
                WatchConsoleLoad(hwnd, state);
            } else if (state.console == ConsolePhase::Loading) {
                ConsoleLoadFailed(hwnd, state);
            }
        },
        [hwnd, generation](rbc::WebViewHost::ProcessFailure failure) {
            PostMessageW(hwnd, kWebViewProcessFailed, static_cast<WPARAM>(failure), generation);
        }
    )) {
        state.webViewFailed = true;
    }
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<AppState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));

    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    case WM_NCCALCSIZE: {
        // Keep the full window as our client area on creation and resize.
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        SIZE minimum = kMinimumWindowSize;
        if (mon && GetMonitorInfoW(mon, &mi)) {
            mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
            mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
            mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
            mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
            minimum = FitToWorkArea(minimum, mi.rcWork);
        }
        mmi->ptMinTrackSize = { minimum.cx, minimum.cy };
        return 0;
    }
    case WM_SETFOCUS: {
        if (state) state->webview.Focus();
        return 0;
    }
    case WM_HOTKEY: {
        if (state && wParam == 1) {
            state->compositor.SetCaptureExclusion(!state->compositor.IsCaptureExcluded());
        }
        return 0;
    }
    case WM_NCHITTEST: {
        if (IsIconic(hwnd)) return HTTRANSPARENT;
        if (!IsZoomed(hwnd)) {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);
            constexpr LONG kBorder = 5;
            const bool left = pt.x < kBorder;
            const bool right = pt.x >= rc.right - kBorder;
            const bool top = pt.y < kBorder && pt.x < rc.right - 140;
            const bool bottom = pt.y >= rc.bottom - kBorder;
            if (top && left) return HTTOPLEFT;
            if (top && right) return HTTOPRIGHT;
            if (bottom && left) return HTBOTTOMLEFT;
            if (bottom && right) return HTBOTTOMRIGHT;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
        }
        return HTCLIENT;
    }
    case WM_ENTERSIZEMOVE: {
        SetTimer(hwnd, kDragTimerId, 16, nullptr);
        return 0;
    }
    case WM_EXITSIZEMOVE: {
        KillTimer(hwnd, kDragTimerId);
        if (state) {
            state->webview.NotifyMoved();
            RenderOneFrame(*state, hwnd, true, false);
        }
        return 0;
    }
    case WM_MOVE: {
        if (state) state->webview.NotifyMoved();
        return 0;
    }
    case WM_TIMER: {
        if (state && wParam == kConsoleLoadTimer) {
            if (state->console == ConsolePhase::Loading) ConsoleLoadFailed(hwnd, *state);
            return 0;
        }
        if (state && wParam == kConsoleRetryTimer) {
            KillTimer(hwnd, kConsoleRetryTimer);
            if (state->console == ConsolePhase::RetryDelay || state->console == ConsolePhase::ProcessRetryDelay) {
                RestartConsole(hwnd, *state);
            }
            return 0;
        }
        if (state && wParam == kDragTimerId) {
            RenderOneFrame(*state, hwnd, true, false);
            return 0;
        }
        break;
    }
    case WM_WINDOWPOSCHANGED: {
        DefWindowProcW(hwnd, msg, wParam, lParam);
        auto* wp = reinterpret_cast<const WINDOWPOS*>(lParam);
        if (state && wp && !(wp->flags & SWP_NOMOVE)) {
            state->webview.NotifyMoved();
            static ULONGLONG s_lastMoveTick = 0;
            ULONGLONG nowTick = GetTickCount64();
            if (nowTick - s_lastMoveTick >= 8) {
                s_lastMoveTick = nowTick;
                RenderOneFrame(*state, hwnd, true, false);
            }
        }
        return 0;
    }
    case WM_ACTIVATE: {
        if (LOWORD(wParam) == WA_INACTIVE) {
            ReleaseCapture();
        }
        return 0;
    }
    case WM_SHOWWINDOW: {
        if (state) {
            const bool showing = (wParam == TRUE) && !IsIconic(hwnd);
            LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
            SetWindowLongPtrW(hwnd, GWL_EXSTYLE, showing ? (ex & ~WS_EX_TRANSPARENT) : (ex | WS_EX_TRANSPARENT));
            state->compositor.SetSuspended(!showing);
            state->webview.SetVisible(showing);
        }
        break;
    }
    case WM_SIZE: {
        if (state) {
            if (wParam == SIZE_MINIMIZED) {
                ReleaseCapture();
                LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                if (!(ex & WS_EX_TRANSPARENT)) {
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex | WS_EX_TRANSPARENT);
                }
                state->webview.SetVisible(false);
                state->compositor.SetSuspended(true);
            } else {
                LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                const bool showing = IsWindowVisible(hwnd) && !IsIconic(hwnd);
                if (showing && (ex & WS_EX_TRANSPARENT)) {
                    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex & ~WS_EX_TRANSPARENT);
                }
                state->compositor.SetSuspended(!showing);
                state->webview.SetVisible(showing);
                uint32_t w = LOWORD(lParam);
                uint32_t h = HIWORD(lParam);
                state->compositor.Resize(w, h);
                state->webview.Resize(w, h);
                state->UpdateFallbackGlass(w, h);
                if (state->webview.IsReady()) {
                    state->webview.PostJsonMessage(
                        IsZoomed(hwnd)
                            ? L"{\"type\":\"rbc-window-state\",\"maximized\":true}"
                            : L"{\"type\":\"rbc-window-state\",\"maximized\":false}");
                }
                RenderOneFrame(*state, hwnd, true, false);
            }
        }
        return 0;
    }
    case WM_DPICHANGED: {
        auto* suggested = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (state) {
            HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            if (mon != state->currentMonitor) {
                state->currentMonitor = mon;
                state->colorInfo = rbc::QueryMonitorColorInfo(mon);
                state->InitializeCapture();
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_MOUSEWHEEL: {
        if (state) {
            state->webview.ForwardMouseMessage(msg, wParam, lParam);
            if (msg == WM_LBUTTONDOWN && state->compositor.GetWidth() > 0 && state->compositor.GetHeight() > 0) {
                float nx = static_cast<float>(GET_X_LPARAM(lParam)) / state->compositor.GetWidth();
                float ny = static_cast<float>(GET_Y_LPARAM(lParam)) / state->compositor.GetHeight();
                state->renderer.InjectWaveImpulse(nx, ny, 0.055f, 0.28f);
            }
        }
        return 0;
    }
    case kTrayMsgId: {
        if (state && (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU)) {
            ShowTrayContextMenu(hwnd, state->compositor.IsCaptureExcluded());
        } else if (LOWORD(lParam) == WM_LBUTTONDBLCLK) {
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
        }
        return 0;
    }
    case kBridgeCompleted:
        if (state) {
            if (state->bridgeWorker.joinable()) state->bridgeWorker.join();
            state->bridgeAvailable = wParam != 0;
            state->bridgeSettled = true;
        }
        return 0;
    case kWebViewCompleted:
        if (state && lParam == state->webViewGeneration) state->webViewFailed = wParam == FALSE;
        return 0;
    case kWebViewProcessFailed:
        if (state && lParam == state->webViewGeneration) {
            ConsoleProcessFailed(hwnd, *state, static_cast<rbc::WebViewHost::ProcessFailure>(wParam));
        }
        return 0;
    case WM_COMMAND: {
        if (state && LOWORD(wParam) == kCmdToggleDemoMode) {
            state->compositor.SetCaptureExclusion(!state->compositor.IsCaptureExcluded());
        } else if (state && LOWORD(wParam) == kCmdRestartDaemon) {
            state->retriedWebViewProcess = false;
            if (state->console == ConsolePhase::Ready || state->console == ConsolePhase::Loading) {
                StartBridgeWorker(hwnd, *state);
            } else {
                state->retriedConsole = false;
                RestartConsole(hwnd, *state);
            }
        } else if (LOWORD(wParam) == kCmdResetWindow) {
            const RECT bounds = DefaultWindowRect(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST));
            ShowWindow(hwnd, SW_RESTORE);
            SetWindowPos(hwnd, nullptr, bounds.left, bounds.top, bounds.right - bounds.left,
                         bounds.bottom - bounds.top, SWP_NOZORDER | SWP_NOACTIVATE);
        } else if (LOWORD(wParam) == kCmdExit) {
            DestroyWindow(hwnd);
        }
        return 0;
    }
    case WM_DESTROY:
        KillTimer(hwnd, kConsoleRetryTimer);
        KillTimer(hwnd, kConsoleLoadTimer);
        if (state) {
            state->bridgeWorker.request_stop();
            state->webview.Shutdown();
        }
        KillTimer(hwnd, kDragTimerId);
        UnregisterHotKey(hwnd, 1);
        if (state && state->trayIcon.cbSize != 0) {
            Shell_NotifyIconW(NIM_DELETE, &state->trayIcon);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInitialized = SUCCEEDED(hrCom);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HICON hBigIcon = static_cast<HICON>(LoadImageW(
        hInst, MAKEINTRESOURCEW(kAppIconId), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    if (!hBigIcon) hBigIcon = LoadIconW(nullptr, IDI_APPLICATION);
    HICON hSmallIcon = static_cast<HICON>(LoadImageW(
        hInst, MAKEINTRESOURCEW(kAppIconId), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (!hSmallIcon) hSmallIcon = hBigIcon;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = hBigIcon;
    wc.hIconSm = hSmallIcon;
    wc.lpszClassName = kWindowClassName;
    RegisterClassExW(&wc);

    AppState state{};
    QueryPerformanceFrequency(&state.qpcFreq);
    QueryPerformanceCounter(&state.lastQpc);

    const RECT initial = DefaultWindowRect(MonitorFromPoint(POINT{}, MONITOR_DEFAULTTOPRIMARY));
    HWND hwnd = CreateWindowExW(
        WS_EX_NOREDIRECTIONBITMAP,
        kWindowClassName,
        L"RAMBlockCache V11.0.300",
        WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU,
        initial.left, initial.top, initial.right - initial.left, initial.bottom - initial.top,
        nullptr, nullptr, hInst, &state
    );
    if (!hwnd) {
        if (comInitialized) CoUninitialize();
        return 1;
    }
    StartBridgeWorker(hwnd, state);

    state.trayIcon.cbSize = sizeof(NOTIFYICONDATAW);
    state.trayIcon.hWnd = hwnd;
    state.trayIcon.uID = 1;
    state.trayIcon.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    state.trayIcon.uCallbackMessage = kTrayMsgId;
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hBigIcon));
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hSmallIcon));
    state.trayIcon.hIcon = hSmallIcon;
    wcscpy_s(state.trayIcon.szTip, L"RAMBlockCache V11.0");
    Shell_NotifyIconW(NIM_ADD, &state.trayIcon);

    state.currentMonitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    state.colorInfo = rbc::QueryMonitorColorInfo(state.currentMonitor);

    RECT client{};
    if (!GetClientRect(hwnd, &client) || client.right <= 0 || client.bottom <= 0 ||
        !state.compositor.Initialize(hwnd, static_cast<uint32_t>(client.right),
                                     static_cast<uint32_t>(client.bottom), state.colorInfo.isHdrActive)) {
        DestroyWindow(hwnd);
        if (comInitialized) CoUninitialize();
        return 2;
    }
    if (!state.InitializeCapture()) {
        OutputDebugStringW(L"[RAMBlockCacheHost] DesktopCapture Initialize failed; falling back to backdrop-only.\n");
    }
    if (!state.renderer.Initialize(state.compositor.GetDevice(), state.compositor.GetContext(), nullptr)) {
        OutputDebugStringW(L"[RAMBlockCacheHost] GlassRenderer Initialize failed; degraded rendering.\n");
    }

    state.UpdateFallbackGlass(state.compositor.GetWidth(), state.compositor.GetHeight());

    RegisterHotKey(hwnd, 1, 0, VK_F9);
    InitializeConsoleWebView(hwnd, state);

    ShowWindow(hwnd, nCmdShow);

    MSG msg{};
    bool running = true;
    bool occluded = false;
    ULONGLONG nextOcclusionCheck = 0;
    constexpr DWORD kOcclusionCheckMs = 120;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;
        NavigateConsoleWhenReady(hwnd, state);
        if (!IsWindow(hwnd)) break;

        if (IsIconic(hwnd) || !IsWindowVisible(hwnd)) {
            if (MsgWaitForMultipleObjectsEx(0, nullptr, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) {
                Sleep(100);
            }
            QueryPerformanceCounter(&state.lastQpc);
            continue;
        }

        const ULONGLONG nowTick = GetTickCount64();
        bool uncovered = false;
        if (nowTick >= nextOcclusionCheck) {
            const bool previouslyOccluded = occluded;
            occluded = IsWindowFullyOccluded(hwnd);
            uncovered = previouslyOccluded && !occluded;
            nextOcclusionCheck = nowTick + kOcclusionCheckMs;
        }
        if (occluded) {
            const auto waitMs = static_cast<DWORD>(nextOcclusionCheck - nowTick);
            if (MsgWaitForMultipleObjectsEx(0, nullptr, waitMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE) == WAIT_FAILED) {
                Sleep(waitMs);
            }
            continue;
        }

        if (!uncovered) {
            WaitForSingleObjectEx(state.compositor.GetFrameWaitable(), 16, TRUE);
        } else {
            QueryPerformanceCounter(&state.lastQpc);
        }
        RenderOneFrame(state, hwnd, uncovered);
    }

    state.webview.Shutdown();
    state.capture.Shutdown();
    if (hBigIcon) DestroyIcon(hBigIcon);
    if (hSmallIcon && hSmallIcon != hBigIcon) DestroyIcon(hSmallIcon);
    if (comInitialized) CoUninitialize();
    return 0;
}
