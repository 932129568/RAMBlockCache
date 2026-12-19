#include "desktop_capture.hpp"
#include <utility>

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

    isRemoteSession_ = GetSystemMetrics(SM_REMOTESESSION) != 0;
    return !isRemoteSession_ && TryOpenDuplication();
}

bool DesktopCaptureService::TryOpenDuplication() {
    constexpr ULONGLONG kRetryDelayMs = 1000;
    const bool opened = InitDxgiDuplication(device_.Get(), monitor_);
    nextRetryTick_ = opened ? 0 : GetTickCount64() + kRetryDelayMs;
    return opened;
}

bool DesktopCaptureService::InitDxgiDuplication(ID3D11Device* device, HMONITOR monitor) {
    ComPtr<IDXGIDevice> dxgiDev;
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgiDev)))) return false;
    ComPtr<IDXGIAdapter> adapter;
    if (FAILED(dxgiDev->GetAdapter(&adapter))) return false;

    for (UINT index = 0; ; ++index) {
        ComPtr<IDXGIOutput> output;
        if (FAILED(adapter->EnumOutputs(index, &output)) || !output) return false;

        DXGI_OUTPUT_DESC desc{};
        if (FAILED(output->GetDesc(&desc)) || desc.Monitor != monitor) continue;

        ComPtr<IDXGIOutput5> output5;
        if (FAILED(output.As(&output5))) return false;

        DXGI_FORMAT formats[] = {
            DXGI_FORMAT_R16G16B16A16_FLOAT,
            DXGI_FORMAT_B8G8R8A8_UNORM
        };
        ComPtr<IDXGIOutputDuplication> duplication;
        if (FAILED(output5->DuplicateOutput1(device, 0, ARRAYSIZE(formats), formats, &duplication))) {
            return false;
        }

        DXGI_OUTDUPL_DESC duplDesc{};
        duplication->GetDesc(&duplDesc);
        D3D11_TEXTURE2D_DESC textureDesc{};
        textureDesc.Width = duplDesc.ModeDesc.Width;
        textureDesc.Height = duplDesc.ModeDesc.Height;
        textureDesc.Format = duplDesc.ModeDesc.Format;
        textureDesc.MipLevels = 1;
        textureDesc.ArraySize = 1;
        textureDesc.SampleDesc = { 1, 0 };
        textureDesc.Usage = D3D11_USAGE_DEFAULT;
        textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&textureDesc, nullptr, &texture))) return false;
        ComPtr<ID3D11ShaderResourceView> view;
        if (FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))) return false;

        width_ = textureDesc.Width;
        height_ = textureDesc.Height;
        outputDesktopRect_ = desc.DesktopCoordinates;
        outputRotation_ = duplDesc.Rotation;
        sharedCopyTex_ = std::move(texture);
        sharedCopySrv_ = std::move(view);
        duplication_ = std::move(duplication);
        backend_ = CaptureBackend::DxgiOutputDuplication;
        return true;
    }
}

bool DesktopCaptureService::UpdatesIntersect(const RECT& desktopRoiPx, UINT metadataBytes) {
    if (metadataBytes == 0 || outputRotation_ != DXGI_MODE_ROTATION_IDENTITY) {
        return true;
    }

    RECT outputRoi = desktopRoiPx;
    OffsetRect(&outputRoi, -outputDesktopRect_.left, -outputDesktopRect_.top);
    if (dirtyBuffer_.size() < metadataBytes) {
        dirtyBuffer_.resize(metadataBytes);
    }

    auto* moves = reinterpret_cast<DXGI_OUTDUPL_MOVE_RECT*>(dirtyBuffer_.data());
    UINT moveBytes = 0;
    if (FAILED(duplication_->GetFrameMoveRects(metadataBytes, moves, &moveBytes)) ||
        moveBytes > metadataBytes || moveBytes % sizeof(*moves) != 0) {
        return true;
    }
    for (UINT i = 0; i < moveBytes / sizeof(*moves); ++i) {
        const auto& move = moves[i];
        const auto& dst = move.DestinationRect;
        const auto& src = move.SourcePoint;
        const RECT sourceRect{src.x, src.y, src.x + (dst.right - dst.left), src.y + (dst.bottom - dst.top)};
        if (RectsIntersect(dst, outputRoi) || RectsIntersect(sourceRect, outputRoi)) {
            return true;
        }
    }

    auto* dirtyRects = reinterpret_cast<RECT*>(dirtyBuffer_.data());
    UINT dirtyBytes = 0;
    if (FAILED(duplication_->GetFrameDirtyRects(metadataBytes, dirtyRects, &dirtyBytes)) ||
        dirtyBytes > metadataBytes || dirtyBytes % sizeof(*dirtyRects) != 0) {
        return true;
    }
    for (UINT i = 0; i < dirtyBytes / sizeof(*dirtyRects); ++i) {
        if (RectsIntersect(dirtyRects[i], outputRoi)) return true;
    }
    return false;
}

bool DesktopCaptureService::AcquireLatestFrame(const RECT& desktopRoiPx,
                                               ID3D11ShaderResourceView** outSrv,
                                               bool& outDirtyIntersected) {
    outDirtyIntersected = false;
    if (!outSrv) return false;

    if (!duplication_ && device_ && !isRemoteSession_ && GetTickCount64() >= nextRetryTick_) {
        TryOpenDuplication();
    }
    if (duplication_) {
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
            outDirtyIntersected = hasValidFrame_;
            DropDuplication();
            nextRetryTick_ = 0;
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
        if (!desktopRes || FAILED(desktopRes.As(&frameTex)) || !sharedCopyTex_) {
            *outSrv = hasValidFrame_ ? sharedCopySrv_.Get() : fallbackSrv_.Get();
            return (*outSrv != nullptr);
        }

        context_->CopyResource(sharedCopyTex_.Get(), frameTex.Get());
        outDirtyIntersected = !hasValidFrame_ || UpdatesIntersect(desktopRoiPx, frameInfo.TotalMetadataBufferSize);
        hasValidFrame_ = true;
        *outSrv = sharedCopySrv_.Get();
        return (*outSrv != nullptr);
    }

    *outSrv = fallbackSrv_.Get();
    return (*outSrv != nullptr);
}

void DesktopCaptureService::DropDuplication() {
    if (duplication_ && frameAcquired_) {
        duplication_->ReleaseFrame();
    }
    frameAcquired_ = false;
    hasValidFrame_ = false;
    duplication_.Reset();
    sharedCopySrv_.Reset();
    sharedCopyTex_.Reset();
    width_ = 1;
    height_ = 1;
    backend_ = CaptureBackend::None;
}

void DesktopCaptureService::Shutdown() {
    DropDuplication();
    nextRetryTick_ = 0;
    fallbackSrv_.Reset();
    fallbackTex_.Reset();
    context_.Reset();
    device_.Reset();
}

} // namespace rbc
