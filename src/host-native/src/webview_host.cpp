#include "webview_host.hpp"
#include <WebView2.h>
#include <windowsx.h>
#include <shlobj.h>
#include <wrl.h>
#include <optional>
#include <string_view>
#include <utility>

namespace rbc {

namespace {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using CreateWebView2EnvFn = decltype(&CreateCoreWebView2EnvironmentWithOptions);

struct CoTaskString {
    LPWSTR value = nullptr;
    ~CoTaskString() { CoTaskMemFree(value); }

    std::wstring_view View() const noexcept {
        return value ? std::wstring_view(value) : std::wstring_view();
    }
};

// The trailing slash anchors the complete loopback authority, including the port.
bool IsConsoleUrl(std::wstring_view url) noexcept {
    return url.starts_with(kConsoleUrl);
}

std::wstring_view DocumentUri(std::wstring_view uri) noexcept {
    return uri.substr(0, uri.find(L'#'));
}

std::wstring GetUserDataFolder() {
    wchar_t localAppData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))) {
        return std::wstring(localAppData) + L"\\RAMBlockCache\\WebView2Profile";
    }
    return {};
}

#if !defined(RBC_WEBVIEW2_STATIC_LOADER)
HMODULE LoadWebView2Loader() {
    wchar_t executable[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, executable, ARRAYSIZE(executable));
    if (length && length < ARRAYSIZE(executable)) {
        const std::wstring_view path(executable, length);
        const size_t slash = path.find_last_of(L"\\/");
        if (slash != std::wstring_view::npos) {
            const std::wstring loader = std::wstring(path.substr(0, slash + 1)) + L"WebView2Loader.dll";
            if (auto module = LoadLibraryExW(loader.c_str(), nullptr,
                    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)) {
                return module;
            }
        }
    }
    return LoadLibraryExW(L"WebView2Loader.dll", nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
}
#endif

} // namespace

struct WebViewHost::Impl : std::enable_shared_from_this<WebViewHost::Impl> {
    HWND hwnd = nullptr;
    ComPtr<IDCompositionDevice> device;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2CompositionController> compController;
    ComPtr<ICoreWebView2> webview;
    std::shared_ptr<void> loader;
    MessageCallback onMessage;
    CompletionCallback onComplete;
    NavigationCallback onNavigation;
    ProcessFailureCallback onProcessFailure;
    std::optional<EventRegistrationToken> messageToken;
    std::optional<EventRegistrationToken> startingToken;
    std::optional<EventRegistrationToken> contentToken;
    std::optional<EventRegistrationToken> completedToken;
    std::optional<EventRegistrationToken> processFailureToken;
    std::optional<UINT64> navigationId;
    bool ready = false;
    bool closing = false;
    bool acceptingMessages = false;

    void FinishInitialization(HRESULT result) {
        if (closing) return;
        ready = SUCCEEDED(result);
        auto callback = std::move(onComplete);
        if (!ready) Close();
        if (callback) {
            try { callback(SUCCEEDED(result)); } catch (...) {}
        }
    }

    void ReportNavigation(bool starting) {
        if (onNavigation) {
            try { onNavigation(starting); } catch (...) {}
        }
    }

    HRESULT AttachController(ICoreWebView2CompositionController* composition) {
        if (!composition) return E_POINTER;
        compController = composition;

        HRESULT result = compController.As(&controller);
        if (FAILED(result)) return result;
        result = compController->put_RootVisualTarget(visual.Get());
        if (FAILED(result)) return result;

        ComPtr<ICoreWebView2Controller2> controller2;
        result = controller.As(&controller2);
        if (FAILED(result)) return result;
        result = controller2->put_DefaultBackgroundColor({ 0, 0, 0, 0 });
        if (FAILED(result)) return result;

        RECT bounds{};
        if (!GetClientRect(hwnd, &bounds)) return E_FAIL;
        result = controller->put_Bounds(bounds);
        if (FAILED(result)) return result;
        const bool visible = IsWindowVisible(hwnd) && !IsIconic(hwnd);
        result = controller->put_IsVisible(visible ? TRUE : FALSE);
        if (FAILED(result)) return result;
        result = controller->get_CoreWebView2(&webview);
        if (FAILED(result)) return result;
        if (!webview) return E_POINTER;

        result = RegisterEvents();
        if (FAILED(result)) return result;
        result = device->Commit();
        if (FAILED(result)) return result;

        controller->NotifyParentWindowPositionChanged();
        if (visible) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return S_OK;
    }

    HRESULT RegisterEvents() {
        const auto weak = weak_from_this();
        auto starting = Callback<ICoreWebView2NavigationStartingEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
                const auto session = weak.lock();
                if (!session || session->closing || !args) return S_OK;
                CoTaskString uri;
                if (FAILED(args->get_Uri(&uri.value)) || !IsConsoleUrl(uri.View())) {
                    return args->put_Cancel(TRUE);
                }

                UINT64 id = 0;
                const HRESULT result = args->get_NavigationId(&id);
                if (FAILED(result)) {
                    args->put_Cancel(TRUE);
                    return result;
                }
                // Redirects repeat NavigationStarting with the same ID.
                if (session->navigationId == id) return S_OK;
                session->navigationId = id;
                session->acceptingMessages = false;
                session->ReportNavigation(true);
                return S_OK;
            });
        auto content = Callback<ICoreWebView2ContentLoadingEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2ContentLoadingEventArgs* args) -> HRESULT {
                const auto session = weak.lock();
                if (!session || session->closing || !args) return S_OK;
                UINT64 id = 0;
                BOOL isErrorPage = TRUE;
                if (SUCCEEDED(args->get_NavigationId(&id)) && session->navigationId == id &&
                    SUCCEEDED(args->get_IsErrorPage(&isErrorPage))) {
                    session->acceptingMessages = !isErrorPage;
                }
                return S_OK;
            });
        auto completed = Callback<ICoreWebView2NavigationCompletedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                const auto session = weak.lock();
                if (!session || session->closing || !args) return S_OK;
                UINT64 id = 0;
                if (FAILED(args->get_NavigationId(&id)) || session->navigationId != id) return S_OK;
                session->navigationId.reset();
                BOOL success = FALSE;
                const HRESULT result = args->get_IsSuccess(&success);
                if (FAILED(result) || !success) {
                    session->acceptingMessages = false;
                    session->ReportNavigation(false);
                }
                return S_OK;
            });
        auto message = Callback<ICoreWebView2WebMessageReceivedEventHandler>(
            [weak](ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
                const auto session = weak.lock();
                if (!session || session->closing || !session->acceptingMessages ||
                    !session->onMessage || !sender || !args) return S_OK;

                CoTaskString origin;
                CoTaskString current;
                if (FAILED(args->get_Source(&origin.value)) || !IsConsoleUrl(origin.View()) ||
                    FAILED(sender->get_Source(&current.value)) ||
                    DocumentUri(current.View()) != DocumentUri(origin.View())) return S_OK;

                CoTaskString json;
                if (SUCCEEDED(args->get_WebMessageAsJson(&json.value)) && json.value) {
                    try { session->onMessage(json.value); } catch (...) {}
                }
                return S_OK;
            });
        auto processFailed = Callback<ICoreWebView2ProcessFailedEventHandler>(
            [weak](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* args) -> HRESULT {
                const auto session = weak.lock();
                if (!session || session->closing || !args) return S_OK;
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                const HRESULT result = args->get_ProcessFailedKind(&kind);
                if (FAILED(result)) return result;
                const bool browserExited = kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED;
                if (!browserExited && kind != COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) return S_OK;
                session->acceptingMessages = false;
                session->navigationId.reset();
                if (browserExited) session->ready = false;
                if (session->onProcessFailure) {
                    try {
                        session->onProcessFailure(browserExited ? ProcessFailure::Browser : ProcessFailure::Renderer);
                    } catch (...) {}
                }
                return S_OK;
            });
        if (!starting || !content || !completed || !message || !processFailed) return E_OUTOFMEMORY;

        EventRegistrationToken token{};
        HRESULT result = webview->add_NavigationStarting(starting.Get(), &token);
        if (FAILED(result)) return result;
        startingToken = token;
        result = webview->add_ContentLoading(content.Get(), &token);
        if (FAILED(result)) return result;
        contentToken = token;
        result = webview->add_NavigationCompleted(completed.Get(), &token);
        if (FAILED(result)) return result;
        completedToken = token;
        result = webview->add_WebMessageReceived(message.Get(), &token);
        if (FAILED(result)) return result;
        messageToken = token;
        result = webview->add_ProcessFailed(processFailed.Get(), &token);
        if (FAILED(result)) return result;
        processFailureToken = token;
        return S_OK;
    }

    void Close() {
        if (closing) return;
        closing = true;
        ready = false;
        acceptingMessages = false;
        if (webview) {
            if (processFailureToken) webview->remove_ProcessFailed(*processFailureToken);
            if (messageToken) webview->remove_WebMessageReceived(*messageToken);
            if (completedToken) webview->remove_NavigationCompleted(*completedToken);
            if (contentToken) webview->remove_ContentLoading(*contentToken);
            if (startingToken) webview->remove_NavigationStarting(*startingToken);
        }
        if (controller) controller->Close();
        webview.Reset();
        controller.Reset();
        compController.Reset();
    }
};

WebViewHost::WebViewHost() = default;

WebViewHost::~WebViewHost() {
    Shutdown();
}

bool WebViewHost::Initialize(HWND hwnd, IDCompositionDevice* dcompDevice,
                            IDCompositionVisual* webVisual, MessageCallback onMessage,
                            CompletionCallback onComplete, NavigationCallback onNavigation,
                            ProcessFailureCallback onProcessFailure) {
    Shutdown();
    if (!hwnd || !dcompDevice || !webVisual) return false;

    auto session = std::make_shared<Impl>();
    session->hwnd = hwnd;
    session->device = dcompDevice;
    session->visual = webVisual;
    session->onMessage = std::move(onMessage);
    session->onComplete = std::move(onComplete);
    session->onNavigation = std::move(onNavigation);
    session->onProcessFailure = std::move(onProcessFailure);

    CreateWebView2EnvFn createEnv = nullptr;
#if defined(RBC_WEBVIEW2_STATIC_LOADER)
    createEnv = &CreateCoreWebView2EnvironmentWithOptions;
#else
    const auto module = LoadWebView2Loader();
    if (!module) return false;
    session->loader = std::shared_ptr<void>(module, [](HMODULE loaded) { FreeLibrary(loaded); });
    createEnv = reinterpret_cast<CreateWebView2EnvFn>(
        GetProcAddress(module, "CreateCoreWebView2EnvironmentWithOptions"));
    if (!createEnv) return false;
#endif

    const std::weak_ptr<Impl> weak = session;
    auto environment = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [weak, loader = session->loader](HRESULT result, ICoreWebView2Environment* env) -> HRESULT {
            // Keep the dynamic loader alive if this completion outlives Shutdown.
            (void)loader;
            const auto active = weak.lock();
            if (!active || active->closing) return S_OK;
            if (SUCCEEDED(result)) {
                ComPtr<ICoreWebView2Environment3> env3;
                result = env ? env->QueryInterface(IID_PPV_ARGS(&env3)) : E_POINTER;
                if (SUCCEEDED(result)) {
                    auto controller = Callback<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler>(
                        [weak](HRESULT initResult, ICoreWebView2CompositionController* composition) -> HRESULT {
                            const auto current = weak.lock();
                            if (!current || current->closing) return S_OK;
                            if (SUCCEEDED(initResult)) initResult = current->AttachController(composition);
                            current->FinishInitialization(initResult);
                            return S_OK;
                        });
                    result = controller ? env3->CreateCoreWebView2CompositionController(active->hwnd, controller.Get())
                                        : E_OUTOFMEMORY;
                }
            }
            if (FAILED(result)) active->FinishInitialization(result);
            return S_OK;
        });
    if (!environment) return false;

    impl_ = session;
    const std::wstring folder = GetUserDataFolder();
    const HRESULT result = createEnv(nullptr, folder.empty() ? nullptr : folder.c_str(),
                                     nullptr, environment.Get());
    if (FAILED(result)) {
        Shutdown();
        return false;
    }
    return true;
}

bool WebViewHost::IsReady() const noexcept {
    return impl_ && impl_->ready;
}

bool WebViewHost::Navigate(const std::wstring& url) {
    return IsReady() && IsConsoleUrl(url) && SUCCEEDED(impl_->webview->Navigate(url.c_str()));
}

void WebViewHost::Shutdown() {
    auto session = std::move(impl_);
    if (session) session->Close();
}

void WebViewHost::Focus() {
    if (IsReady()) {
        impl_->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }
}

void WebViewHost::SetVisible(bool visible) {
    if (IsReady()) impl_->controller->put_IsVisible(visible ? TRUE : FALSE);
}

void WebViewHost::NotifyMoved() {
    if (IsReady()) impl_->controller->NotifyParentWindowPositionChanged();
}

void WebViewHost::Resize(uint32_t width, uint32_t height) {
    if (IsReady() && width > 0 && height > 0) {
        RECT bounds{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        impl_->controller->put_Bounds(bounds);
    }
}

void WebViewHost::PostJsonMessage(const std::wstring& jsonPayload) {
    if (IsReady() && impl_->acceptingMessages) {
        impl_->webview->PostWebMessageAsJson(jsonPayload.c_str());
    }
}


void WebViewHost::ForwardMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!IsReady()) return;

    COREWEBVIEW2_MOUSE_EVENT_KIND kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE;
    UINT32 mouseData = 0;
    POINT pt{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

    switch (msg) {
    case WM_MOUSEMOVE:   kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE; break;
    case WM_LBUTTONDOWN: kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN; break;
    case WM_LBUTTONUP:   kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP; break;
    case WM_RBUTTONDOWN: kind = COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN; break;
    case WM_RBUTTONUP:   kind = COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP; break;
    case WM_MBUTTONDOWN: kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN; break;
    case WM_MBUTTONUP:   kind = COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP; break;
    case WM_MOUSELEAVE:  kind = COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE; break;
    case WM_MOUSEWHEEL:
        kind = COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL;
        mouseData = GET_WHEEL_DELTA_WPARAM(wParam);
        ScreenToClient(impl_->hwnd, &pt);
        break;
    default:
        return;
    }

    int vk = COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE;
    if (wParam & MK_LBUTTON) vk |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_LEFT_BUTTON;
    if (wParam & MK_RBUTTON) vk |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_RIGHT_BUTTON;
    if (wParam & MK_SHIFT)   vk |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_SHIFT;
    if (wParam & MK_CONTROL) vk |= COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL;

    impl_->compController->SendMouseInput(
        kind,
        static_cast<COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS>(vk),
        mouseData,
        pt
    );
}

} // namespace rbc
