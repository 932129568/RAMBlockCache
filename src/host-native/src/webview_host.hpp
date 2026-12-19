#pragma once
#include <windows.h>
#include <dcomp.h>
#include <string>
#include <functional>
#include <memory>
#include <cstdint>

namespace rbc {

inline constexpr wchar_t kConsoleUrl[] = L"http://127.0.0.1:5199/";

class WebViewHost {
public:
    enum class ProcessFailure { Renderer, Browser };
    using MessageCallback = std::function<void(const std::wstring& jsonPayload)>;
    using CompletionCallback = std::function<void(bool ready)>;
    using NavigationCallback = std::function<void(bool starting)>;
    using ProcessFailureCallback = std::function<void(ProcessFailure failure)>;

    WebViewHost();
    ~WebViewHost();
    WebViewHost(const WebViewHost&) = delete;
    WebViewHost& operator=(const WebViewHost&) = delete;

    bool Initialize(HWND hwnd, IDCompositionDevice* dcompDevice, IDCompositionVisual* webVisual,
                    MessageCallback onMessage, CompletionCallback onComplete,
                    NavigationCallback onNavigation, ProcessFailureCallback onProcessFailure);
    void Shutdown();
    bool Navigate(const std::wstring& url);
    void Resize(uint32_t width, uint32_t height);
    void SetVisible(bool visible);
    void NotifyMoved();
    void Focus();
    void PostJsonMessage(const std::wstring& jsonPayload);
    void ForwardMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    bool IsReady() const noexcept;

private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

} // namespace rbc
