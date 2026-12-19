#include "glass_renderer.hpp"
#include <d3dcompiler.h>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace rbc {

namespace {

struct alignas(16) GlassCardGPU {
    float rectX, rectY, rectW, rectH;
    float cornerRadius;
    float bezelWidth;
    float glassDepth;
    uint32_t profileType;
    float bgLumaY;
    float bgVariance;
    float polarityBlend;
    float capsuleMergeK;
    float dtSeconds;
    float pad[3];
};
static_assert(sizeof(GlassCardGPU) == 64, "GlassCardGPU must be 64 bytes");

struct alignas(16) GlassFrameCBData {
    float screenW, screenH;
    float winOriginX, winOriginY;
    float winW, winH;
    float sdrWhiteScale;
    float userTranslucency;
    float dispersionGain;
    float causticGain;
    uint32_t cardCount;
    float pad;
};
static_assert(sizeof(GlassFrameCBData) == 48, "GlassFrameCBData must be 48 bytes");

struct alignas(16) BlurParamsCBData {
    uint32_t texW, texH;
    int32_t dirX, dirY;
    float sigma;
    int32_t radius;
    float pad[2];
};

struct alignas(16) WaveCBData {
    uint32_t gridW, gridH;
    float damping;
    float waveSpeedSq;
    float impulseU, impulseV;
    float impulseRadius;
    float impulseStrength;
};

struct alignas(16) ReduceCBData {
    float screenW, screenH;
    float winOriginX, winOriginY;
    float winW, winH;
    float sdrWhiteScale;
    uint32_t cardCount;
};

std::vector<uint8_t> ReadBinaryFile(const std::wstring& path) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) return {};
    const std::streamsize size = ifs.tellg();
    if (size <= 0) return {};
    ifs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(size));
    if (!ifs.read(reinterpret_cast<char*>(buf.data()), size)) return {};
    return buf;
}

bool LoadOrCompileShaderBlob(const std::wstring& shaderDir,
                             const wchar_t* csoName,
                             const wchar_t* hlslName,
                             const char* entryPoint,
                             const char* profile,
                             bool enableDispersion,
                             std::vector<uint8_t>& outBytecode) {
    outBytecode = ReadBinaryFile(shaderDir + L"\\" + csoName);
    if (!outBytecode.empty()) return true;

    std::wstring hlslPath = shaderDir + L"_src\\" + hlslName;
    if (GetFileAttributesW(hlslPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        hlslPath = shaderDir + L"\\" + hlslName;
    }

    D3D_SHADER_MACRO macros[2] = {};
    if (enableDispersion) {
        macros[0] = { "ENABLE_DISPERSION", "1" };
    }

    ComPtr<ID3DBlob> codeBlob;
    ComPtr<ID3DBlob> errBlob;
    HRESULT hr = D3DCompileFromFile(
        hlslPath.c_str(),
        enableDispersion ? macros : nullptr,
        D3D_COMPILE_STANDARD_FILE_INCLUDE,
        entryPoint,
        profile,
        D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        &codeBlob,
        &errBlob
    );
    if (FAILED(hr) || !codeBlob) {
        if (errBlob) OutputDebugStringA(static_cast<const char*>(errBlob->GetBufferPointer()));
        return false;
    }

    const auto* ptr = static_cast<const uint8_t*>(codeBlob->GetBufferPointer());
    outBytecode.assign(ptr, ptr + codeBlob->GetBufferSize());
    return true;
}

std::wstring ResolveShaderDirectory(const wchar_t* hintDir) {
    if (hintDir && GetFileAttributesW(hintDir) != INVALID_FILE_ATTRIBUTES) {
        return hintDir;
    }
    wchar_t exePath[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, exePath, MAX_PATH) > 0) {
        std::wstring dir(exePath);
        size_t slash = dir.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            dir.resize(slash);
            std::wstring candidate = dir + L"\\shaders";
            if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
                return candidate;
            }
        }
    }
    return L"shaders";
}

} // namespace

bool GlassRenderer::LoadShadersAndPipelines(const std::wstring& shaderDir) {
    std::vector<uint8_t> blob;

    if (!LoadOrCompileShaderBlob(shaderDir, L"blur_lds_1d.cso", L"blur_lds_1d.hlsl", "CSMain", "cs_5_0", false, blob) ||
        FAILED(device_->CreateComputeShader(blob.data(), blob.size(), nullptr, &blurCs_))) {
        return false;
    }
    if (!LoadOrCompileShaderBlob(shaderDir, L"wave_sim.cso", L"wave_sim.hlsl", "CSMain", "cs_5_0", false, blob) ||
        FAILED(device_->CreateComputeShader(blob.data(), blob.size(), nullptr, &waveCs_))) {
        return false;
    }
    if (!LoadOrCompileShaderBlob(shaderDir, L"apca_reduce.cso", L"apca_reduce.hlsl", "CSMain", "cs_5_0", false, blob) ||
        FAILED(device_->CreateComputeShader(blob.data(), blob.size(), nullptr, &apcaCs_))) {
        return false;
    }
    if (!LoadOrCompileShaderBlob(shaderDir, L"liquid_glass_vs.cso", L"liquid_glass.hlsl", "VSMain", "vs_5_0", false, blob) ||
        FAILED(device_->CreateVertexShader(blob.data(), blob.size(), nullptr, &glassVs_))) {
        return false;
    }
    if (!LoadOrCompileShaderBlob(shaderDir, L"liquid_glass_standard_ps.cso", L"liquid_glass.hlsl", "PSMain", "ps_5_0", false, blob) ||
        FAILED(device_->CreatePixelShader(blob.data(), blob.size(), nullptr, &glassPsStandard_))) {
        return false;
    }
    if (!LoadOrCompileShaderBlob(shaderDir, L"liquid_glass_premium_ps.cso", L"liquid_glass.hlsl", "PSMain", "ps_5_0", true, blob) ||
        FAILED(device_->CreatePixelShader(blob.data(), blob.size(), nullptr, &glassPsPremium_))) {
        return false;
    }
    return true;
}

bool GlassRenderer::Initialize(ID3D11Device* device, ID3D11DeviceContext* context, const wchar_t* shaderDir) {
    device_ = device;
    context_ = context;
    if (!device_ || !context_) return false;

    const std::wstring resolvedDir = ResolveShaderDirectory(shaderDir);
    if (!LoadShadersAndPipelines(resolvedDir)) {
        pipelineReady_ = false;
        return false;
    }

    D3D11_SAMPLER_DESC sampDesc{};
    sampDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sampDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampDesc.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device_->CreateSamplerState(&sampDesc, &linearClampSampler_)) || !linearClampSampler_) return false;

    D3D11_BLEND_DESC blendDesc{};
    blendDesc.RenderTarget[0].BlendEnable = TRUE;
    blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(device_->CreateBlendState(&blendDesc, &premulBlendState_)) || !premulBlendState_) return false;

    D3D11_RASTERIZER_DESC rastDesc{};
    rastDesc.FillMode = D3D11_FILL_SOLID;
    rastDesc.CullMode = D3D11_CULL_NONE;
    if (FAILED(device_->CreateRasterizerState(&rastDesc, &noCullRaster_)) || !noCullRaster_) return false;

    auto makeCb = [&](UINT byteWidth, ComPtr<ID3D11Buffer>& outBuf) -> bool {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = byteWidth;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        return SUCCEEDED(device_->CreateBuffer(&bd, nullptr, &outBuf)) && outBuf;
    };
    if (!makeCb(sizeof(GlassFrameCBData), glassFrameCb_) ||
        !makeCb(sizeof(BlurParamsCBData), blurCb_) ||
        !makeCb(sizeof(WaveCBData), waveCb_) ||
        !makeCb(sizeof(ReduceCBData), apcaCb_)) {
        return false;
    }

    D3D11_BUFFER_DESC sbDesc{};
    sbDesc.ByteWidth = sizeof(GlassCardGPU) * kMaxGlassCards;
    sbDesc.Usage = D3D11_USAGE_DEFAULT;
    sbDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    sbDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    sbDesc.StructureByteStride = sizeof(GlassCardGPU);
    if (FAILED(device_->CreateBuffer(&sbDesc, nullptr, &cardBuffer_)) || !cardBuffer_ ||
        FAILED(device_->CreateShaderResourceView(cardBuffer_.Get(), nullptr, &cardSrv_)) || !cardSrv_ ||
        FAILED(device_->CreateUnorderedAccessView(cardBuffer_.Get(), nullptr, &cardUav_)) || !cardUav_) {
        return false;
    }

    D3D11_BUFFER_DESC rbDesc{};
    rbDesc.ByteWidth = sizeof(GlassCardGPU);
    rbDesc.Usage = D3D11_USAGE_STAGING;
    rbDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device_->CreateBuffer(&rbDesc, nullptr, &cardReadbackBuf_[0])) ||
        FAILED(device_->CreateBuffer(&rbDesc, nullptr, &cardReadbackBuf_[1]))) {
        return false;
    }

    D3D11_TEXTURE2D_DESC waveDesc{};
    waveDesc.Width = kWaveGridSize;
    waveDesc.Height = kWaveGridSize;
    waveDesc.MipLevels = 1;
    waveDesc.ArraySize = 1;
    waveDesc.Format = DXGI_FORMAT_R16_FLOAT;
    waveDesc.SampleDesc = { 1, 0 };
    waveDesc.Usage = D3D11_USAGE_DEFAULT;
    waveDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    for (int i = 0; i < 3; ++i) {
        if (FAILED(device_->CreateTexture2D(&waveDesc, nullptr, &waveTex_[i])) || !waveTex_[i] ||
            FAILED(device_->CreateShaderResourceView(waveTex_[i].Get(), nullptr, &waveSrv_[i])) || !waveSrv_[i] ||
            FAILED(device_->CreateUnorderedAccessView(waveTex_[i].Get(), nullptr, &waveUav_[i])) || !waveUav_[i]) {
            return false;
        }
    }

    blurPopulated_ = false;
    pipelineReady_ = true;
    return true;
}

bool GlassRenderer::EnsureBlurTargets(uint32_t width, uint32_t height) {
    // Quarter-resolution targets (16x fewer pixels) sampled via normalized UV in blur_lds_1d.hlsl
    const uint32_t targetW = std::max(1u, width / 4);
    const uint32_t targetH = std::max(1u, height / 4);
    if (blurTexA_ && blurW_ == targetW && blurH_ == targetH) return true;

    blurW_ = targetW;
    blurH_ = targetH;
    blurTexA_.Reset(); blurTexB_.Reset();
    blurSrvA_.Reset(); blurSrvB_.Reset();
    blurUavA_.Reset(); blurUavB_.Reset();

    D3D11_TEXTURE2D_DESC td{};
    td.Width = blurW_;
    td.Height = blurH_;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    td.SampleDesc = { 1, 0 };
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;

    if (FAILED(device_->CreateTexture2D(&td, nullptr, &blurTexA_)) ||
        FAILED(device_->CreateTexture2D(&td, nullptr, &blurTexB_))) {
        return false;
    }
    if (FAILED(device_->CreateShaderResourceView(blurTexA_.Get(), nullptr, &blurSrvA_)) || !blurSrvA_ ||
        FAILED(device_->CreateShaderResourceView(blurTexB_.Get(), nullptr, &blurSrvB_)) || !blurSrvB_ ||
        FAILED(device_->CreateUnorderedAccessView(blurTexA_.Get(), nullptr, &blurUavA_)) || !blurUavA_ ||
        FAILED(device_->CreateUnorderedAccessView(blurTexB_.Get(), nullptr, &blurUavB_)) || !blurUavB_) {
        return false;
    }
    return true;
}

void GlassRenderer::UpdateCards(const std::vector<GlassCardInput>& cards) {
    cards_ = cards;
    if (cards_.size() > kMaxGlassCards) {
        cards_.resize(kMaxGlassCards);
    }
    cardsDirty_ = true;
}

void GlassRenderer::InjectWaveImpulse(float normX, float normY, float radius, float strength) {
    impulse_ = { normX, normY, radius, strength };
    waveActive_ = true;
    waveIdleTimer_ = 0.0f;
}

bool GlassRenderer::RenderFrame(ID3D11RenderTargetView* targetRtv,
                                ID3D11ShaderResourceView* desktopSrv,
                                uint32_t screenW, uint32_t screenH,
                                float winOriginX, float winOriginY,
                                uint32_t winW, uint32_t winH,
                                float sdrWhiteScale,
                                float dtSeconds,
                                bool desktopDirtyIntersected) {
    if (!pipelineReady_ || !targetRtv || !desktopSrv || cards_.empty()) {
        return false;
    }

    if (waveActive_) {
        waveIdleTimer_ += dtSeconds;
        if (waveIdleTimer_ > 2.5f) {
            waveActive_ = false;
        }
    }

    if (!cardsDirty_ && !desktopDirtyIntersected && !waveActive_ && std::abs(impulse_.strength) < 1e-6f) {
        return false;
    }

    const uint32_t count = static_cast<uint32_t>(cards_.size());
    if (cardsDirty_) {
        GlassCardGPU gpuCards[kMaxGlassCards]{};
        for (uint32_t i = 0; i < count; ++i) {
            gpuCards[i].rectX = cards_[i].x;
            gpuCards[i].rectY = cards_[i].y;
            gpuCards[i].rectW = cards_[i].width;
            gpuCards[i].rectH = cards_[i].height;
            gpuCards[i].cornerRadius = cards_[i].cornerRadius;
            gpuCards[i].bezelWidth = cards_[i].bezelWidth;
            gpuCards[i].glassDepth = cards_[i].glassDepth;
            gpuCards[i].profileType = cards_[i].profileType;
            gpuCards[i].bgLumaY = 0.25f;
            gpuCards[i].bgVariance = 0.05f;
            gpuCards[i].polarityBlend = 0.5f;
            gpuCards[i].capsuleMergeK = cards_[i].capsuleMergeK;
            gpuCards[i].dtSeconds = dtSeconds;
        }
        context_->UpdateSubresource(cardBuffer_.Get(), 0, nullptr, gpuCards, 0, 0);
        cardsDirty_ = false;
    }

    const uint32_t prevIdx = waveIndex_;
    const uint32_t currIdx = (waveIndex_ + 1) % 3;
    const uint32_t nextIdx = (waveIndex_ + 2) % 3;
    if (waveActive_ || std::abs(impulse_.strength) >= 1e-6f) {
        WaveCBData wcb{
            kWaveGridSize, kWaveGridSize,
            0.985f, 0.22f,
            impulse_.x, impulse_.y,
            impulse_.radius, impulse_.strength
        };
        context_->UpdateSubresource(waveCb_.Get(), 0, nullptr, &wcb, 0, 0);
        ID3D11ShaderResourceView* wSrvs[2] = { waveSrv_[prevIdx].Get(), waveSrv_[currIdx].Get() };
        ID3D11UnorderedAccessView* wUav = waveUav_[nextIdx].Get();
        context_->CSSetShader(waveCs_.Get(), nullptr, 0);
        context_->CSSetConstantBuffers(0, 1, waveCb_.GetAddressOf());
        context_->CSSetShaderResources(0, 2, wSrvs);
        context_->CSSetUnorderedAccessViews(0, 1, &wUav, nullptr);
        context_->Dispatch(kWaveGridSize / 16, kWaveGridSize / 16, 1);

        ID3D11UnorderedAccessView* nullUav = nullptr;
        ID3D11ShaderResourceView* nullSrvs[2] = { nullptr, nullptr };
        context_->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
        context_->CSSetShaderResources(0, 2, nullSrvs);
        waveIndex_ = currIdx;
    }
    impulse_.strength = 0.0f;

    const uint32_t expectedBlurW = std::max(1u, screenW / 4);
    const uint32_t expectedBlurH = std::max(1u, screenH / 4);
    const bool needBgCompute = desktopDirtyIntersected || !blurPopulated_ || !blurTexA_ || blurW_ != expectedBlurW || blurH_ != expectedBlurH;
    ID3D11ShaderResourceView* activeBlurSrv = desktopSrv;
    if (EnsureBlurTargets(screenW, screenH)) {
        if (needBgCompute) {
            ID3D11UnorderedAccessView* nullUav = nullptr;
            ID3D11ShaderResourceView* nullSrv = nullptr;
            context_->CSSetShader(blurCs_.Get(), nullptr, 0);
            context_->CSSetConstantBuffers(0, 1, blurCb_.GetAddressOf());
            context_->CSSetSamplers(0, 1, linearClampSampler_.GetAddressOf());

            for (int pass = 0; pass < 2; ++pass) {
                ID3D11ShaderResourceView* srcH = (pass == 0) ? desktopSrv : blurSrvB_.Get();
                BlurParamsCBData bcbH{ blurW_, blurH_, 1, 0, 3.0f, 3, { 0.0f, 0.0f } };
                context_->UpdateSubresource(blurCb_.Get(), 0, nullptr, &bcbH, 0, 0);
                ID3D11UnorderedAccessView* uavA = blurUavA_.Get();
                context_->CSSetShaderResources(0, 1, &srcH);
                context_->CSSetUnorderedAccessViews(0, 1, &uavA, nullptr);
                context_->Dispatch((blurW_ + 249) / 250, blurH_, 1);
                context_->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
                context_->CSSetShaderResources(0, 1, &nullSrv);

                BlurParamsCBData bcbV{ blurW_, blurH_, 0, 1, 3.0f, 3, { 0.0f, 0.0f } };
                context_->UpdateSubresource(blurCb_.Get(), 0, nullptr, &bcbV, 0, 0);
                ID3D11ShaderResourceView* srvA = blurSrvA_.Get();
                ID3D11UnorderedAccessView* uavB = blurUavB_.Get();
                context_->CSSetShaderResources(0, 1, &srvA);
                context_->CSSetUnorderedAccessViews(0, 1, &uavB, nullptr);
                context_->Dispatch(blurW_, (blurH_ + 249) / 250, 1);
                context_->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
                context_->CSSetShaderResources(0, 1, &nullSrv);
            }
            blurPopulated_ = true;
        }
        activeBlurSrv = blurSrvB_.Get();
    }

    const uint32_t readIdx = readbackWriteIdx_ ^ 1u;
    if (readbackPending_[readIdx] && cardReadbackBuf_[readIdx]) {
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hrMap = context_->Map(cardReadbackBuf_[readIdx].Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (SUCCEEDED(hrMap)) {
            const auto* gpuCard = static_cast<const GlassCardGPU*>(mapped.pData);
            lastAvgLumaY_ = gpuCard->bgLumaY;
            if (lastAvgLumaY_ < 0.30f) lastDarkPolarity_ = true;
            else if (lastAvgLumaY_ > 0.42f) lastDarkPolarity_ = false;
            context_->Unmap(cardReadbackBuf_[readIdx].Get(), 0);
            readbackPending_[readIdx] = false;
        } else if (hrMap != DXGI_ERROR_WAS_STILL_DRAWING) {
            readbackPending_[readIdx] = false;
        }
    }

    if (needBgCompute || cardsDirty_) {
        ReduceCBData rcb{
            static_cast<float>(screenW), static_cast<float>(screenH),
            winOriginX, winOriginY,
            static_cast<float>(winW), static_cast<float>(winH),
            sdrWhiteScale, count
        };
        context_->UpdateSubresource(apcaCb_.Get(), 0, nullptr, &rcb, 0, 0);
        ID3D11UnorderedAccessView* cUav = cardUav_.Get();
        context_->CSSetShader(apcaCs_.Get(), nullptr, 0);
        context_->CSSetConstantBuffers(0, 1, apcaCb_.GetAddressOf());
        context_->CSSetShaderResources(0, 1, &activeBlurSrv);
        context_->CSSetSamplers(0, 1, linearClampSampler_.GetAddressOf());
        context_->CSSetUnorderedAccessViews(0, 1, &cUav, nullptr);
        context_->Dispatch(1, 1, 1);

        ID3D11UnorderedAccessView* nullUav = nullptr;
        ID3D11ShaderResourceView* nullSrv = nullptr;
        context_->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
        context_->CSSetShaderResources(0, 1, &nullSrv);

        ULONGLONG nowMs = GetTickCount64();
        if (cardReadbackBuf_[readbackWriteIdx_] && !readbackPending_[readbackWriteIdx_] && (nowMs - lastPolarityTickMs_ >= 250)) {
            lastPolarityTickMs_ = nowMs;
            D3D11_BOX srcBox{ 0, 0, 0, sizeof(GlassCardGPU), 1, 1 };
            context_->CopySubresourceRegion(cardReadbackBuf_[readbackWriteIdx_].Get(), 0, 0, 0, 0, cardBuffer_.Get(), 0, &srcBox);
            readbackPending_[readbackWriteIdx_] = true;
            readbackWriteIdx_ ^= 1u;
        }
    }

    GlassFrameCBData fcb{
        static_cast<float>(screenW), static_cast<float>(screenH),
        winOriginX, winOriginY,
        static_cast<float>(winW), static_cast<float>(winH),
        sdrWhiteScale,
        userTranslucency_,
        (tier_ == QualityTier::Premium) ? 1.0f : 0.0f,
        (tier_ == QualityTier::Premium) ? 1.0f : 0.35f,
        count,
        0.0f
    };
    context_->UpdateSubresource(glassFrameCb_.Get(), 0, nullptr, &fcb, 0, 0);

    D3D11_VIEWPORT vp{};
    vp.Width = static_cast<float>(winW);
    vp.Height = static_cast<float>(winH);
    vp.MaxDepth = 1.0f;
    context_->RSSetViewports(1, &vp);
    context_->RSSetState(noCullRaster_.Get());

    const float blendFactor[4] = { 0, 0, 0, 0 };
    context_->OMSetBlendState(premulBlendState_.Get(), blendFactor, 0xFFFFFFFFu);
    const float clearColor[4] = {};
    context_->ClearRenderTargetView(targetRtv, clearColor);
    context_->OMSetRenderTargets(1, &targetRtv, nullptr);

    context_->IASetInputLayout(nullptr);
    context_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    context_->VSSetShader(glassVs_.Get(), nullptr, 0);
    context_->VSSetConstantBuffers(0, 1, glassFrameCb_.GetAddressOf());
    context_->VSSetShaderResources(0, 1, cardSrv_.GetAddressOf());

    ID3D11PixelShader* activePs = (tier_ == QualityTier::Premium) ? glassPsPremium_.Get() : glassPsStandard_.Get();
    ID3D11ShaderResourceView* psSrvs[4] = {
        cardSrv_.Get(),
        desktopSrv,
        activeBlurSrv,
        waveSrv_[nextIdx].Get()
    };
    context_->PSSetShader(activePs, nullptr, 0);
    context_->PSSetConstantBuffers(0, 1, glassFrameCb_.GetAddressOf());
    context_->PSSetShaderResources(0, 4, psSrvs);
    context_->PSSetSamplers(0, 1, linearClampSampler_.GetAddressOf());

    context_->DrawInstanced(6, count, 0, 0);

    ID3D11ShaderResourceView* unbindSrvs[4] = { nullptr, nullptr, nullptr, nullptr };
    context_->PSSetShaderResources(0, 4, unbindSrvs);
    context_->VSSetShaderResources(0, 1, unbindSrvs);
    return true;
}

} // namespace rbc
