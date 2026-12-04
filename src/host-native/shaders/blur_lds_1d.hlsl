// RAMBlockCache V11.0 - 1D LDS Separable Gaussian with Hardware Bilinear Downsample
cbuffer BlurParams : register(b0) {
    uint2 gTextureSize;
    int2  gDirection;
    float gSigma;
    int   gRadius;
    float2 gPad;
};

Texture2D<float4>   gInput       : register(t0);
RWTexture2D<float4> gOutput      : register(u0);
SamplerState        gLinearClamp : register(s0);

groupshared float4 gCache[256];

[numthreads(256, 1, 1)]
void CSMain(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint3 dtid : SV_DispatchThreadID) {
    int2 baseCoord = (gDirection.x != 0)
        ? int2(gid.x * 250 + int(gtid.x) - 3, gid.y)
        : int2(gid.x, gid.y * 250 + int(gtid.x) - 3);

    float2 invSize = 1.0 / float2(max(gTextureSize, uint2(1, 1)));
    float2 uv = (float2(baseCoord) + 0.5) * invSize;
    gCache[gtid.x] = gInput.SampleLevel(gLinearClamp, saturate(uv), 0);
    GroupMemoryBarrierWithGroupSync();

    if (gtid.x < 3 || gtid.x >= 253) return;
    if (baseCoord.x < 0 || baseCoord.y < 0 ||
        baseCoord.x >= int(gTextureSize.x) || baseCoord.y >= int(gTextureSize.y)) {
        return;
    }

    int r = clamp(gRadius, 1, 3);
    float invTwoSigmaSq = 1.0 / max(2.0 * gSigma * gSigma, 1e-4);
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    float wSum = 0.0;

    [unroll]
    for (int i = -3; i <= 3; ++i) {
        if (abs(i) <= r) {
            float w = exp(-float(i * i) * invTwoSigmaSq);
            sum += gCache[int(gtid.x) + i] * w;
            wSum += w;
        }
    }
    gOutput[baseCoord] = sum / max(wSum, 1e-5);
}
