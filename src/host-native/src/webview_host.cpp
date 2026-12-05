#include "webview_host.hpp"
#include <windowsx.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <atomic>

#if defined(RBC_HAS_WEBVIEW2_SDK)
#include <WebView2.h>
#endif

namespace rbc {

namespace {

#if !defined(RBC_HAS_WEBVIEW2_SDK)
typedef enum COREWEBVIEW2_MOUSE_EVENT_KIND {
    COREWEBVIEW2_MOUSE_EVENT_KIND_HORIZONTAL_WHEEL = 0x020E,
    COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOUBLE_CLICK = 0x0203,
    COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_DOWN = 0x0201,
    COREWEBVIEW2_MOUSE_EVENT_KIND_LEFT_BUTTON_UP = 0x0202,
    COREWEBVIEW2_MOUSE_EVENT_KIND_LEAVE = 0x02A3,
    COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOUBLE_CLICK = 0x0209,
    COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_DOWN = 0x0207,
    COREWEBVIEW2_MOUSE_EVENT_KIND_MIDDLE_BUTTON_UP = 0x0208,
    COREWEBVIEW2_MOUSE_EVENT_KIND_MOVE = 0x0200,
    COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOUBLE_CLICK = 0x0206,
    COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_DOWN = 0x0204,
    COREWEBVIEW2_MOUSE_EVENT_KIND_RIGHT_BUTTON_UP = 0x0205,
    COREWEBVIEW2_MOUSE_EVENT_KIND_WHEEL = 0x020A
} COREWEBVIEW2_MOUSE_EVENT_KIND;

typedef enum COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS {
    COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_NONE = 0x0,
    COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_LEFT_BUTTON = 0x0001,
    COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_RIGHT_BUTTON = 0x0002,
    COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_SHIFT = 0x0004,
    COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_CONTROL = 0x0008,
    COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS_MIDDLE_BUTTON = 0x0010
} COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS;

struct COREWEBVIEW2_COLOR { BYTE A, R, G, B; };
struct EventRegistrationToken { __int64 value; };

MIDL_INTERFACE("76ECEACB-0462-4D94-AC83-423A6793775E")
ICoreWebView2 : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE get_Settings(IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Source(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Navigate(LPCWSTR uri) = 0;
    virtual HRESULT STDMETHODCALLTYPE NavigateToString(LPCWSTR htmlContent) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_NavigationStarting(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_NavigationStarting(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ContentLoading(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ContentLoading(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_SourceChanged(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_SourceChanged(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_HistoryChanged(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_HistoryChanged(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_NavigationCompleted(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_NavigationCompleted(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameNavigationStarting(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameNavigationStarting(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameNavigationCompleted(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameNavigationCompleted(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ScriptDialogOpening(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ScriptDialogOpening(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_PermissionRequested(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_PermissionRequested(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ProcessFailed(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ProcessFailed(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE AddScriptToExecuteOnDocumentCreated(LPCWSTR, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveScriptToExecuteOnDocumentCreated(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE ExecuteScript(LPCWSTR, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE CapturePreview(int, IUnknown*, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE Reload(void) = 0;
    virtual HRESULT STDMETHODCALLTYPE PostWebMessageAsJson(LPCWSTR webMessageAsJson) = 0;
    virtual HRESULT STDMETHODCALLTYPE PostWebMessageAsString(LPCWSTR webMessageAsString) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_WebMessageReceived(IUnknown* handler, EventRegistrationToken* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_WebMessageReceived(EventRegistrationToken token) = 0;
};

MIDL_INTERFACE("4D00C0D1-9434-4EB6-8078-8697A560334F")
ICoreWebView2Controller : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE get_IsVisible(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL isVisible) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Bounds(RECT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_Bounds(RECT bounds) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ZoomFactor(double*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_ZoomFactor(double) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_ZoomFactorChanged(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_ZoomFactorChanged(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetBoundsAndZoomFactor(RECT, double) = 0;
    virtual HRESULT STDMETHODCALLTYPE MoveFocus(int) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_MoveFocusRequested(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_MoveFocusRequested(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_GotFocus(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_GotFocus(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_LostFocus(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_LostFocus(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_AcceleratorKeyPressed(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_AcceleratorKeyPressed(EventRegistrationToken) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ParentWindow(HWND*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_ParentWindow(HWND) = 0;
    virtual HRESULT STDMETHODCALLTYPE NotifyParentWindowPositionChanged(void) = 0;
    virtual HRESULT STDMETHODCALLTYPE Close(void) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_CoreWebView2(ICoreWebView2** coreWebView2) = 0;
};

MIDL_INTERFACE("C979903E-D4CA-4228-92EB-47EE3FA96EAB")
ICoreWebView2Controller2 : public ICoreWebView2Controller {
public:
    virtual HRESULT STDMETHODCALLTYPE get_DefaultBackgroundColor(COREWEBVIEW2_COLOR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_DefaultBackgroundColor(COREWEBVIEW2_COLOR backgroundColor) = 0;
};

MIDL_INTERFACE("3DF9B733-B9AE-4A15-86B4-EB9EE9826469")
ICoreWebView2CompositionController : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE get_RootVisualTarget(IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_RootVisualTarget(IUnknown* target) = 0;
    virtual HRESULT STDMETHODCALLTYPE SendMouseInput(COREWEBVIEW2_MOUSE_EVENT_KIND eventKind,
                                                       COREWEBVIEW2_MOUSE_EVENT_VIRTUAL_KEYS virtualKeys,
                                                       UINT32 mouseData,
                                                       POINT point) = 0;
};

MIDL_INTERFACE("B96D755E-0319-4E92-A296-23436F46A1FC")
ICoreWebView2Environment : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND, IUnknown*) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateWebResourceResponse(IUnknown*, int, LPCWSTR, LPCWSTR, IUnknown**) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_BrowserVersionString(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_NewBrowserVersionAvailable(IUnknown*, EventRegistrationToken*) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_NewBrowserVersionAvailable(EventRegistrationToken) = 0;
};

MIDL_INTERFACE("41F3632B-5EF4-404F-AD82-2D606C5A9A21")
ICoreWebView2Environment3 : public ICoreWebView2Environment {
public:
    virtual HRESULT STDMETHODCALLTYPE CreateCoreWebView2CompositionController(HWND parentWindow, IUnknown* handler) = 0;
};

MIDL_INTERFACE("0F99A40C-E962-4207-9E92-E3D542EFF849")
ICoreWebView2WebMessageReceivedEventArgs : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE get_Source(LPWSTR*) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_WebMessageAsJson(LPWSTR* webMessageAsJson) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetWebMessageAsString(LPWSTR*) = 0;
};
#endif

using CreateWebView2EnvFn = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, IUnknown*, IUnknown*);

class WebMessageHandler final : public ICoreWebView2WebMessageReceivedEventHandler {
public:
    explicit WebMessageHandler(WebViewHost::MessageCallback cb) : cb_(std::move(cb)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2WebMessageReceivedEventHandler) {
            *ppv = static_cast<ICoreWebView2WebMessageReceivedEventHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref_;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* args) override {
        if (args && cb_) {
            LPWSTR json = nullptr;
            if (SUCCEEDED(args->get_WebMessageAsJson(&json)) && json) {
                try { cb_(json); } catch (...) {}
                CoTaskMemFree(json);
            }
        }
        return S_OK;
    }
private:
    std::atomic<ULONG> ref_{ 1 };
    WebViewHost::MessageCallback cb_;
};

class CompositionControllerHandler final : public ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler {
public:
    CompositionControllerHandler(HWND hwnd, IDCompositionDevice* dcompDevice, IDCompositionVisual* webVisual,
                                 std::wstring initialUrl, WebViewHost::MessageCallback cb,
                                 Microsoft::WRL::ComPtr<ICoreWebView2Controller>& outCtrl,
                                 Microsoft::WRL::ComPtr<ICoreWebView2CompositionController>& outComp,
                                 Microsoft::WRL::ComPtr<ICoreWebView2>& outWebview,
                                 bool& outReady)
        : hwnd_(hwnd), dcompDevice_(dcompDevice), webVisual_(webVisual), initialUrl_(std::move(initialUrl)),
          cb_(std::move(cb)), outCtrl_(outCtrl), outComp_(outComp), outWebview_(outWebview), outReady_(outReady) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler) {
            *ppv = static_cast<ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref_;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2CompositionController* compCtrl) override {
        if (FAILED(result) || !compCtrl) return result;
        outComp_ = compCtrl;
        compCtrl->put_RootVisualTarget(webVisual_);
        if (SUCCEEDED(compCtrl->QueryInterface(IID_PPV_ARGS(&outCtrl_))) && outCtrl_) {
            Microsoft::WRL::ComPtr<ICoreWebView2Controller2> ctrl2;
            if (SUCCEEDED(outCtrl_.As(&ctrl2)) && ctrl2) {
                ctrl2->put_DefaultBackgroundColor({ 0, 0, 0, 0 });
            }
            RECT rc{};
            GetClientRect(hwnd_, &rc);
            outCtrl_->put_Bounds(rc);
            outCtrl_->put_IsVisible(TRUE);
            outCtrl_->NotifyParentWindowPositionChanged();
            outCtrl_->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
            if (dcompDevice_) {
                dcompDevice_->Commit();
            }
            if (SUCCEEDED(outCtrl_->get_CoreWebView2(&outWebview_)) && outWebview_) {
                EventRegistrationToken tok{};
                auto* msgHandler = new WebMessageHandler(cb_);
                outWebview_->add_WebMessageReceived(msgHandler, &tok);
                msgHandler->Release();
                outWebview_->Navigate(initialUrl_.c_str());
                outReady_ = true;
            }
        }
        return S_OK;
    }
private:
    std::atomic<ULONG> ref_{ 1 };
    HWND hwnd_;
    IDCompositionDevice* dcompDevice_;
    IDCompositionVisual* webVisual_;
    std::wstring initialUrl_;
    WebViewHost::MessageCallback cb_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller>& outCtrl_;
    Microsoft::WRL::ComPtr<ICoreWebView2CompositionController>& outComp_;
    Microsoft::WRL::ComPtr<ICoreWebView2>& outWebview_;
    bool& outReady_;
};

class EnvironmentHandler final : public IUnknown {
public:
    EnvironmentHandler(HWND hwnd, IDCompositionDevice* dcompDevice, IDCompositionVisual* webVisual,
                       std::wstring initialUrl, WebViewHost::MessageCallback cb,
                       Microsoft::WRL::ComPtr<ICoreWebView2Controller>& outCtrl,
                       Microsoft::WRL::ComPtr<ICoreWebView2CompositionController>& outComp,
                       Microsoft::WRL::ComPtr<ICoreWebView2>& outWebview,
                       bool& outReady)
        : hwnd_(hwnd), dcompDevice_(dcompDevice), webVisual_(webVisual), initialUrl_(std::move(initialUrl)),
          cb_(std::move(cb)), outCtrl_(outCtrl), outComp_(outComp), outWebview_(outWebview), outReady_(outReady) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown) {
            *ppv = static_cast<IUnknown*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref_;
        if (r == 0) delete this;
        return r;
    }
    virtual HRESULT STDMETHODCALLTYPE Invoke(HRESULT result, ICoreWebView2Environment* env) {
        if (FAILED(result) || !env) {
            MessageBoxW(
                hwnd_,
                L"未能初始化 Microsoft Edge WebView2 运行时。\n请重新运行安装包中的 OneClick_Install.cmd 自动修复 WebView2 运行时。",
                L"RAMBlockCache",
                MB_OK | MB_ICONERROR
            );
            return result;
        }
        Microsoft::WRL::ComPtr<ICoreWebView2Environment3> env3;
        if (SUCCEEDED(env->QueryInterface(IID_PPV_ARGS(&env3))) && env3) {
            auto* compHandler = new CompositionControllerHandler(
                hwnd_, dcompDevice_, webVisual_, initialUrl_, cb_, outCtrl_, outComp_, outWebview_, outReady_);
            env3->CreateCoreWebView2CompositionController(hwnd_, compHandler);
            compHandler->Release();
        }
        return S_OK;
    }
private:
    std::atomic<ULONG> ref_{ 1 };
    HWND hwnd_;
    IDCompositionDevice* dcompDevice_;
    IDCompositionVisual* webVisual_;
    std::wstring initialUrl_;
    WebViewHost::MessageCallback cb_;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller>& outCtrl_;
    Microsoft::WRL::ComPtr<ICoreWebView2CompositionController>& outComp_;
    Microsoft::WRL::ComPtr<ICoreWebView2>& outWebview_;
    bool& outReady_;
};

std::wstring GetUserDataFolder() {
    wchar_t localAppData[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, localAppData))) {
        return std::wstring(localAppData) + L"\\RAMBlockCache\\WebView2Profile";
    }
    return L"";
}

} // namespace

struct WebViewHost::Impl {
    HMODULE loaderDll = nullptr;
    Microsoft::WRL::ComPtr<ICoreWebView2Controller> controller;
    Microsoft::WRL::ComPtr<ICoreWebView2CompositionController> compController;
    Microsoft::WRL::ComPtr<ICoreWebView2> webview;
};

WebViewHost::WebViewHost() : impl_(new Impl()) {}

WebViewHost::~WebViewHost() {
    Shutdown();
    delete impl_;
}

bool WebViewHost::Initialize(HWND hwnd, IDCompositionDevice* dcompDevice,
                             IDCompositionVisual* webVisual,
                             const std::wstring& initialUrl, MessageCallback onMessage) {
    hwnd_ = hwnd;
    onMessage_ = std::move(onMessage);
    if (!hwnd_ || !webVisual) return false;

    CreateWebView2EnvFn createEnvFn = nullptr;
#if defined(RBC_HAS_WEBVIEW2_SDK)
    createEnvFn = reinterpret_cast<CreateWebView2EnvFn>(&CreateCoreWebView2EnvironmentWithOptions);
#else
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        std::wstring dir(exePath);
        size_t slash = dir.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            std::wstring localLoader = dir.substr(0, slash + 1) + L"WebView2Loader.dll";
            impl_->loaderDll = LoadLibraryW(localLoader.c_str());
        }
    }
    if (!impl_->loaderDll) {
        impl_->loaderDll = LoadLibraryW(L"WebView2Loader.dll");
    }
    if (impl_->loaderDll) {
        createEnvFn = reinterpret_cast<CreateWebView2EnvFn>(
            GetProcAddress(impl_->loaderDll, "CreateCoreWebView2EnvironmentWithOptions"));
    }
#endif
    if (!createEnvFn) {
        MessageBoxW(
            hwnd_,
            L"缺少 WebView2Loader.dll 或 Edge WebView2 运行时。\n请重新运行 OneClick_Install.cmd 以部署运行依赖。",
            L"RAMBlockCache",
            MB_OK | MB_ICONERROR
        );
        return false;
    }

    const std::wstring udf = GetUserDataFolder();
    auto* envHandler = new EnvironmentHandler(
        hwnd_, dcompDevice, webVisual, initialUrl, onMessage_,
        impl_->controller, impl_->compController, impl_->webview, ready_);
    HRESULT hr = createEnvFn(nullptr, udf.empty() ? nullptr : udf.c_str(), nullptr, envHandler);
    envHandler->Release();
    return SUCCEEDED(hr);
}

void WebViewHost::Shutdown() {
    ready_ = false;
    if (impl_->controller) {
        impl_->controller->Close();
        impl_->controller.Reset();
    }
    impl_->compController.Reset();
    impl_->webview.Reset();
    if (impl_->loaderDll) {
        FreeLibrary(impl_->loaderDll);
        impl_->loaderDll = nullptr;
    }
}

void WebViewHost::Focus() {
    if (impl_->controller && ready_) {
        impl_->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    }
}

void WebViewHost::SetVisible(bool visible) {
    if (impl_->controller) {
        impl_->controller->put_IsVisible(visible ? TRUE : FALSE);
    }
}

void WebViewHost::NotifyMoved() {
    if (impl_->controller && ready_) {
        impl_->controller->NotifyParentWindowPositionChanged();
    }
}

void WebViewHost::Resize(uint32_t width, uint32_t height) {
    if (impl_->controller && width > 0 && height > 0) {
        RECT bounds{ 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
        impl_->controller->put_Bounds(bounds);
    }
}

void WebViewHost::PostJsonMessage(const std::wstring& jsonPayload) {
    if (impl_->webview && ready_) {
        impl_->webview->PostWebMessageAsJson(jsonPayload.c_str());
    }
}

void WebViewHost::ForwardMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!impl_->compController || !ready_) return;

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
        ScreenToClient(hwnd_, &pt);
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
