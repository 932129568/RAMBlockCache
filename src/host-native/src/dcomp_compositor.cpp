#include "dcomp_compositor.hpp"

namespace rbc {

bool DCompCompositor::Initialize(HWND hwnd, uint32_t width, uint32_t height, bool hdrEnabled) {
    hwnd_ = hwnd;
    width_ = (width > 0) ? width : 1;
    height_ = (height > 0) ? height : 1;
    hdrEnabled_ = hdrEnabled;

    DWORD cornerPref = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &cornerPref, sizeof(cornerPref));

    SetCaptureExclusion(true);

    UINT createFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
    createFlags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createFlags,
                                 levels, 2, D3D11_SDK_VERSION, &device_, nullptr, &context_))) {
        return false;
    }

    ComPtr<IDXGIDevice> dxgiDev;
    device_.As(&dxgiDev);
    ComPtr<IDXGIAdapter> adapter;
    dxgiDev->GetAdapter(&adapter);
    ComPtr<IDXGIFactory2> factory;
    adapter->GetParent(IID_PPV_ARGS(&factory));

    DXGI_SWAP_CHAIN_DESC1 scDesc{};
    scDesc.Width = width_;
    scDesc.Height = height_;
    scDesc.Format = hdrEnabled_ ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM;
    scDesc.SampleDesc = { 1, 0 };
    scDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scDesc.BufferCount = 2;
    scDesc.Scaling = DXGI_SCALING_STRETCH;
    scDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    scDesc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    scDesc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    ComPtr<IDXGISwapChain1> sc1;
    if (FAILED(factory->CreateSwapChainForComposition(device_.Get(), &scDesc, nullptr, &sc1))) {
        return false;
    }
    sc1.As(&swapChain_);
    swapChain_->SetMaximumFrameLatency(1);
    frameWaitable_ = swapChain_->GetFrameLatencyWaitableObject();

    if (hdrEnabled_) {
        ComPtr<IDXGISwapChain3> sc3;
        if (SUCCEEDED(swapChain_.As(&sc3))) {
            sc3->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709);
        }
    }

    if (!CreateBackbufferRtv()) return false;

    if (FAILED(DCompositionCreateDevice(dxgiDev.Get(), IID_PPV_ARGS(&dcompDevice_)))) {
        return false;
    }
    if (FAILED(dcompDevice_->CreateTargetForHwnd(hwnd_, TRUE, &dcompTarget_)) || !dcompTarget_ ||
        FAILED(dcompDevice_->CreateVisual(&rootVisual_)) || !rootVisual_ ||
        FAILED(dcompDevice_->CreateVisual(&glassVisual_)) || !glassVisual_ ||
        FAILED(dcompDevice_->CreateVisual(&webVisual_)) || !webVisual_) {
        return false;
    }
    if (FAILED(glassVisual_->SetContent(swapChain_.Get()))) return false;
    glassVisual_->SetOffsetX(0.0f);
    glassVisual_->SetOffsetY(0.0f);
    if (FAILED(rootVisual_->AddVisual(glassVisual_.Get(), FALSE, nullptr)) ||
        FAILED(rootVisual_->AddVisual(webVisual_.Get(), TRUE, glassVisual_.Get())) ||
        FAILED(dcompTarget_->SetRoot(rootVisual_.Get())) ||
        FAILED(dcompDevice_->Commit())) {
        return false;
    }
    return true;
}

bool DCompCompositor::CreateBackbufferRtv() {
    rtv_.Reset();
    ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) {
        return false;
    }
    return SUCCEEDED(device_->CreateRenderTargetView(backBuffer.Get(), nullptr, &rtv_));
}

void DCompCompositor::Resize(uint32_t width, uint32_t height) {
    // [FIX 309] WM_SIZE arrives synchronously inside CreateWindowExW before Initialize() runs
    if (!context_ || !swapChain_ || width == 0 || height == 0 || (width == width_ && height == height_)) return;
    width_ = width;
    height_ = height;
    context_->OMSetRenderTargets(0, nullptr, nullptr);
    rtv_.Reset();

    if (SUCCEEDED(swapChain_->ResizeBuffers(2, width_, height_, DXGI_FORMAT_UNKNOWN,
                                            DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT))) {
        swapChain_->SetSourceSize(width_, height_);
        if (CreateBackbufferRtv() && dcompDevice_) {
            dcompDevice_->Commit();
        }
    }
}

void DCompCompositor::SetSuspended(bool suspended) {
    if (!dcompTarget_ || !dcompDevice_) return;
    dcompTarget_->SetRoot(suspended ? nullptr : rootVisual_.Get());
    dcompDevice_->Commit();
}

void DCompCompositor::SetCaptureExclusion(bool excludeSelf) {
    captureExcluded_ = excludeSelf;
    SetWindowDisplayAffinity(hwnd_, excludeSelf ? 0x00000011u : 0x00000000u);
}

bool DCompCompositor::BeginFrame(ID3D11RenderTargetView** outRtv) {
    if (!rtv_) return false;
    const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    context_->ClearRenderTargetView(rtv_.Get(), clearColor);
    context_->OMSetRenderTargets(1, rtv_.GetAddressOf(), nullptr);
    *outRtv = rtv_.Get();
    return true;
}

void DCompCompositor::EndFrameAndPresent(bool syncIntervalZero) {
    swapChain_->Present(syncIntervalZero ? 0 : 1, 0);
}

} // namespace rbc
