cbuffer GtaoLiteUniforms : register(b0, space3)
{
    float4 uRenderSize;   // xy: target px, zw: 1 / target px
    float4 uDepthParams;  // x: near_m, y: far_m, z: reversedZ (1.0), w: radius_px
    float4 uAoParams;     // x: intensity, y: bias, z: power, w: frame_jitter
};

Texture2D uSceneDepth      : register(t0, space2);
SamplerState uDepthSampler : register(s0, space2);
Texture2D uSceneColor      : register(t1, space2);
SamplerState uColorSampler : register(s1, space2);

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

float3 ViewSpacePosApprox(float2 uv, float z)
{
    float2 ndc = float2(uv.x * 2.0 - 1.0, (1.0 - uv.y) * 2.0 - 1.0);
    return float3(ndc * z * 0.72, z);
}

float4 main(PSInput input) : SV_Target0
{
    float rawCenter = uSceneDepth.SampleLevel(uDepthSampler, input.vUV, 0).r;
    bool revZ = uDepthParams.z > 0.5;
    if ((revZ && rawCenter <= 0.0001) || (!revZ && rawCenter >= 0.9999))
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    float centerZ = LinearizeDepth(rawCenter);
    float3 P = ViewSpacePosApprox(input.vUV, centerZ);

    float zR = LinearizeDepth(uSceneDepth.SampleLevel(uDepthSampler, clamp(input.vUV + float2(uRenderSize.z, 0.0), 0.001.xx, 0.999.xx), 0).r);
    float zL = LinearizeDepth(uSceneDepth.SampleLevel(uDepthSampler, clamp(input.vUV - float2(uRenderSize.z, 0.0), 0.001.xx, 0.999.xx), 0).r);
    float zD = LinearizeDepth(uSceneDepth.SampleLevel(uDepthSampler, clamp(input.vUV + float2(0.0, uRenderSize.w), 0.001.xx, 0.999.xx), 0).r);
    float zU = LinearizeDepth(uSceneDepth.SampleLevel(uDepthSampler, clamp(input.vUV - float2(0.0, uRenderSize.w), 0.001.xx, 0.999.xx), 0).r);

    float3 dPdx = (abs(zR - centerZ) < abs(centerZ - zL))
                      ? (ViewSpacePosApprox(input.vUV + float2(uRenderSize.z, 0.0), zR) - P)
                      : (P - ViewSpacePosApprox(input.vUV - float2(uRenderSize.z, 0.0), zL));
    float3 dPdy = (abs(zD - centerZ) < abs(centerZ - zU))
                      ? (ViewSpacePosApprox(input.vUV + float2(0.0, uRenderSize.w), zD) - P)
                      : (P - ViewSpacePosApprox(input.vUV - float2(0.0, uRenderSize.w), zU));
    float3 N = normalize(cross(dPdy, dPdx));

    float radiusPx = clamp(uDepthParams.w, 4.0, 24.0);
    float distanceScale = clamp(3.8 / max(centerZ, 0.8), 0.40, 1.85);
    float2 stepUv = uRenderSize.zw * (radiusPx * distanceScale);

    float angle = (InterleavedNoise(input.position.xy) + uAoParams.w) * 6.2831853;
    float s = sin(angle);
    float c = cos(angle);
    float2x2 rot = float2x2(c, -s, s, c);

    static const float2 kDirs[6] = {
        float2( 1.0,  0.0),
        float2(-1.0,  0.0),
        float2( 0.5,  0.8660254),
        float2(-0.5, -0.8660254),
        float2(-0.5,  0.8660254),
        float2( 0.5, -0.8660254)
    };

    float occ = 0.0;
    float3 indirectBounce = 0.0.xxx;
    float thicknessM = 0.85;

    [unroll]
    for (int i = 0; i < 6; ++i)
    {
        float2 dir = mul(rot, kDirs[i]);
        float ringScale = (i & 1) == 0 ? 0.55 : 1.0;
        float2 sampleUv = clamp(input.vUV + dir * stepUv * ringScale, 0.001.xx, 0.999.xx);
        float rawS = uSceneDepth.SampleLevel(uDepthSampler, sampleUv, 0).r;
        if ((revZ && rawS <= 0.0001) || (!revZ && rawS >= 0.9999))
        {
            continue;
        }
        float sampleZ = LinearizeDepth(rawS);
        float3 S = ViewSpacePosApprox(sampleUv, sampleZ);
        float3 delta = S - P;
        float dist = length(delta);
        if (dist <= 1e-4)
        {
            continue;
        }
        float3 Vdir = delta / dist;
        float ndotv = max(dot(N, Vdir) - 0.12, 0.0);
        float rangeAtten = 1.0 - smoothstep(0.15, thicknessM * 2.2, dist);
        float contrib = ndotv * rangeAtten;
        occ += contrib;

        float3 sCol = uSceneColor.SampleLevel(uColorSampler, sampleUv, 0).rgb;
        float sLuma = dot(sCol, float3(0.2126, 0.7152, 0.0722));
        float bounceMask = smoothstep(0.16, 0.85, sLuma) * rangeAtten * (1.0 - saturate(ndotv * 0.5));
        indirectBounce += sCol * bounceMask;
    }

    float ao = 1.0 - saturate((occ / 6.0) * 1.45) * saturate(uAoParams.x);
    ao = pow(saturate(ao), max(uAoParams.z, 0.5));
    indirectBounce = saturate(indirectBounce / 6.0);
    return float4(indirectBounce, ao);
}
