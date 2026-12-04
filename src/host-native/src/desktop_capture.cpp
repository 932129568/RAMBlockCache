#include "desktop_capture.hpp"
#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace rbc {

namespace {
bool RectsIntersect(const RECT& a, const RECT& b) {
    return !(a.right <= b.left || a.left >= b.right || a.bottom <= b.top || a.top >= b.bottom);
}
} // namespace

bool DesktopCaptureService::CreateFallbackTexture(ID3D11Device* device) {
    fallbackSrv_.Reset();
    fallbackTex_.Reset();

    const uint32_t neutralPixel = 0xFF282018u;
    D3D11_TEXTURE2D_DESC td{};
    td.Width = 1;
    td.Height = 1;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc = { 1, 0 };
    td.Usage = D3D11_USAGE_IMMUTABLE;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    D3D11_SUBRESOURCE_DATA initData{};
    initData.pSysMem = &neutralPixel;
    initData.SysMemPitch = sizeof(uint32_t);

    if (FAILED(device->CreateTexture2D(&td, &initData, &fallbackTex_))) return false;
    return SUCCEEDED(device->CreateShaderResourceView(fallbackTex_.Get(), nullptr, &fallbackSrv_));
}

bool DesktopCaptureService::Initialize(ID3D11Device* device, HMONITOR monitor, bool hdrEnabled) {
    Shutdown();
    if (!device) return false;

    device_ = device;
    monitor_ = monitor;
    hdrEnabled_ = hdrEnabled;
    device_->GetImmediateContext(&context_);
    CreateFallbackTexture(device);

    if (GetSystemMetrics(SM_REMOTESESSION) != 0) {
        isRemoteSession_ = true;
        backend_ = CaptureBackend::None;
        return false;
    }

    if (InitDxgiDuplication(device, monitor)) {
        return true;
    }

    backend_ = CaptureBackend::None;
    return false;
}

bool DesktopCaptureService::InitDxgiDuplication(ID3D11Device* device, HMONITOR monitor) {
    ComPtr<IDXGIDevice> dxgiDev;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgiDev)))) return false;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dxgiDev->GetAdapter(&adapter))) return false;

    ComPtr<IDXGIOutput> output;
    for (UINT i = 0; adapter->EnumOutputs(i, &output) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_OUTPUT_DESC desc{};
        if (FAILED(output->GetDesc(&desc))) { output.Reset(); continue; }
        if (desc.Monitor == monitor) {
            ComPtr<IDXGIOutput5> out5;
            if (SUCCEEDED(output.As(&out5))) {
                DXGI_FORMAT formats[] = {
                    DXGI_FORMAT_R16G16B16A16_FLOAT,
                    DXGI_FORMAT_B8G8R8A8_UNORM
                };
                if (SUCCEEDED(out5->DuplicateOutput1(device, 0, 2, formats, &duplication_))) {
                    DXGI_OUTDUPL_DESC duplDesc{};
                    duplication_->GetDesc(&duplDesc);
                    width_ = (duplDesc.ModeDesc.Width > 0) ? duplDesc.ModeDesc.Width : 1;
                    height_ = (duplDesc.ModeDesc.Height > 0) ? duplDesc.ModeDesc.Height : 1;

                    D3D11_TEXTURE2D_DESC td{};
                    td.Width = width_;
                    td.Height = height_;
                    td.MipLevels = 1;
                    td.ArraySize = 1;
                    td.Format = duplDesc.ModeDesc.Format;
                    td.SampleDesc = { 1, 0 };
                    td.Usage = D3D11_USAGE_DEFAULT;
                    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

                    if (SUCCEEDED(device->CreateTexture2D(&td, nullptr, &sharedCopyTex_)) &&
                        SUCCEEDED(device->CreateShaderResourceView(sharedCopyTex_.Get(), nullptr, &sharedCopySrv_))) {
                        backend_ = CaptureBackend::DxgiOutputDuplication;
                        hasValidFrame_ = false;
                        return true;
                    }
                }
            }
        }
        output.Reset();
    }
    return false;
}

bool DesktopCaptureService::AcquireLatestFrame(const RECT& roiPx,
                                               ID3D11ShaderResourceView** outSrv,
                                               bool& outDirtyIntersected) {
    outDirtyIntersected = false;
    if (!outSrv) return false;

    if (backend_ == CaptureBackend::DxgiOutputDuplication && duplication_) {
        if (frameAcquired_) {
            duplication_->ReleaseFrame();
            frameAcquired_ = false;
        }
        DXGI_OUTDUPL_FRAME_INFO frameInfo{};
        ComPtr<IDXGIResource> desktopRes;
        HRESULT hr = duplication_->AcquireNextFrame(0, &frameInfo, &desktopRes);
        if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
            outDirtyIntersected = false;
            *outSrv = (hasValidFrame_ && sharedCopySrv_) ? sharedCopySrv_.Get() : fallbackSrv_.Get();
            return (*outSrv != nullptr);
        }
        if (hr == DXGI_ERROR_ACCESS_LOST) {
            duplication_.Reset();
            const bool reinitOk = InitDxgiDuplication(device_.Get(), monitor_);
            outDirtyIntersected = reinitOk;
            *outSrv = fallbackSrv_.Get();
            return (*outSrv != nullptr);
        }
        if (FAILED(hr)) {
            *outSrv = fallbackSrv_.Get();
            return (*outSrv != nullptr);
        }

        frameAcquired_ = true;
        if (frameInfo.LastPresentTime.QuadPart == 0 && frameInfo.AccumulatedFrames == 0 && hasValidFrame_) {
            outDirtyIntersected = false;
            *outSrv = sharedCopySrv_.Get();
            return (*outSrv != nullptr);
        }
        ComPtr<ID3D11Texture2D> frameTex;
        if (SUCCEEDED(desktopRes.As(&frameTex)) && sharedCopyTex_) {
            context_->CopyResource(sharedCopyTex_.Get(), frameTex.Get());
            hasValidFrame_ = true;
        }

        if (frameInfo.TotalMetadataBufferSize > 0) {
            if (dirtyBuffer_.size() < frameInfo.TotalMetadataBufferSize) {
                dirtyBuffer_.resize(frameInfo.TotalMetadataBufferSize);
            }
            UINT moveBytes = 0;
            duplication_->GetFrameMoveRects(static_cast<UINT>(dirtyBuffer_.size()),
                                            reinterpret_cast<DXGI_OUTDUPL_MOVE_RECT*>(dirtyBuffer_.data()),
                                            &moveBytes);
            UINT dirtyBytes = 0;
            if (SUCCEEDED(duplication_->GetFrameDirtyRects(static_cast<UINT>(dirtyBuffer_.size()),
                                                           reinterpret_cast<RECT*>(dirtyBuffer_.data()),
                                                           &dirtyBytes))) {
                const UINT rectCount = dirtyBytes / sizeof(RECT);
                const auto* rects = reinterpret_cast<const RECT*>(dirtyBuffer_.data());
                for (UINT i = 0; i < rectCount; ++i) {
                    if (RectsIntersect(rects[i], roiPx)) {
                        outDirtyIntersected = true;
                        break;
                    }
                }
            } else {
                outDirtyIntersected = true;
            }
        } else {
            outDirtyIntersected = true;
        }

        *outSrv = sharedCopySrv_.Get();
        return (*outSrv != nullptr);
    }

    *outSrv = fallbackSrv_.Get();
    return (*outSrv != nullptr);
}

void DesktopCaptureService::Shutdown() {
    if (duplication_ && frameAcquired_) {
        duplication_->ReleaseFrame();
        frameAcquired_ = false;
    }
    hasValidFrame_ = false;
    sharedCopySrv_.Reset();
    sharedCopyTex_.Reset();
    fallbackSrv_.Reset();
    fallbackTex_.Reset();
    duplication_.Reset();
    backend_ = CaptureBackend::None;
}

} // namespace rbc
