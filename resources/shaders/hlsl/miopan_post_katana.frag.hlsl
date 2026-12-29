cbuffer KatanaPostUniforms : register(b0, space3)
{
    column_major float4x4 uInvViewProj;
    float4 uCameraPos;    // xyz: world pos, w: time (sec)
    float4 uFogColor;     // rgb: nocturnal mist color, w: fogDensity
    float4 uFogHeight;    // x: ground height Y, y: falloff, z: max opacity, w: reversedZ (1.0)
    float4 uBloomParams;  // x: bloom intensity, y: godray intensity, z: ao/ssilvb strength, w: exposure
    float4 uGradeParams;  // x: bleach-bypass strength, y: saturation, z: contrast, w: grain strength
    float4 uLensParams;   // x: barrel distortion, y: chromatic aberration, z: ghost proximity (0..1), w: vignette
    float4 uRemakeParams; // x: rcas_sharpen, y: selective_crimson, z: shadow_cool_tint, w: depth_clarity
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

float InterleavedGradientNoise(float2 pixel, float t)
{
    float2 p = pixel + frac(t * 7.13) * 19.0;
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}

float Luma(float3 c)
{
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

float3 AgxSoftCurve(float3 x)
{
    x = max(x, 0.0.xxx);
    float3 toe = x * (0.94.xxx + x * 0.45.xxx) / (1.0.xxx + x * 0.92.xxx + 0.14.xxx);
    float3 agx = (x * (2.25 * x + 0.08)) / (x * (2.15 * x + 0.62) + 0.085);
    float l = Luma(x);
    return saturate(lerp(toe, agx, smoothstep(0.04, 0.45, l)));
}

float3 RemakeColorScience(float3 col, float bleachAmt, float sat, float contrast,
                          float selectiveCrimson, float shadowCoolTint)
{
    float luma = Luma(col);

    float3 neutral = luma.xxx;
    float3 softBleach = lerp(col, lerp(col, neutral, 0.32), smoothstep(0.25, 0.85, luma));
    col = lerp(col, softBleach, saturate(bleachAmt) * 0.65);

    float shadowMask = 1.0 - smoothstep(0.03, 0.36, luma);
    col = lerp(col, col * float3(0.92, 0.96, 1.06), shadowMask * saturate(shadowCoolTint));

    float redLead = saturate((col.r - max(col.g, col.b) * 0.92) * 3.2);
    float amberLead = saturate((min(col.r, col.g * 1.15) - col.b * 1.25) * 2.5);
    float warmKeep = saturate(max(redLead, amberLead * 0.8)) * saturate(selectiveCrimson);

    float satEff = lerp(sat, max(sat, 1.16), warmKeep);
    luma = Luma(col);
    col = lerp(luma.xxx, col, satEff);

    col = (col - 0.42.xxx) * contrast + 0.42.xxx;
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
    float distM = length(worldPos - uCameraPos.xyz) * 0.002105;
    float heightDelta = max(abs(worldPos.y - uFogHeight.x) * 0.002105, 0.0);
    float heightAtten = exp(-heightDelta * max(uFogHeight.y, 0.1));
    float opticalDepth = distM * uFogColor.w * lerp(0.45, 1.35, heightAtten);
    float fogFactor = saturate((1.0 - exp(-opticalDepth)) * saturate(uFogHeight.z));
    return lerp(col, uFogColor.rgb, fogFactor);
}

float3 SampleSharpenedScene(float2 uv, float sharpAmt, float clarityAmt)
{
    uint w = 1, h = 1;
    uSceneColor.GetDimensions(w, h);
    float2 px = 1.0 / max(float2(w, h), 1.0.xx);

    float3 c = uSceneColor.SampleLevel(uSceneSampler, uv, 0).rgb;
    if (sharpAmt <= 0.001 && clarityAmt <= 0.001)
    {
        return c;
    }

    float3 n = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2(0.0, -px.y), 0.001.xx, 0.999.xx), 0).rgb;
    float3 s = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2(0.0,  px.y), 0.001.xx, 0.999.xx), 0).rgb;
    float3 e = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2( px.x, 0.0), 0.001.xx, 0.999.xx), 0).rgb;
    float3 wC = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2(-px.x, 0.0), 0.001.xx, 0.999.xx), 0).rgb;

    float3 minNbr = min(min(n, s), min(e, wC));
    float3 maxNbr = max(max(n, s), max(e, wC));
    float3 avgNbr = (n + s + e + wC) * 0.25;
    float3 highFreq = c - avgNbr;
    float edgeMask = 1.0 - saturate(length(maxNbr - minNbr) * 2.2);
    float3 sharpened = c + highFreq * (sharpAmt * 0.65 * edgeMask);

    sharpened += highFreq * (clarityAmt * 0.35);
    return max(sharpened, 0.0.xxx);
}

float4 main(PSInput input) : SV_Target0
{
    float2 uv = BarrelDistort(input.vUV, uLensParams.x);
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    float3 col = SampleSharpenedScene(uv, uRemakeParams.x, uRemakeParams.w);

    float2 dir = uv - 0.5.xx;
    float caAmount = uLensParams.y + uLensParams.z * 0.0065;
    if (caAmount > 0.0001)
    {
        float2 shift = dir * caAmount;
        col.r = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + shift, 0.001.xx, 0.999.xx), 0).r;
        col.b = uSceneColor.SampleLevel(uSceneSampler, clamp(uv - shift, 0.001.xx, 0.999.xx), 0).b;
    }

    float rawDepth = uSceneDepth.SampleLevel(uDepthSampler, uv, 0).r;

    if (uBloomParams.z > 0.001)
    {
        float4 gi = uAoTex.Sample(uAoSampler, uv);
        col *= lerp(1.0, gi.a, saturate(uBloomParams.z));
        col += gi.rgb * (saturate(uBloomParams.z) * 0.48);
    }

    col = ApplyHeightDepthFog(col, uv, rawDepth);

    col += uGodRayTex.Sample(uRaySampler, uv).rgb * max(uBloomParams.y, 0.0);
    col += uBloomTex.Sample(uBloomSampler, uv).rgb * max(uBloomParams.x, 0.0);

    col *= max(uBloomParams.w, 0.05);
    col = AgxSoftCurve(col);
    col = RemakeColorScience(col, uGradeParams.x, uGradeParams.y, uGradeParams.z,
                             uRemakeParams.y, uRemakeParams.z);

    float vig = smoothstep(1.28, 0.38, length(dir * float2(1.12, 1.0)));
    col *= lerp(1.0, vig, saturate(uLensParams.w));

    float ign = InterleavedGradientNoise(input.position.xy, uCameraPos.w) - 0.5;
    col += ign * max(uGradeParams.w, 0.0025);

    return float4(saturate(col), 1.0);
}
