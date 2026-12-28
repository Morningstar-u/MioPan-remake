cbuffer GtaoLiteUniforms : register(b0, space3)
{
    float4 uRenderSize;   // xy: target px, zw: 1 / target px
    float4 uDepthParams;  // x: near_m, y: far_m, z: reversedZ (1.0), w: radius_px
    float4 uAoParams;     // x: intensity, y: bias, z: power, w: frame_jitter
};

Texture2D uSceneDepth      : register(t0, space2);
SamplerState uDepthSampler : register(s0, space2);

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV      : TEXCOORD0;
};

float LinearizeDepth(float rawDepth)
{
    float nearZ = max(uDepthParams.x, 0.01);
    float farZ = max(uDepthParams.y, nearZ + 1.0);
    if (uDepthParams.z > 0.5)
    {
        return (nearZ * farZ) / max(rawDepth * (farZ - nearZ) + nearZ, 1e-4);
    }
    return (nearZ * farZ) / max(farZ - rawDepth * (farZ - nearZ), 1e-4);
}

float InterleavedNoise(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}
float4 main(PSInput input) : SV_Target0
{
    float rawCenter = uSceneDepth.SampleLevel(uDepthSampler, input.vUV, 0).r;
    bool revZ = uDepthParams.z > 0.5;
    if ((revZ && rawCenter <= 0.0001) || (!revZ && rawCenter >= 0.9999))
    {
        return float4(1.0, 1.0, 1.0, 1.0);
    }

    float centerZ = LinearizeDepth(rawCenter);
    float radiusPx = clamp(uDepthParams.w, 2.0, 28.0);
    float distanceScale = clamp(4.0 / max(centerZ, 1.0), 0.35, 1.85);
    float2 stepUv = uRenderSize.zw * (radiusPx * distanceScale);

    float angle = (InterleavedNoise(input.position.xy) + uAoParams.w) * 6.2831853;
    float s = sin(angle);
    float c = cos(angle);
    float2x2 rot = float2x2(c, -s, s, c);

    // 4-sample UE5 GTAO-Lite cross pattern (horizon cosine approximation)
    static const float2 kDirs[4] = {
        float2( 1.0,  0.0),
        float2(-1.0,  0.0),
        float2( 0.0,  1.0),
        float2( 0.0, -1.0)
    };

    float bias = max(uAoParams.y, 0.02);
    float occ = 0.0;
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        float2 dir = mul(rot, kDirs[i]);
        float2 sampleUv = clamp(input.vUV + dir * stepUv, 0.001.xx, 0.999.xx);
        float sampleZ = LinearizeDepth(uSceneDepth.SampleLevel(uDepthSampler, sampleUv, 0).r);
        float dz = centerZ - sampleZ;
        float rangeCheck = smoothstep(2.6, 0.05, abs(dz));
        occ += saturate((dz - bias) / max(0.35 + centerZ * 0.04, 0.1)) * rangeCheck;
    }

    float ao = 1.0 - (occ * 0.25) * saturate(uAoParams.x);
    ao = pow(saturate(ao), max(uAoParams.z, 0.5));
    return float4(ao, ao, ao, 1.0);
}
