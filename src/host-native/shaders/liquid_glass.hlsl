// RAMBlockCache V11.0 - Dual-Field SDF Liquid Glass Optical Shader (SDR & HDR scRGB)
cbuffer GlassFrameCB : register(b0) {
    float2 gScreenSize;
    float2 gWindowOrigin;
    float2 gWindowSize;
    float  gSdrWhiteScale;
    float  gUserTranslucency;
    float  gDispersionGain;
    float  gCausticGain;
    uint   gCardCount;
    float  gPad;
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

StructuredBuffer<GlassCardGPU> gCards        : register(t0);
Texture2D<float4>              gDesktopSharp : register(t1);
Texture2D<float4>              gDesktopBlur  : register(t2);
Texture2D<float>               gWaveHeight   : register(t3);
SamplerState                   gLinearClamp  : register(s0);

struct VSOut {
    float4 pos     : SV_Position;
    nointerpolation uint cardIdx : CARD_ID;
};

VSOut VSMain(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    GlassCardGPU c = gCards[iid];
    float2 minP = c.rectPx.xy - 2.0;
    float2 maxP = c.rectPx.xy + c.rectPx.zw + 2.0;

    float2 corners[6] = {
        float2(minP.x, minP.y), float2(maxP.x, minP.y), float2(minP.x, maxP.y),
        float2(minP.x, maxP.y), float2(maxP.x, minP.y), float2(maxP.x, maxP.y)
    };
    float2 p = corners[vid % 6];
    float2 ndc = float2((p.x / max(gWindowSize.x, 1.0)) * 2.0 - 1.0,
                        1.0 - (p.y / max(gWindowSize.y, 1.0)) * 2.0);
    VSOut o;
    o.pos = float4(ndc, 0.0, 1.0);
    o.cardIdx = iid;
    return o;
}

float SdRoundBox(float2 p, float2 halfSize, float r) {
    float2 q = abs(p) - halfSize + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float SminCubic(float a, float b, float k) {
    if (k <= 1e-4) return min(a, b);
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * h * k * (1.0 / 6.0);
}

float HeightSquircle(float x) {
    float t = saturate(1.0 - x);
    return pow(max(0.0, 1.0 - t * t * t * t), 0.25);
}

float HeightLip(float x) {
    float s = x * x * x * (x * (x * 6.0 - 15.0) + 10.0);
    float convex = HeightSquircle(x);
    float concave = 1.0 - HeightSquircle(1.0 - x);
    return lerp(convex, concave, s * 0.45);
}

float4 ComputeApcaScrim(float bgY, float bgVar, float polarityBlend, float userTranslucent) {
    float complexityBoost = saturate(bgVar * 2.2) * 0.14;
    float lightBgAlpha = lerp(0.36, 0.56, saturate(1.0 - bgY * 1.2)) + complexityBoost;
    float darkBgAlpha  = lerp(0.40, 0.60, saturate(bgY * 1.4)) + complexityBoost;

    float3 scrimColor = lerp(float3(0.97, 0.98, 1.00), float3(0.07, 0.10, 0.16), polarityBlend);
    float  baseAlpha  = lerp(lightBgAlpha, darkBgAlpha, polarityBlend);
    float  finalAlpha = saturate(baseAlpha * lerp(0.80, 1.25, userTranslucent));
    return float4(scrimColor, finalAlpha);
}

float4 PSMain(VSOut inp) : SV_Target {
    GlassCardGPU c = gCards[inp.cardIdx];
    float2 localPos = inp.pos.xy - c.rectPx.xy;
    float2 halfSize = c.rectPx.zw * 0.5;
    float2 centered = localPos - halfSize;

    float sd = SdRoundBox(centered, halfSize, c.cornerRadius);
    if (c.profileType == 1 && c.capsuleMergeK > 0.5 && inp.cardIdx + 1 < gCardCount) {
        GlassCardGPU nextC = gCards[inp.cardIdx + 1];
        if (nextC.profileType == 1) {
            float2 nextHalf = nextC.rectPx.zw * 0.5;
            float2 nextCent = (inp.pos.xy - nextC.rectPx.xy) - nextHalf;
            float sdNext = SdRoundBox(nextCent, nextHalf, nextC.cornerRadius);
            sd = SminCubic(sd, sdNext, c.capsuleMergeK);
        }
    }

    float edgeMask = smoothstep(0.75, -0.75, sd);
    if (edgeMask <= 0.001) discard;

    float distFromEdge = max(0.0, -sd);
    float x = saturate(distFromEdge / max(c.bezelWidth, 1.0));

    const float eps = 0.01;
    float h0 = (c.profileType == 1) ? HeightLip(x) : HeightSquircle(x);
    float h1 = (c.profileType == 1) ? HeightLip(saturate(x + eps)) : HeightSquircle(saturate(x + eps));
    float slope = (h1 - h0) / eps;

    float2 gradDir = (length(centered) > 1e-4) ? normalize(centered) : float2(0.0, 0.0);
    float rimFade = 1.0 - smoothstep(0.75, 1.0, x);
    float2 bezelNormalXY = -gradDir * slope * rimFade;

    float2 winUV = saturate(inp.pos.xy / max(gWindowSize, float2(1.0, 1.0)));
    float wL = gWaveHeight.SampleLevel(gLinearClamp, winUV - float2(1.0 / 512.0, 0.0), 0);
    float wR = gWaveHeight.SampleLevel(gLinearClamp, winUV + float2(1.0 / 512.0, 0.0), 0);
    float wT = gWaveHeight.SampleLevel(gLinearClamp, winUV - float2(0.0, 1.0 / 512.0), 0);
    float wB = gWaveHeight.SampleLevel(gLinearClamp, winUV + float2(0.0, 1.0 / 512.0), 0);
    float2 waveNormalXY = float2(wL - wR, wT - wB) * 6.5;

    float3 N = normalize(float3(bezelNormalXY + waveNormalXY, 1.0));

    float cosTheta = clamp(N.z, 0.05, 1.0);
    float sinTheta = sqrt(max(0.0, 1.0 - cosTheta * cosTheta));
    float thetaI = acos(cosTheta);
    float2 refractDir = (length(N.xy) > 1e-5) ? normalize(N.xy) : float2(0.0, 0.0);

    float sinT_G = sinTheta / 1.50;
    float tanDiff_G = tan(thetaI - asin(sinT_G));
    float2 uvBase = (gWindowOrigin + inp.pos.xy) / max(gScreenSize, float2(1.0, 1.0));
    float2 offsetG = -refractDir * (c.glassDepth * tanDiff_G) / max(gScreenSize, float2(1.0, 1.0));

    float blurMix = saturate(lerp(0.75, 0.96, gUserTranslucency));
    float3 refractedRGB;

#if defined(ENABLE_DISPERSION)
    float sinT_R = sinTheta / (1.50 - 0.02 * gDispersionGain);
    float sinT_B = sinTheta / (1.50 + 0.02 * gDispersionGain);
    float2 offsetR = -refractDir * (c.glassDepth * tan(thetaI - asin(sinT_R))) / max(gScreenSize, float2(1.0, 1.0));
    float2 offsetB = -refractDir * (c.glassDepth * tan(thetaI - asin(sinT_B))) / max(gScreenSize, float2(1.0, 1.0));

    float3 sR = lerp(gDesktopSharp.SampleLevel(gLinearClamp, saturate(uvBase + offsetR), 0).rgb,
                     gDesktopBlur.SampleLevel(gLinearClamp,  saturate(uvBase + offsetR), 0).rgb, blurMix);
    float3 sG = lerp(gDesktopSharp.SampleLevel(gLinearClamp, saturate(uvBase + offsetG), 0).rgb,
                     gDesktopBlur.SampleLevel(gLinearClamp,  saturate(uvBase + offsetG), 0).rgb, blurMix);
    float3 sB = lerp(gDesktopSharp.SampleLevel(gLinearClamp, saturate(uvBase + offsetB), 0).rgb,
                     gDesktopBlur.SampleLevel(gLinearClamp,  saturate(uvBase + offsetB), 0).rgb, blurMix);
    refractedRGB = float3(sR.r, sG.g, sB.b) / max(gSdrWhiteScale, 1e-4);
#else
    float3 sRGB = lerp(gDesktopSharp.SampleLevel(gLinearClamp, saturate(uvBase + offsetG), 0).rgb,
                       gDesktopBlur.SampleLevel(gLinearClamp,  saturate(uvBase + offsetG), 0).rgb, blurMix);
    refractedRGB = sRGB / max(gSdrWhiteScale, 1e-4);
#endif

    float2 uvRefr = uvBase + offsetG;
    float areaOrig = abs(ddx(uvBase).x * ddy(uvBase).y - ddx(uvBase).y * ddy(uvBase).x);
    float areaRefr = abs(ddx(uvRefr).x * ddy(uvRefr).y - ddx(uvRefr).y * ddy(uvRefr).x);
    float caustic = saturate((areaOrig / max(areaRefr, 1e-7) - 1.0) * gCausticGain) * rimFade;
    refractedRGB += refractedRGB * caustic * 0.45;

    float luma = dot(refractedRGB, float3(0.2126729, 0.7151522, 0.0721750));
    refractedRGB = lerp(luma.xxx, refractedRGB, 1.12);

    float4 apcaScrim = ComputeApcaScrim(c.bgLumaY, c.bgVariance, c.polarityBlend, gUserTranslucency);
    float3 glassBody = lerp(refractedRGB, apcaScrim.rgb, apcaScrim.a);

    float fresnel = 0.04 + 0.96 * pow(1.0 - cosTheta, 5.0);
    float rimBorder = smoothstep(1.6, 0.0, distFromEdge);
    float2 lightDir = normalize(float2(-0.6, -0.8));
    float dirSpec = saturate(dot(gradDir, lightDir)) * 0.55 + 0.45;
    float3 rimHighlight = float3(1.0, 1.0, 1.0) * (fresnel * 0.45 + rimBorder * 0.28 * dirSpec);

    float3 outLinear = (glassBody + rimHighlight) * gSdrWhiteScale;
    return float4(outLinear * edgeMask, edgeMask);
}
