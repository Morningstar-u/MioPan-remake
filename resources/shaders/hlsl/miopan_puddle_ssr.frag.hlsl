cbuffer PuddleSsrUniforms : register(b0, space3)
{
    column_major float4x4 uViewProj;
    column_major float4x4 uInvViewProj;
    float4 uCameraPos;    // xyz: world camera pos, w: u_time (sec)
    float4 uWaterParams;  // x: Y_water height, y: wetness strength, z: ssr steps (0 = Planar only), w: planar weight
    float4 uMoonDir;      // xyz: toward moon, w: specular intensity
    float4 uMoonColor;    // rgb: moonlight color, w: F0 (default 0.02)
    float4 uRenderSize;   // xy: target px, zw: 1 / target px
    float4 uFlags;        // x: y-down world flag (1.0 in PS2 space), y: reversed-Z (1.0), zw: unused
};

Texture2D uSceneColor      : register(t0, space2);
SamplerState uSceneSampler : register(s0, space2);
Texture2D uPlanarReflect   : register(t1, space2);
SamplerState uPlanarSampler: register(s1, space2);
Texture2D uSceneDepth      : register(t2, space2);
SamplerState uDepthSampler : register(s2, space2);

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV      : TEXCOORD0;
};

float Hash21(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}

float ValueNoise2D(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = Hash21(i);
    float b = Hash21(i + float2(1.0, 0.0));
    float c = Hash21(i + float2(0.0, 1.0));
    float d = Hash21(i + float2(1.0, 1.0));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

/* 3-octave world-space wetness noise masking damp stone/wood vs puddles. */
float WetnessNoise3(float2 worldXZ)
{
    float n = 0.0;
    n += ValueNoise2D(worldXZ * 0.0014) * 0.54;
    n += ValueNoise2D(worldXZ * 0.0033 + float2(11.4, 7.1)) * 0.30;
    n += ValueNoise2D(worldXZ * 0.0079 + float2(23.7, 19.3)) * 0.16;
    return n;
}

/* Subtle damp surface ripple (low amplitude like wet stone/wood, not wavy pool). */
float3 WaveNormal(float2 worldXZ, float t, float upSign)
{
    float2 p1 = worldXZ * 0.028 + float2(t * 0.18, t * 0.12);
    float2 p2 = worldXZ * 0.065 + float2(-t * 0.14, t * 0.21);
    float eps = 0.09;

    float h0 = ValueNoise2D(p1) * 0.60 + ValueNoise2D(p2) * 0.40;
    float hx = ValueNoise2D(p1 + float2(eps, 0.0)) * 0.60 +
               ValueNoise2D(p2 + float2(eps, 0.0)) * 0.40;
    float hz = ValueNoise2D(p1 + float2(0.0, eps)) * 0.60 +
               ValueNoise2D(p2 + float2(0.0, eps)) * 0.40;

    float dx = (h0 - hx) * 0.22;
    float dz = (h0 - hz) * 0.22;
    return normalize(float3(dx, upSign, dz));
}

float3 ReconstructWorldPos(float2 uv, float rawDepth)
{
    float2 ndc = float2(uv.x * 2.0 - 1.0, (1.0 - uv.y) * 2.0 - 1.0);
    float4 clip = float4(ndc, rawDepth, 1.0);
    float4 world = mul(uInvViewProj, clip);
    return world.xyz / max(abs(world.w), 1e-6);
}

/* Soft vertical 3-tap blur mimics damp wood/stone elongated lantern reflections. */
float3 SamplePlanarSoft(float2 uv, float blurY)
{
    float3 c0 = uPlanarReflect.SampleLevel(uPlanarSampler, clamp(uv, 0.002.xx, 0.998.xx), 0).rgb;
    float3 c1 = uPlanarReflect.SampleLevel(uPlanarSampler, clamp(uv + float2(0.0,  blurY), 0.002.xx, 0.998.xx), 0).rgb;
    float3 c2 = uPlanarReflect.SampleLevel(uPlanarSampler, clamp(uv + float2(0.0, -blurY), 0.002.xx, 0.998.xx), 0).rgb;
    return c0 * 0.50 + (c1 + c2) * 0.25;
}

bool TraceSSR(float3 worldPos, float3 reflDir, out float2 hitUV, out float fade)
{
    hitUV = 0.0.xx;
    fade = 0.0;
    int maxSteps = clamp((int)uWaterParams.z, 4, 24);
    float stepSize = 140.0;
    float3 rayPos = worldPos + reflDir * 40.0;
    bool revZ = uFlags.y > 0.5;

    [loop]
    for (int i = 0; i < maxSteps; ++i)
    {
        rayPos += reflDir * stepSize;
        stepSize *= 1.20;
        float4 clip = mul(uViewProj, float4(rayPos, 1.0));
        if (clip.w <= 1e-4)
        {
            break;
        }
        float3 ndc = clip.xyz / clip.w;
        float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
        if (uv.x < 0.02 || uv.x > 0.98 || uv.y < 0.02 || uv.y > 0.98)
        {
            break;
        }
        float sceneDepth = uSceneDepth.SampleLevel(uDepthSampler, uv, 0).r;
        float delta = revZ ? (ndc.z - sceneDepth) : (sceneDepth - ndc.z);
        float thick = revZ ? max(0.0025, sceneDepth * 0.18) : 0.014;
        if (delta > 0.0 && delta < thick)
        {
            hitUV = uv;
            float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
            fade = smoothstep(0.02, 0.16, edge) * (1.0 - (float)i / (float)maxSteps);
            return true;
        }
    }
    return false;
}

float4 main(PSInput input) : SV_Target0
{
    float4 sceneCol = uSceneColor.Sample(uSceneSampler, input.vUV);
    float wetnessStrength = saturate(uWaterParams.y);
    if (wetnessStrength <= 0.001)
    {
        return sceneCol;
    }

    float rawDepth = uSceneDepth.SampleLevel(uDepthSampler, input.vUV, 0).r;
    bool revZ = uFlags.y > 0.5;
    if ((revZ && rawDepth <= 0.0001) || (!revZ && rawDepth >= 0.9999))
    {
        return sceneCol;
    }

    float3 worldPos = ReconstructWorldPos(input.vUV, rawDepth);
    float upSign = uFlags.x > 0.5 ? -1.0 : 1.0;

    // Mask pixels near dynamic ground/water plane Y_water (follows Mio's feet)
    float heightDelta = abs(worldPos.y - uWaterParams.x);
    float planeMask = 1.0 - smoothstep(24.0, 140.0, heightDelta);
    if (planeMask <= 0.001)
    {
        return sceneCol;
    }

    float puddleNoise = WetnessNoise3(worldPos.xz);
    float puddleMask = smoothstep(0.32, 0.70, puddleNoise);
    float dampSheen = lerp(0.18, 1.0, puddleMask) * planeMask * wetnessStrength;
    if (dampSheen <= 0.001)
    {
        return sceneCol;
    }

    float3 N = WaveNormal(worldPos.xz, uCameraPos.w, upSign);
    float3 V = normalize(uCameraPos.xyz - worldPos);
    float3 R = reflect(-V, N);

    // Schlick Fresnel
    float f0 = max(uMoonColor.w, 0.05);
    float ndv = saturate(dot(N, V));
    float fresnel = f0 + (1.0 - f0) * pow(1.0 - ndv, 3.4);

    // Real 0.25x planar reflection with soft vertical anisotropy blur (matches damp corridors & lanterns)
    float2 planarUV = input.vUV + N.xz * lerp(0.006, 0.016, puddleMask);
    float blurY = lerp(0.016, 0.006, puddleMask);
    float3 planarCol = SamplePlanarSoft(planarUV, blurY);

    float3 reflCol = planarCol;
    if (uWaterParams.z >= 1.0)
    {
        float2 ssrUV;
        float ssrFade;
        if (TraceSSR(worldPos, R, ssrUV, ssrFade))
        {
            float3 ssrCol = uSceneColor.SampleLevel(uSceneSampler, ssrUV, 0).rgb;
            float ssrMix = saturate(ssrFade * (1.0 - saturate(uWaterParams.w)) * 0.72);
            reflCol = lerp(planarCol, ssrCol, ssrMix);
        }
    }

    // Damp darkening + pinpoint wet moonlight sparkle glints (like wet mud/stone in forest)
    float3 wetBase = sceneCol.rgb * lerp(1.0, 0.72, puddleMask * planeMask * wetnessStrength);
    float sparkleMask = smoothstep(0.76, 0.96, ValueNoise2D(worldPos.xz * 0.14)) * dampSheen;
    float3 H = normalize(normalize(uMoonDir.xyz) + V);
    float spec = pow(saturate(dot(N, H)), 140.0) * uMoonDir.w;
    float glint = pow(saturate(dot(N, H)), 38.0) * sparkleMask * uMoonDir.w * 0.35;

    float reflectBlend = saturate(fresnel * dampSheen * 0.80);
    float3 outCol = lerp(wetBase, reflCol, reflectBlend) +
                    uMoonColor.rgb * (spec * dampSheen * 0.50 + glint);
    return float4(outCol, sceneCol.a);
}
