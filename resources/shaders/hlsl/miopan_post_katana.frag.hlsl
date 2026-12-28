cbuffer KatanaPostUniforms : register(b0, space3)
{
    column_major float4x4 uInvViewProj;
    float4 uCameraPos;    // xyz: world pos, w: time (sec)
    float4 uFogColor;     // rgb: nocturnal mist color, w: fogDensity (0.0095 default)
    float4 uFogHeight;    // x: ground height Y, y: falloff, z: max opacity, w: reversedZ (1.0)
    float4 uBloomParams;  // x: bloom intensity, y: godray intensity, z: ao strength, w: exposure
    float4 uGradeParams;  // x: bleach-bypass strength, y: saturation, z: contrast, w: grain strength
    float4 uLensParams;   // x: barrel distortion, y: chromatic aberration, z: ghost proximity (0..1), w: vignette
};

Texture2D uSceneColor      : register(t0, space2);
SamplerState uSceneSampler : register(s0, space2);
Texture2D uBloomTex        : register(t1, space2);
SamplerState uBloomSampler : register(s1, space2);
Texture2D uAoTex           : register(t2, space2);
SamplerState uAoSampler    : register(s2, space2);
Texture2D uGodRayTex       : register(t3, space2);
SamplerState uRaySampler   : register(s3, space2);
Texture2D uSceneDepth      : register(t4, space2);
SamplerState uDepthSampler : register(s4, space2);

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV      : TEXCOORD0;
};

float2 BarrelDistort(float2 uv, float k)
{
    if (abs(k) <= 1e-5)
    {
        return uv;
    }
    float2 centered = uv * 2.0 - 1.0;
    float r2 = dot(centered, centered);
    centered *= 1.0 + k * r2;
    return centered * 0.5 + 0.5;
}

float Hash12(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return frac((p3.x + p3.y) * p3.z);
}
/* ACES Filmic tone mapping curve (Narkowicz fit). */
float3 AcesFilmic(float3 x)
{
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

/* Katana Engine Bleach-Bypass nocturnal color grading LUT approximation. */
float3 KatanaBleachBypass(float3 col, float amount, float sat, float contrast)
{
    float luma = dot(col, float3(0.2126, 0.7152, 0.0722));
    float3 neutral = luma.xxx;
    float3 blendA = 2.0 * col * neutral;
    float3 blendB = 1.0 - 2.0 * (1.0 - col) * (1.0 - neutral);
    float3 bleach = lerp(blendA, blendB, step(0.45.xxx, neutral));
    col = lerp(col, bleach, saturate(amount));

    // Cool nocturnal shadow tint + subtle silver highlight roll
    float shadowMask = 1.0 - smoothstep(0.05, 0.48, luma);
    col = lerp(col, col * float3(0.84, 0.94, 1.12), shadowMask * 0.35);

    luma = dot(col, float3(0.2126, 0.7152, 0.0722));
    col = lerp(luma.xxx, col, sat);
    col = (col - 0.5.xxx) * contrast + 0.5.xxx;
    return saturate(col);
}

float3 ReconstructWorldPos(float2 uv, float rawDepth)
{
    float2 ndc = float2(uv.x * 2.0 - 1.0, (1.0 - uv.y) * 2.0 - 1.0);
    float4 world = mul(uInvViewProj, float4(ndc, rawDepth, 1.0));
    return world.xyz / max(abs(world.w), 1e-6);
}

float3 ApplyHeightDepthFog(float3 col, float2 uv, float rawDepth)
{
    if (uFogColor.w <= 0.0001)
    {
        return col;
    }
    bool revZ = uFogHeight.w > 0.5;
    if ((revZ && rawDepth <= 0.0001) || (!revZ && rawDepth >= 0.9999))
    {
        return col;
    }
    float3 worldPos = ReconstructWorldPos(uv, rawDepth);
    float distM = length(worldPos - uCameraPos.xyz) * 0.002105; // ~1/475 PS2 units -> m
    float heightDelta = max(abs(worldPos.y - uFogHeight.x) * 0.002105, 0.0);
    float heightAtten = exp(-heightDelta * max(uFogHeight.y, 0.1));
    float opticalDepth = distM * uFogColor.w * lerp(0.45, 1.35, heightAtten);
    float fogFactor = saturate((1.0 - exp(-opticalDepth)) * saturate(uFogHeight.z));
    return lerp(col, uFogColor.rgb, fogFactor);
}
float4 main(PSInput input) : SV_Target0
{
    float2 uv = BarrelDistort(input.vUV, uLensParams.x);
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    // Ghost-proximity chromatic aberration
    float2 dir = uv - 0.5.xx;
    float caAmount = uLensParams.y + uLensParams.z * 0.0065;
    float2 shift = dir * caAmount;

    float3 col;
    col.r = uSceneColor.Sample(uSceneSampler, clamp(uv + shift, 0.001.xx, 0.999.xx)).r;
    col.g = uSceneColor.Sample(uSceneSampler, uv).g;
    col.b = uSceneColor.Sample(uSceneSampler, clamp(uv - shift, 0.001.xx, 0.999.xx)).b;

    float rawDepth = uSceneDepth.SampleLevel(uDepthSampler, uv, 0).r;

    // Multiply UE5 GTAO-Lite contact occlusion
    float ao = uAoTex.Sample(uAoSampler, uv).r;
    col *= lerp(1.0, ao, saturate(uBloomParams.z));

    // Ground-hugging exponential height & depth fog
    col = ApplyHeightDepthFog(col, uv, rawDepth);

    // Add volumetric moon god rays + Dual-Kawase bloom
    col += uGodRayTex.Sample(uRaySampler, uv).rgb * max(uBloomParams.y, 0.0);
    col += uBloomTex.Sample(uBloomSampler, uv).rgb * max(uBloomParams.x, 0.0);

    // Exposure -> ACES Filmic -> Katana Bleach-Bypass Nocturnal LUT
    col *= max(uBloomParams.w, 0.05);
    col = AcesFilmic(col);
    col = KatanaBleachBypass(col, uGradeParams.x, uGradeParams.y, uGradeParams.z);

    // Subtle atmospheric vignette
    float vig = smoothstep(1.25, 0.35, length(dir * float2(1.15, 1.0)));
    col *= lerp(1.0, vig, saturate(uLensParams.w));

    // Temporal film grain (subtle horror texture, zero static banding)
    float grain = (Hash12(floor(input.position.xy) + frac(uCameraPos.w * 13.37) * 191.0) - 0.5);
    col += grain * max(uGradeParams.w, 0.0);

    return float4(saturate(col), 1.0);
}
