#pragma once
#include <windows.h>
#include <dcomp.h>
#include <string>
#include <functional>
#include <cstdint>

namespace rbc {

class WebViewHost {
public:
    using MessageCallback = std::function<void(const std::wstring& jsonPayload)>;

    WebViewHost();
    ~WebViewHost();

    bool Initialize(HWND hwnd, IDCompositionDevice* dcompDevice, IDCompositionVisual* webVisual,
                    const std::wstring& initialUrl, MessageCallback onMessage);
    void Shutdown();
    void Resize(uint32_t width, uint32_t height);
    void SetVisible(bool visible);
    void NotifyMoved();
    void Focus();
    void PostJsonMessage(const std::wstring& jsonPayload);
    void ForwardMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    bool IsReady() const noexcept { return ready_; }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    HWND hwnd_ = nullptr;
    bool ready_ = false;
    MessageCallback onMessage_;
};

} // namespace rbc
