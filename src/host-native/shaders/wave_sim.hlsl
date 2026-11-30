// RAMBlockCache V11.0 - GPU Ping-Pong 2D Shallow Water Wave Simulation
cbuffer WaveCB : register(b0) {
    uint2  gGridSize;
    float  gDamping;
    float  gWaveSpeedSq;
    float2 gImpulseUV;
    float  gImpulseRadius;
    float  gImpulseStrength;
};

Texture2D<float>   gPrev : register(t0);
Texture2D<float>   gCurr : register(t1);
RWTexture2D<float> gNext : register(u0);

[numthreads(16, 16, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID) {
    if (dtid.x >= gGridSize.x || dtid.y >= gGridSize.y) return;

    int2 p = int2(dtid.xy);
    int2 maxP = int2(gGridSize) - int2(1, 1);

    float c = gCurr.Load(int3(p, 0));
    float prev = gPrev.Load(int3(p, 0));

    float l = gCurr.Load(int3(clamp(p + int2(-1,  0), int2(0, 0), maxP), 0));
    float r = gCurr.Load(int3(clamp(p + int2( 1,  0), int2(0, 0), maxP), 0));
    float t = gCurr.Load(int3(clamp(p + int2( 0, -1), int2(0, 0), maxP), 0));
    float b = gCurr.Load(int3(clamp(p + int2( 0,  1), int2(0, 0), maxP), 0));

    float laplacian = (l + r + t + b - 4.0 * c);
    float nextH = (2.0 * c - prev + gWaveSpeedSq * laplacian) * gDamping;

    if (abs(gImpulseStrength) > 1e-6 && gImpulseRadius > 1e-6) {
        float2 uv = (float2(dtid.xy) + 0.5) / float2(gGridSize);
        float d = distance(uv, gImpulseUV);
        if (d < gImpulseRadius) {
            float falloff = cos((d / gImpulseRadius) * 1.5707963);
            nextH += gImpulseStrength * falloff * falloff;
        }
    }

    gNext[p] = clamp(nextH, -1.0, 1.0);
}
