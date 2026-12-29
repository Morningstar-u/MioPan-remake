cbuffer KatanaPostUniforms : register(b0, space3)
{
    column_major float4x4 uInvViewProj;
    float4 uCameraPos;    // xyz: world pos, w: time (sec)
    float4 uFogColor;     // rgb: nocturnal mist color, w: fogDensity
    float4 uFogHeight;    // x: ground height Y, y: falloff, z: max opacity, w: reversedZ (1.0)
    float4 uBloomParams;  // x: bloom intensity, y: godray intensity, z: ao strength, w: exposure
    float4 uGradeParams;  // x: bleach-bypass strength, y: saturation, z: contrast, w: grain strength
    float4 uLensParams;   // x: barrel distortion, y: chromatic aberration, z: ghost proximity (0..1), w: vignette
    float4 uRemakeParams; // x: rcas sharpen, y: selective crimson/amber/lantern, z: shadow cool tint, w: depth clarity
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

/* 5-tap RCAS-lite edge-adaptive sharpening: keeps Mio's silhouette & ribbon crisp at 0.5x
 * without 8-bit blockiness or ringing halos. */
float3 SampleSceneSharpened(float2 uv, float2 texel, float amount)
{
    float3 c = uSceneColor.Sample(uSceneSampler, uv).rgb;
    if (amount <= 0.001)
    {
        return c;
    }
    float3 n = uSceneColor.Sample(uSceneSampler, clamp(uv + float2(0.0, -texel.y), 0.001.xx, 0.999.xx)).rgb;
    float3 s = uSceneColor.Sample(uSceneSampler, clamp(uv + float2(0.0,  texel.y), 0.001.xx, 0.999.xx)).rgb;
    float3 e = uSceneColor.Sample(uSceneSampler, clamp(uv + float2( texel.x, 0.0), 0.001.xx, 0.999.xx)).rgb;
    float3 w = uSceneColor.Sample(uSceneSampler, clamp(uv + float2(-texel.x, 0.0), 0.001.xx, 0.999.xx)).rgb;

    float3 minC = min(c, min(min(n, s), min(e, w)));
    float3 maxC = max(c, max(max(n, s), max(e, w)));
    float3 avg = (n + s + e + w) * 0.25;
    float3 sharp = c + (c - avg) * (amount * 1.15);
    return clamp(sharp, minC, maxC);
}

float DepthEdgeMask(float2 uv, float2 texel, float centerDepth)
{
    float dN = uSceneDepth.SampleLevel(uDepthSampler, clamp(uv + float2(0.0, -texel.y), 0.001.xx, 0.999.xx), 0).r;
    float dE = uSceneDepth.SampleLevel(uDepthSampler, clamp(uv + float2( texel.x, 0.0), 0.001.xx, 0.999.xx), 0).r;
    float dW = uSceneDepth.SampleLevel(uDepthSampler, clamp(uv + float2(-texel.x, 0.0), 0.001.xx, 0.999.xx), 0).r;
    float grad = max(abs(centerDepth - dN), max(abs(centerDepth - dE), abs(centerDepth - dW)));
    float rel = grad / max(centerDepth, 0.002);
    return smoothstep(0.14, 0.55, rel);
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

/* Calibrated to actual Fatal Frame II Remake gameplay:
 * - Obsidian deep blacks preserved (no additive blue wash indoors)
 * - Neutral ash-umber midtones (subtle bleach-bypass)
 * - Subtle cool slate-blue bias only multiplicatively in shadows
 * - Vivid crimson (butterflies/ghosts) + vermilion-amber (lanterns/candles) preserved */
float3 KatanaRemakeGrade(float3 col, float amount, float sat, float contrast,
                         float selectiveAccent, float coolShadow)
{
    float luma = dot(col, float3(0.2126, 0.7152, 0.0722));
    float3 neutral = luma.xxx;
    float3 blendA = 2.0 * col * neutral;
    float3 blendB = 1.0 - 2.0 * (1.0 - col) * (1.0 - neutral);
    float3 bleach = lerp(blendA, blendB, step(0.45.xxx, neutral));

    float redDom = saturate((col.r - max(col.g, col.b)) * 3.0);
    float vermilionDom = saturate((col.r - col.b) * 2.4) * saturate(col.g * 1.8) * saturate((col.r - col.g * 0.65) * 2.2);
    float amberDom = saturate((min(col.r, col.g) - col.b) * 2.6) * saturate(col.r * 1.3);
    float accentMask = saturate(max(redDom, max(vermilionDom * 0.95, amberDom * 0.85))) * saturate(selectiveAccent);

    col = lerp(col, bleach, saturate(amount) * (1.0 - accentMask * 0.78));

    // Multiplicative cool-slate shadow bias: keeps deep blacks pure obsidian, never milky blue
    luma = dot(col, float3(0.2126, 0.7152, 0.0722));
    float shadowMask = smoothstep(0.015, 0.06, luma) * (1.0 - smoothstep(0.12, 0.48, luma));
    float highMask = smoothstep(0.55, 0.96, luma);
    float3 shadowTint = float3(0.90, 0.95, 1.08);
    float3 highlightTint = float3(1.03, 1.00, 0.96);
    col = lerp(col, col * shadowTint, shadowMask * saturate(coolShadow));
    col = lerp(col, col * highlightTint, highMask * 0.22);

    luma = dot(col, float3(0.2126, 0.7152, 0.0722));
    float localSat = lerp(sat, max(sat, 1.28), accentMask);
    col = lerp(luma.xxx, col, localSat);

    // Subtle filmic glow on crimson butterflies & orange-vermilion hanging lanterns
    col += col * float3(0.22, 0.03, 0.04) * (redDom * selectiveAccent * 0.38);
    col += col * float3(0.20, 0.08, 0.01) * (vermilionDom * selectiveAccent * 0.34);
    col += col * float3(0.16, 0.11, 0.02) * (amberDom * selectiveAccent * 0.24);

    // Pivot slightly below 0.5 so shadows stay rich & crisp without crushing faces
    col = (col - 0.46.xxx) * contrast + 0.46.xxx;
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
    // Keep foreground (0..2.8m around Mio) crisp & fog-free like the remake video
    float nearClear = smoothstep(2.0, 6.0, distM);
    float heightDelta = max(abs(worldPos.y - uFogHeight.x) * 0.002105, 0.0);
    float heightAtten = exp(-heightDelta * max(uFogHeight.y, 0.1));
    float opticalDepth = max(distM - 1.6, 0.0) * uFogColor.w * lerp(0.45, 1.40, heightAtten);
    float fogFactor = saturate((1.0 - exp(-opticalDepth)) * saturate(uFogHeight.z) * nearClear);
    return lerp(col, uFogColor.rgb, fogFactor);
}

float4 main(PSInput input) : SV_Target0
{
    float2 uv = BarrelDistort(input.vUV, uLensParams.x);
    if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0)
    {
        return float4(0.0, 0.0, 0.0, 1.0);
    }

    uint texW = 1, texH = 1;
    uSceneColor.GetDimensions(texW, texH);
    float2 texel = float2(1.0 / max((float)texW, 1.0), 1.0 / max((float)texH, 1.0));

    float3 col = SampleSceneSharpened(uv, texel, uRemakeParams.x);
    float caAmount = uLensParams.y + uLensParams.z * 0.0050;
    if (caAmount > 0.00015)
    {
        float2 dir = uv - 0.5.xx;
        float2 shift = dir * caAmount;
        col.r = lerp(col.r, uSceneColor.Sample(uSceneSampler, clamp(uv + shift, 0.001.xx, 0.999.xx)).r, 0.85);
        col.b = lerp(col.b, uSceneColor.Sample(uSceneSampler, clamp(uv - shift, 0.001.xx, 0.999.xx)).b, 0.85);
    }

    float rawDepth = uSceneDepth.SampleLevel(uDepthSampler, uv, 0).r;

    if (uRemakeParams.w > 0.01)
    {
        float edge = DepthEdgeMask(uv, texel, rawDepth);
        float nearFade = uFogHeight.w > 0.5 ? saturate(rawDepth * 6.0) : saturate((1.0 - rawDepth) * 6.0);
        col *= (1.0 - edge * nearFade * uRemakeParams.w * 0.26);
    }

    float ao = uAoTex.Sample(uAoSampler, uv).r;
    col *= lerp(1.0, ao, saturate(uBloomParams.z));

    col = ApplyHeightDepthFog(col, uv, rawDepth);

    // Volumetric moon god rays + Dual-Kawase bloom with soft lantern/crimson halation
    col += uGodRayTex.Sample(uRaySampler, uv).rgb * max(uBloomParams.y, 0.0);
    float3 bloom = uBloomTex.Sample(uBloomSampler, uv).rgb;
    float3 halation = bloom * lerp(1.0.xxx, float3(1.10, 0.97, 0.96), saturate(uRemakeParams.y * 0.55));
    col += halation * max(uBloomParams.x, 0.0);

    col *= max(uBloomParams.w, 0.05);
    col = AcesFilmic(col);
    col = KatanaRemakeGrade(col, uGradeParams.x, uGradeParams.y, uGradeParams.z,
                            uRemakeParams.y, uRemakeParams.z);

    float2 dir = uv - 0.5.xx;
    float vig = smoothstep(1.30, 0.34, length(dir * float2(1.14, 1.0)));
    col *= lerp(1.0, vig, saturate(uLensParams.w));

    float grain = (Hash12(floor(input.position.xy) + frac(uCameraPos.w * 13.37) * 191.0) - 0.5);
    col += grain * max(uGradeParams.w, 0.0);

    return float4(saturate(col), 1.0);
}
