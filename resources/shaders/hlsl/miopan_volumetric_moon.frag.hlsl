cbuffer VolumetricMoonUniforms : register(b0, space3)
{
    float4 uMoonScreenPos; // xy: projected moon UV (0..1), z: moon visibility (0..1), w: reversedZ (1.0)
    float4 uMoonColor;     // rgb: moonlight color, w: intensity
    float4 uRayParams;     // x: density, y: weight, z: decay, w: exposure
};

Texture2D uSceneColor      : register(t0, space2);
SamplerState uSceneSampler : register(s0, space2);
Texture2D uSceneDepth      : register(t1, space2);
SamplerState uDepthSampler : register(s1, space2);

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV      : TEXCOORD0;
};

float SkyVisibility(float2 uv)
{
    float rawDepth = uSceneDepth.SampleLevel(uDepthSampler, uv, 0).r;
    bool revZ = uMoonScreenPos.w > 0.5;
    return revZ
        ? smoothstep(0.0025, 0.0001, rawDepth)
        : smoothstep(0.9975, 0.9999, rawDepth);
}

float InterleavedNoise(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}
float4 main(PSInput input) : SV_Target0
{
    float visibility = saturate(uMoonScreenPos.z) * max(uMoonColor.w, 0.0);
    if (visibility <= 0.001)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    float2 deltaUv = input.vUV - uMoonScreenPos.xy;
    float dist = length(deltaUv);
    float radialFade = exp(-dist * 2.1);
    if (radialFade <= 0.01)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    static const int kSamples = 16;
    float density = clamp(uRayParams.x, 0.1, 1.5);
    float weight = clamp(uRayParams.y, 0.01, 1.0);
    float decay = clamp(uRayParams.z, 0.75, 0.99);
    float exposure = clamp(uRayParams.w, 0.0, 2.0);

    float2 stepUv = deltaUv * (density / (float)kSamples);
    float jitter = InterleavedNoise(input.position.xy);
    float2 curUv = input.vUV - stepUv * jitter;

    float3 accum = 0.0.xxx;
    float illumDecay = 1.0;

    [unroll]
    for (int i = 0; i < kSamples; ++i)
    {
        curUv -= stepUv;
        float2 clampedUv = clamp(curUv, 0.001.xx, 0.999.xx);
        float skyMask = SkyVisibility(clampedUv);
        float3 sampleCol = uSceneColor.SampleLevel(uSceneSampler, clampedUv, 0).rgb;
        float luma = dot(sampleCol, float3(0.2126, 0.7152, 0.0722));
        float3 raySample = lerp(uMoonColor.rgb, sampleCol, 0.35) * (skyMask * (0.25 + luma));
        accum += raySample * (illumDecay * weight);
        illumDecay *= decay;
    }

    float3 result = accum * (exposure * visibility * radialFade / (float)kSamples);
    return float4(max(result, 0.0.xxx), 1.0);
}
