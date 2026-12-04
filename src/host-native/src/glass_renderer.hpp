#pragma once
#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <cstdint>

namespace rbc {

enum class QualityTier : uint8_t {
    Minimal  = 0,
    Standard = 1,
    Premium  = 2
};

struct GlassCardInput {
    float x, y, width, height;
    float cornerRadius;
    float bezelWidth;
    float glassDepth;
    uint32_t profileType;
    float capsuleMergeK;
};

class GlassRenderer {
public:
    bool Initialize(ID3D11Device* device, ID3D11DeviceContext* context, const wchar_t* shaderDir);
    void UpdateCards(const std::vector<GlassCardInput>& cards);
    void InjectWaveImpulse(float normX, float normY, float radius, float strength);
    void SetQualityTier(QualityTier tier) noexcept { tier_ = tier; }
    void SetUserTranslucency(float t) noexcept { userTranslucency_ = t; }
    bool IsPipelineReady() const noexcept { return pipelineReady_; }
    float GetLastAvgLumaY() const noexcept { return lastAvgLumaY_; }
    bool IsDarkPolarity() const noexcept { return lastDarkPolarity_; }

    bool RenderFrame(ID3D11RenderTargetView* targetRtv,
                     ID3D11ShaderResourceView* desktopSrv,
                     uint32_t screenW, uint32_t screenH,
                     float winOriginX, float winOriginY,
                     uint32_t winW, uint32_t winH,
                     float sdrWhiteScale,
                     float dtSeconds,
                     bool isFullyOccluded,
                     bool desktopDirtyIntersected);

private:
    bool LoadShadersAndPipelines(const std::wstring& shaderDir);
    bool EnsureBlurTargets(uint32_t width, uint32_t height);

    static constexpr uint32_t kMaxGlassCards = 32;
    static constexpr uint32_t kWaveGridSize  = 512;

    ID3D11Device* device_ = nullptr;
    ID3D11DeviceContext* context_ = nullptr;
    QualityTier tier_ = QualityTier::Standard;
    float userTranslucency_ = 0.35f;
    bool pipelineReady_ = false;
    bool blurPopulated_ = false;
    bool cardsDirty_ = true;
    bool waveActive_ = false;
    float waveIdleTimer_ = 0.0f;

    uint32_t blurW_ = 0;
    uint32_t blurH_ = 0;

    struct PendingImpulse {
        float x = 0.5f, y = 0.5f, radius = 0.04f, strength = 0.0f;
    } impulse_;

    std::vector<GlassCardInput> cards_;

    Microsoft::WRL::ComPtr<ID3D11ComputeShader> blurCs_;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> waveCs_;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> apcaCs_;
    Microsoft::WRL::ComPtr<ID3D11VertexShader>  glassVs_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>   glassPsStandard_;
    Microsoft::WRL::ComPtr<ID3D11PixelShader>   glassPsPremium_;

    Microsoft::WRL::ComPtr<ID3D11SamplerState> linearClampSampler_;
    Microsoft::WRL::ComPtr<ID3D11BlendState>   premulBlendState_;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> noCullRaster_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> glassFrameCb_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> blurCb_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> waveCb_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> apcaCb_;

    Microsoft::WRL::ComPtr<ID3D11Buffer> cardBuffer_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  cardSrv_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> cardUav_;
    Microsoft::WRL::ComPtr<ID3D11Buffer> cardReadbackBuf_[2];
    bool readbackPending_[2] = { false, false };
    uint32_t readbackWriteIdx_ = 0;
    float lastAvgLumaY_ = 0.5f;
    bool lastDarkPolarity_ = false;
    ULONGLONG lastPolarityTickMs_ = 0;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> waveTex_[3];
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  waveSrv_[3];
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> waveUav_[3];
    uint32_t waveIndex_ = 0;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> blurTexA_;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> blurTexB_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  blurSrvA_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>  blurSrvB_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> blurUavA_;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> blurUavB_;
};

} // namespace rbc
