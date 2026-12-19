#pragma once
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <vector>
#include <cstdint>

namespace rbc {

enum class CaptureBackend {
    None = 0,
    DxgiOutputDuplication
};

class DesktopCaptureService {
public:
    bool Initialize(ID3D11Device* device, HMONITOR monitor, bool hdrEnabled);
    void Shutdown();

    bool AcquireLatestFrame(const RECT& desktopRoiPx,
                            ID3D11ShaderResourceView** outSrv,
                            bool& outDirtyIntersected);

    ID3D11ShaderResourceView* GetFallbackView() const noexcept { return fallbackSrv_.Get(); }
    CaptureBackend GetBackend() const noexcept { return backend_; }
    uint32_t GetScreenWidth() const noexcept { return width_; }
    uint32_t GetScreenHeight() const noexcept { return height_; }
    bool IsRemoteOrFallbackSession() const noexcept { return isRemoteSession_; }

private:
    bool TryOpenDuplication();
    bool InitDxgiDuplication(ID3D11Device* device, HMONITOR monitor);
    void DropDuplication();
    bool CreateFallbackTexture(ID3D11Device* device);
    bool UpdatesIntersect(const RECT& desktopRoiPx, UINT metadataBytes);

    CaptureBackend backend_ = CaptureBackend::None;
    HMONITOR monitor_ = nullptr;
    RECT outputDesktopRect_{};
    DXGI_MODE_ROTATION outputRotation_ = DXGI_MODE_ROTATION_UNSPECIFIED;
    bool hdrEnabled_ = false;
    uint32_t width_ = 1;
    uint32_t height_ = 1;
    bool isRemoteSession_ = false;
    bool frameAcquired_ = false;
    bool hasValidFrame_ = false;
    ULONGLONG nextRetryTick_ = 0;

    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> sharedCopyTex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> sharedCopySrv_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> fallbackTex_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> fallbackSrv_;
    std::vector<uint8_t> dirtyBuffer_;
};

} // namespace rbc
