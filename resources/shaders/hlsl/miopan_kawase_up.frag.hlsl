cbuffer KawaseUpUniforms : register(b0, space3)
{
    float4 uTexelOffset; // xy: half-texel step (1 / srcSize), z: blend weight, w: unused
};

Texture2D uSourceTex        : register(t0, space2);
SamplerState uSourceSampler : register(s0, space2);

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV      : TEXCOORD0;
};

float4 main(PSInput input) : SV_Target0
{
    float2 hp = uTexelOffset.xy;
    float3 sum = 0.0.xxx;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2(-hp.x * 2.0,  0.0)).rgb;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2(-hp.x,        hp.y)).rgb * 2.0;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2( 0.0,         hp.y * 2.0)).rgb;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2( hp.x,        hp.y)).rgb * 2.0;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2( hp.x * 2.0,  0.0)).rgb;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2( hp.x,       -hp.y)).rgb * 2.0;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2( 0.0,        -hp.y * 2.0)).rgb;
    sum += uSourceTex.Sample(uSourceSampler, input.vUV + float2(-hp.x,       -hp.y)).rgb * 2.0;

    float weight = uTexelOffset.z > 0.0 ? uTexelOffset.z : 1.0;
    return float4(max(sum * (1.0 / 12.0) * weight, 0.0.xxx), 1.0);
}
