// RAMBlockCache V11.0 - ROI Dual Kawase Pyramid (Radius > 3px)
cbuffer KawaseCB : register(b0) {
    float2 gHalfPixel;
    float  gOffset;
    float  gPad;
};

Texture2D<float4> gSource : register(t0);
SamplerState      gLinear : register(s0);

struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSFScreen(uint vid : SV_VertexID) {
    float2 uvs[3] = { float2(0.0, 0.0), float2(2.0, 0.0), float2(0.0, 2.0) };
    VSOut o;
    o.uv = uvs[vid % 3];
    o.pos = float4(o.uv.x * 2.0 - 1.0, 1.0 - o.uv.y * 2.0, 0.0, 1.0);
    return o;
}

float4 PSDown(VSOut inp) : SV_Target {
    float2 o = gHalfPixel * (1.0 + gOffset);
    float4 sum = gSource.SampleLevel(gLinear, inp.uv, 0) * 4.0;
    sum += gSource.SampleLevel(gLinear, inp.uv + float2(-o.x, -o.y), 0);
    sum += gSource.SampleLevel(gLinear, inp.uv + float2( o.x, -o.y), 0);
    sum += gSource.SampleLevel(gLinear, inp.uv + float2(-o.x,  o.y), 0);
    sum += gSource.SampleLevel(gLinear, inp.uv + float2( o.x,  o.y), 0);
    return sum * 0.125;
}

float4 PSUp(VSOut inp) : SV_Target {
    float2 o = gHalfPixel * (1.0 + gOffset);
    float4 sum = 0.0;
    sum += gSource.SampleLevel(gLinear, inp.uv + float2(-o.x * 2.0, 0.0), 0);
    sum += gSource.SampleLevel(gLinear, inp.uv + float2( o.x * 2.0, 0.0), 0);
    sum += gSource.SampleLevel(gLinear, inp.uv + float2(0.0, -o.y * 2.0), 0);
    sum += gSource.SampleLevel(gLinear, inp.uv + float2(0.0,  o.y * 2.0), 0);
    sum += gSource.SampleLevel(gLinear, inp.uv + float2(-o.x, -o.y), 0) * 2.0;
    sum += gSource.SampleLevel(gLinear, inp.uv + float2( o.x, -o.y), 0) * 2.0;
    sum += gSource.SampleLevel(gLinear, inp.uv + float2(-o.x,  o.y), 0) * 2.0;
    sum += gSource.SampleLevel(gLinear, inp.uv + float2( o.x,  o.y), 0) * 2.0;
    return sum / 12.0;
}
