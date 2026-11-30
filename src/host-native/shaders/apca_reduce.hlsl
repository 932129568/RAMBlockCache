// RAMBlockCache V11.0 - Zero-Readback GPU Perceptual Luma & Variance Reduction
cbuffer ReduceCB : register(b0) {
    float2 gScreenSize;
    float2 gWindowOrigin;
    float2 gWindowSize;
    float  gSdrWhiteScale;
    uint   gCardCount;
};

struct GlassCardGPU {
    float4 rectPx;
    float  cornerRadius;
    float  bezelWidth;
    float  glassDepth;
    uint   profileType;
    float  bgLumaY;
    float  bgVariance;
    float  polarityBlend;
    float  capsuleMergeK;
    float  dtSeconds;
    float3 pad;
};

Texture2D<float4>                gPyramidTop : register(t0);
RWStructuredBuffer<GlassCardGPU> gCardsRW    : register(u0);
SamplerState                     gLinear     : register(s0);

[numthreads(64, 1, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID) {
    uint idx = dtid.x;
    if (idx >= gCardCount) return;

    GlassCardGPU c = gCardsRW[idx];
    float sumY = 0.0;
    float sumY2 = 0.0;

    [unroll]
    for (int gy = 0; gy < 4; ++gy) {
        [unroll]
        for (int gx = 0; gx < 4; ++gx) {
            float2 frac = (float2(gx, gy) + 0.5) * 0.25;
            float2 px = gWindowOrigin + c.rectPx.xy + c.rectPx.zw * frac;
            float2 uv = saturate(px / max(gScreenSize, float2(1.0, 1.0)));
            float3 rgb = max(gPyramidTop.SampleLevel(gLinear, uv, 0).rgb / max(gSdrWhiteScale, 1e-4), 0.0);
            float Y = dot(rgb, float3(0.2126729, 0.7151522, 0.0721750));
            sumY += Y;
            sumY2 += Y * Y;
        }
    }

    float meanY = sumY * 0.0625;
    float variance = max(0.0, sumY2 * 0.0625 - meanY * meanY);

    float targetPolarity = c.polarityBlend;
    if (meanY < 0.325) {
        targetPolarity = 1.0;
    } else if (meanY > 0.405) {
        targetPolarity = 0.0;
    }

    float alpha = 1.0 - exp(-max(c.dtSeconds, 0.0) / 0.125);
    c.bgLumaY = meanY;
    c.bgVariance = variance;
    c.polarityBlend = lerp(c.polarityBlend, targetPolarity, saturate(alpha));
    gCardsRW[idx] = c;
}
