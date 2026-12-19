#pragma once
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <dcomp.h>
#include <dwmapi.h>
#include <wrl/client.h>
#include <cstdint>

namespace rbc {

using Microsoft::WRL::ComPtr;

class DCompCompositor {
public:
    bool Initialize(HWND hwnd, uint32_t width, uint32_t height, bool hdrEnabled);
    void Resize(uint32_t width, uint32_t height);
    void SetSuspended(bool suspended);
    void SetCaptureExclusion(bool excludeSelf);
    bool IsCaptureExcluded() const noexcept { return captureExcluded_; }

    ID3D11RenderTargetView* GetRenderTarget() const noexcept { return rtv_.Get(); }
    void EndFrameAndPresent(bool syncIntervalZero);

    ID3D11Device* GetDevice() const noexcept { return device_.Get(); }
    ID3D11DeviceContext* GetContext() const noexcept { return context_.Get(); }
    IDCompositionDevice* GetDCompDevice() const noexcept { return dcompDevice_.Get(); }
    IDCompositionVisual* GetWebVisual() const noexcept { return webVisual_.Get(); }
    HANDLE GetFrameWaitable() const noexcept { return frameWaitable_; }
    uint32_t GetWidth() const noexcept { return width_; }
    uint32_t GetHeight() const noexcept { return height_; }
    bool IsHdr() const noexcept { return hdrEnabled_; }

private:
    bool CreateBackbufferRtv();

    HWND hwnd_ = nullptr;
    uint32_t width_ = 0;
    uint32_t height_ = 0;
    bool hdrEnabled_ = false;
    bool captureExcluded_ = true;
    HANDLE frameWaitable_ = nullptr;

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGISwapChain2> swapChain_;
    ComPtr<ID3D11RenderTargetView> rtv_;
    ComPtr<IDCompositionDevice> dcompDevice_;
    ComPtr<IDCompositionTarget> dcompTarget_;
    ComPtr<IDCompositionVisual> rootVisual_;
    ComPtr<IDCompositionVisual> glassVisual_;
    ComPtr<IDCompositionVisual> webVisual_;
};

} // namespace rbc
