cbuffer KawaseDownUniforms : register(b0, space3)
{
    float4 uTexelOffset;  // xy: half-texel step (1 / srcSize), z: threshold (0 = skip), w: soft knee
};

Texture2D uSourceTex        : register(t0, space2);
SamplerState uSourceSampler : register(s0, space2);

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV      : TEXCOORD0;
};

float3 SoftThreshold(float3 col, float threshold, float knee)
{
    float luma = max(col.r, max(col.g, col.b));
    float soft = clamp(luma - threshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / max(4.0 * knee, 1e-5);
    float contrib = max(soft, luma - threshold) / max(luma, 1e-5);
    return col * max(contrib, 0.0);
}

float4 main(PSInput input) : SV_Target0
{
    float2 hp = uTexelOffset.xy;
    float3 sum = uSourceTex.Sample(uSourceSampler, input.vUV).rgb * 4.0;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2(-hp.x, -hp.y)).rgb;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2( hp.x, -hp.y)).rgb;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2(-hp.x,  hp.y)).rgb;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2( hp.x,  hp.y)).rgb;

    float3 col = sum * (1.0 / 8.0);
    if (uTexelOffset.z > 0.0)
    {
        col = SoftThreshold(col, uTexelOffset.z, max(uTexelOffset.w, 0.05));
    }
    return float4(max(col, 0.0.xxx), 1.0);
}
