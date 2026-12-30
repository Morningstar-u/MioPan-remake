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
    if (abs(k) <= 1e-5) { return uv; }
    float2 centered = uv * 2.0 - 1.0;
    centered *= 1.0 + k * dot(centered, centered);
    return centered * 0.5 + 0.5;
}

float Hash21(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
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

float3 RotateHue(float3 col, float angleRad)
{
    if (abs(angleRad) < 1e-4) { return col; }
    const float invSqrt3 = 0.57735027;
    float c = cos(angleRad);
    float s = sin(angleRad);
    float kDotC = (col.r + col.g + col.b) * invSqrt3;
    float3 kCrossC = float3(col.g - col.b, col.b - col.r, col.r - col.g) * invSqrt3;
    return max(col * c + kCrossC * s + (invSqrt3 * kDotC * (1.0 - c)).xxx, 0.0.xxx);
}

/* Open dark areas keep subtle indigo-slate readability, while tight corners
 * (low cornerMask from SSILVB AO) drop cleanly all the way to #000000. */
float3 ShadowSlateLift(float3 x, float coolStrength, float sceneCool, float cornerMask)
{
    float l = Luma(x);
    float shadowMask = (1.0 - smoothstep(0.015, 0.30, l)) * cornerMask;
    float pathMidMask = smoothstep(0.04, 0.22, l) * (1.0 - smoothstep(0.24, 0.52, l)) * cornerMask;
    float3 warmFloor = float3(0.014, 0.016, 0.024);
    float3 coolFloor = float3(0.013, 0.024, 0.048);
    float3 floorCol = lerp(warmFloor, coolFloor, saturate(coolStrength * (0.55 + 0.45 * sceneCool)));
    float3 pathCol = float3(0.010, 0.018, 0.032) * saturate(coolStrength * sceneCool);
    return max(x + floorCol * shadowMask + pathCol * pathMidMask, 0.0.xxx);
}

float3 AgxSoftCurve(float3 x)
{
    x = max(x, 0.0.xxx);
    float3 toe = x * (0.98.xxx + x * 0.48.xxx) / (1.0.xxx + x * 0.90.xxx + 0.12.xxx);
    float3 agx = (x * (2.38 * x + 0.09)) / (x * (2.06 * x + 0.58) + 0.078);
    float l = Luma(x);
    float3 mapped = saturate(lerp(toe, agx, smoothstep(0.04, 0.42, l)));

    float hl = smoothstep(0.52, 0.95, Luma(mapped));
    float hl2 = hl * hl;
    float3 whiteTip = lerp(Luma(mapped).xxx, float3(0.98, 0.99, 1.00), 0.26);
    return saturate(lerp(mapped, whiteTip, hl2 * 0.78));
}

float3 RemakeDiamondColorScience(float3 col, float bleachAmt, float sat, float contrast,
                                 float selectiveCrimson, float shadowCoolTint, float sceneCool)
{
    float luma = Luma(col);

    float blueLead  = saturate((col.b - max(col.r, col.g) * 0.92) * 3.0);
    float greenLead = saturate((col.g - max(col.r, col.b) * 0.94) * 3.0);
    float redLead   = saturate((col.r - max(col.g, col.b) * 0.90) * 3.4);
    float amberLead = saturate((min(col.r, col.g * 1.18) - col.b * 1.25) * 2.6);
    float brownWood = saturate((col.r - col.b) * 2.4) * (1.0 - smoothstep(0.22, 0.58, luma)) * (1.0 - redLead);

    float shMask = 1.0 - smoothstep(0.04, 0.42, luma);
    float hiMask = smoothstep(0.52, 0.95, luma);

    float shHueRad =
        blueLead  * (-0.15) +
        greenLead * (-0.19) +
        (redLead + brownWood * 0.65) * (+0.11);

    float hiHueRad =
        blueLead  * (+0.11) +
        amberLead * (-0.14) +
        redLead   * (-0.14);

    float sceneHueBias = (sceneCool - 0.5) * 0.06;
    float totalHueRot = (shHueRad * shMask + hiHueRad * hiMask) * lerp(0.75, 1.25, saturate(shadowCoolTint))
                        + sceneHueBias * (shMask * 0.6 + hiMask * 0.4);
    col = RotateHue(col, totalHueRot);

    luma = Luma(col);

    float neutralMask = (1.0 - saturate(max(redLead, amberLead) * 1.5)) * (1.0 - greenLead * 0.65);
    float moonBand = smoothstep(0.06, 0.36, luma) * (1.0 - smoothstep(0.52, 0.88, luma));
    float stoneCoolWeight = neutralMask * moonBand * (0.45 + 0.55 * sceneCool) * saturate(shadowCoolTint);
    float3 moonRamp = lerp(float3(0.74, 0.88, 1.22), float3(0.95, 0.98, 1.04), smoothstep(0.35, 0.78, luma));
    col = lerp(col, col * moonRamp, stoneCoolWeight * 0.74);

    float3 blueMisty = lerp(col, lerp(luma.xxx, float3(0.45, 0.60, 0.80) * (luma * 1.55 + 0.08), 0.55), 0.44);
    col = lerp(col, blueMisty, blueLead * 0.60);

    float3 sageLeaf = lerp(luma.xxx, col * float3(0.80, 0.92, 1.00), 0.60);
    col = lerp(col, sageLeaf, greenLead * 0.74);

    float3 warmUmber = col * float3(1.07, 1.00, 0.89);
    col = lerp(col, warmUmber, brownWood * (0.52 - 0.15 * sceneCool));

    float midBell = smoothstep(0.03, 0.28, luma) * (1.0 - smoothstep(0.58, 0.96, luma));
    float envSat = lerp(0.72, sat, midBell);
    float warmKeep = saturate(max(redLead * selectiveCrimson, amberLead * 0.90 * selectiveCrimson));
    envSat = lerp(envSat, max(envSat, 1.22), warmKeep * (0.45 + 0.55 * midBell));

    float bleachFade = saturate(bleachAmt) * 0.46 * smoothstep(0.24, 0.85, luma);
    envSat *= (1.0 - bleachFade * 0.40);

    luma = Luma(col);
    col = lerp(luma.xxx, col, envSat);

    float3 hiTint = lerp(float3(0.98, 0.99, 1.02), float3(1.04, 1.01, 0.95), amberLead);
    col *= lerp(1.0.xxx, hiTint, hiMask * 0.62);

    /* Preserve true black toe without lifting #000000 corners */
    float toeKeep = smoothstep(0.0, 0.035, luma);
    col = lerp(col * 0.65, saturate((col - 0.43.xxx) * contrast + 0.43.xxx), toeKeep);
    return saturate(col);
}

float DustMoteLayer(float2 uv, float scale, float2 drift, float seed)
{
    float2 p = uv * scale + drift;
    float2 cell = floor(p);
    float2 f = frac(p) - 0.5;
    float rnd = Hash21(cell + seed);
    if (rnd < 0.90) { return 0.0; }
    float2 jitter = float2(Hash21(cell + seed + 13.7), Hash21(cell + seed + 29.3)) - 0.5;
    float d = length(f - jitter * 0.65);
    float twinkle = 0.55 + 0.45 * sin((uCameraPos.w * 2.4) + rnd * 62.83);
    return smoothstep(0.11, 0.0, d) * twinkle;
}

float3 ReconstructWorldPos(float2 uv, float rawDepth)
{
    float2 ndc = float2(uv.x * 2.0 - 1.0, (1.0 - uv.y) * 2.0 - 1.0);
    float4 world = mul(uInvViewProj, float4(ndc, rawDepth, 1.0));
    return world.xyz / max(abs(world.w), 1e-6);
}

float3 ApplyHeightDepthFog(float3 col, float2 uv, float rawDepth)
{
    if (uFogColor.w <= 0.0001) { return col; }
    bool revZ = uFogHeight.w > 0.5;
    if ((revZ && rawDepth <= 0.0001) || (!revZ && rawDepth >= 0.9999)) { return col; }

    float3 worldPos = ReconstructWorldPos(uv, rawDepth);
    float distM = length(worldPos - uCameraPos.xyz) * 0.002105;
    float heightDelta = max(abs(worldPos.y - uFogHeight.x) * 0.002105, 0.0);
    float heightAtten = exp(-heightDelta * max(uFogHeight.y, 0.1));
    float opticalDepth = distM * uFogColor.w * lerp(0.35, 1.15, heightAtten);
    float fogFactor = saturate((1.0 - exp(-opticalDepth)) * saturate(uFogHeight.z));
    float3 fogSlate = max(uFogColor.rgb, float3(0.024, 0.038, 0.062));
    return lerp(col, fogSlate, fogFactor);
}

float3 SampleSharpenedScene(float2 uv, float sharpAmt, float clarityAmt)
{
    uint w = 1, h = 1;
    uSceneColor.GetDimensions(w, h);
    float2 px = 1.0 / max(float2(w, h), 1.0.xx);

    float3 c = uSceneColor.SampleLevel(uSceneSampler, uv, 0).rgb;
    if (sharpAmt <= 0.001 && clarityAmt <= 0.001) { return c; }

    float3 n  = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2(0.0, -px.y), 0.001.xx, 0.999.xx), 0).rgb;
    float3 s  = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2(0.0,  px.y), 0.001.xx, 0.999.xx), 0).rgb;
    float3 e  = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2( px.x, 0.0), 0.001.xx, 0.999.xx), 0).rgb;
    float3 wC = uSceneColor.SampleLevel(uSceneSampler, clamp(uv + float2(-px.x, 0.0), 0.001.xx, 0.999.xx), 0).rgb;

    float3 minNbr = min(min(n, s), min(e, wC));
    float3 maxNbr = max(max(n, s), max(e, wC));
    float3 avgNbr = (n + s + e + wC) * 0.25;
    float3 highFreq = c - avgNbr;
    float edgeMask = 1.0 - saturate(length(maxNbr - minNbr) * 2.2);

    float posEdge = max(Luma(highFreq), 0.0);
    float3 rimPop = float3(0.88, 0.94, 1.00) * (posEdge * clarityAmt * 0.28);
    float3 sharpened = c + highFreq * (sharpAmt * 0.72 * edgeMask + clarityAmt * 0.40) + rimPop;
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
    float sceneCool = saturate((uFogColor.b - uFogColor.r) * 14.0 + 0.5);

    float aoFactor = 1.0;
    if (uBloomParams.z > 0.001)
    {
        float4 gi = uAoTex.Sample(uAoSampler, uv);
        aoFactor = saturate(gi.a);
        col *= lerp(1.0, aoFactor * aoFactor, saturate(uBloomParams.z));
        col += gi.rgb * (saturate(uBloomParams.z) * 0.50 * aoFactor);
    }

    float cornerMask = smoothstep(0.24, 0.85, aoFactor);
    col = ShadowSlateLift(col, max(uRemakeParams.z, 0.45), sceneCool, cornerMask);
    col = ApplyHeightDepthFog(col, uv, rawDepth);

    float3 rayCol = uGodRayTex.Sample(uRaySampler, uv).rgb * max(uBloomParams.y, 0.0);
    float3 bloomCol = uBloomTex.Sample(uBloomSampler, uv).rgb * max(uBloomParams.x, 0.0);
    col += rayCol + bloomCol * 1.25;

    if (uBloomParams.x > 0.05)
    {
        float lightMask = smoothstep(0.14, 0.65, max(Luma(bloomCol), Luma(rayCol) * 1.5));
        if (lightMask > 0.01)
        {
            float t = uCameraPos.w;
            float d1 = DustMoteLayer(uv * float2(1.78, 1.0), 18.0, float2(t * 0.04, -t * 0.07), 1.3);
            float d2 = DustMoteLayer(uv * float2(1.78, 1.0), 29.0, float2(-t * 0.03, -t * 0.05), 7.9);
            col += float3(0.92, 0.96, 1.00) * ((d1 + d2 * 0.7) * lightMask * 0.36);
        }
    }

    col *= max(uBloomParams.w, 0.05);
    col = AgxSoftCurve(col);
    col = RemakeDiamondColorScience(col, uGradeParams.x, uGradeParams.y, uGradeParams.z,
                                    uRemakeParams.y, max(uRemakeParams.z, 0.45), sceneCool);

    /* Tight corner & vignette falloff down to #000000 */
    col *= lerp(1.0, smoothstep(0.05, 0.55, aoFactor), 0.75);
    float vig = smoothstep(1.32, 0.42, length(dir * float2(1.12, 1.0)));
    col *= lerp(1.0, vig, saturate(uLensParams.w));

    /* Fade grain to 0 at #000000 so deep corners stay pure black */
    float ign = InterleavedGradientNoise(input.position.xy, uCameraPos.w) - 0.5;
    col += ign * max(uGradeParams.w, 0.0020) * smoothstep(0.006, 0.06, Luma(col));

    return float4(saturate(col), 1.0);
}
