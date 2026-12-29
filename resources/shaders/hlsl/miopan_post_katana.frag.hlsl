cbuffer KatanaPostUniforms : register(b0, space3)
{
    column_major float4x4 uInvViewProj;
    float4 uCameraPos;    // xyz: world pos, w: time (sec)
    float4 uFogColor;     // rgb: nocturnal mist color (sRGB), w: fogDensity
    float4 uFogHeight;    // x: ground height Y, y: falloff, z: max opacity, w: reversedZ (1.0)
    float4 uBloomParams;  // x: bloom intensity, y: godray intensity, z: ao strength, w: exposure
    float4 uGradeParams;  // x: bleach-bypass strength, y: saturation, z: contrast, w: grain strength
    float4 uLensParams;   // x: barrel distortion, y: chromatic aberration, z: ghost proximity (0..1), w: vignette
    float4 uRemakeParams; // x: CAS sharpen, y: selective crimson/lantern, z: shadow cool tint, w: depth clarity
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

/* IEC 61966-2-1 exact sRGB <-> Linear conversion */
float3 SrgbToLinear(float3 c)
{
    c = max(c, 0.0.xxx);
    float3 lo = c / 12.92;
    float3 hi = pow((c + 0.055) / 1.055, 2.4);
    return lerp(hi, lo, step(c, 0.04045.xxx));
}

float3 LinearToSrgb(float3 c)
{
    c = saturate(c);
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    return lerp(hi, lo, step(c, 0.0031308.xxx));
}

float2 BarrelDistort(float2 uv, float k)
{
    if (abs(k) <= 1e-5) return uv;
    float2 centered = uv * 2.0 - 1.0;
    centered *= 1.0 + k * dot(centered, centered);
    return centered * 0.5 + 0.5;
}

/* Jorge Jimenez Interleaved Gradient Noise (SIGGRAPH 2014): 1 ALU anti-banding dither */
float IGN(float2 px)
{
    return frac(52.9829189 * frac(dot(px, float2(0.06711056, 0.00583715))));
}

/* RGB -> HSV (safe against zero chroma) for skin-safe perceptual hue masking */
float3 RgbToHsv(float3 c)
{
    float4 K = float4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    float4 p = lerp(float4(c.bg, K.wz), float4(c.gb, K.xy), step(c.b, c.g));
    float4 q = lerp(float4(p.xyw, c.r), float4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    float e = 1e-5;
    return float3(abs(q.z + (q.w - q.y) / (6.0 * d + e)), d / (q.x + e), q.x);
}

/* AMD FidelityFX CAS (5-tap cross, operating strictly in linear space) */
float3 SampleSceneCasLinear(float2 uv, float2 texel, float sharpness)
{
    float3 e = SrgbToLinear(uSceneColor.Sample(uSceneSampler, uv).rgb);
    if (sharpness <= 0.001) return e;

    float3 b = SrgbToLinear(uSceneColor.Sample(uSceneSampler, clamp(uv + float2(0.0, -texel.y), 0.001.xx, 0.999.xx)).rgb);
    float3 d = SrgbToLinear(uSceneColor.Sample(uSceneSampler, clamp(uv + float2(-texel.x, 0.0), 0.001.xx, 0.999.xx)).rgb);
    float3 f = SrgbToLinear(uSceneColor.Sample(uSceneSampler, clamp(uv + float2( texel.x, 0.0), 0.001.xx, 0.999.xx)).rgb);
    float3 h = SrgbToLinear(uSceneColor.Sample(uSceneSampler, clamp(uv + float2(0.0,  texel.y), 0.001.xx, 0.999.xx)).rgb);

    // Soft min/max across 5-tap cross (prevents ringing/halos on dark silhouettes)
    float mnG = min(min(b.g, d.g), min(e.g, min(f.g, h.g)));
    float mxG = max(max(b.g, d.g), max(e.g, max(f.g, h.g)));
    float amp = sqrt(saturate(min(mnG, 1.0 - mxG) / max(mxG, 1e-4)));
    float peak = -1.0 / lerp(8.0, 5.0, saturate(sharpness));
    float w = amp * peak;

    float3 rcpW = 1.0 / max(1.0 + 4.0 * w, 0.15);
    float3 outCol = ((b + d + f + h) * w + e) * rcpW;
    return max(outCol, 0.0.xxx);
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

/* ACES Filmic tone mapping curve (Narkowicz fit, linear HDR input) */
float3 AcesFilmic(float3 x)
{
    const float a = 2.51, b = 0.03, c = 2.43, d = 0.59, e = 0.14;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float3 ReconstructWorldPos(float2 uv, float rawDepth)
{
    float2 ndc = float2(uv.x * 2.0 - 1.0, (1.0 - uv.y) * 2.0 - 1.0);
    float4 world = mul(uInvViewProj, float4(ndc, rawDepth, 1.0));
    return world.xyz / max(abs(world.w), 1e-6);
}

float3 ApplyHeightDepthFogLinear(float3 colLin, float2 uv, float rawDepth)
{
    if (uFogColor.w <= 0.0001) return colLin;
    bool revZ = uFogHeight.w > 0.5;
    if ((revZ && rawDepth <= 0.0001) || (!revZ && rawDepth >= 0.9999)) return colLin;

    float3 worldPos = ReconstructWorldPos(uv, rawDepth);
    float distM = length(worldPos - uCameraPos.xyz) * 0.002105;
    float nearClear = smoothstep(2.0, 6.0, distM);
    float heightDelta = max(abs(worldPos.y - uFogHeight.x) * 0.002105, 0.0);
    float heightAtten = exp(-heightDelta * max(uFogHeight.y, 0.1));
    float opticalDepth = max(distM - 1.6, 0.0) * uFogColor.w * lerp(0.45, 1.40, heightAtten);
    float fogFactor = saturate((1.0 - exp(-opticalDepth)) * saturate(uFogHeight.z) * nearClear);
    return lerp(colLin, SrgbToLinear(uFogColor.rgb), fogFactor);
}

/* Katana/UE5 linear-space grading + HSV skin-safe selective crimson/lantern accents */
float3 KatanaLinearGrade(float3 lin, float bleachAmt, float sat, float contrast,
                         float selectiveAccent, float coolShadow)
{
    float luma = dot(lin, float3(0.2126, 0.7152, 0.0722));
    // Auto-detect cool outdoor moonlight pixels vs warm neutral indoor wood pixels
    float pixelCool = saturate((lin.b - lin.r) * 6.0 + 0.22);

    // Multiplicative cool-slate bias ONLY in mid-shadows (keeps pure obsidian blacks deep!)
    float shadowMask = smoothstep(0.002, 0.020, luma) * (1.0 - smoothstep(0.06, 0.30, luma));
    float3 shadowTint = lerp(float3(0.98, 0.96, 0.94), float3(0.82, 0.91, 1.18), pixelCool);
    lin = lerp(lin, lin * shadowTint, shadowMask * saturate(coolShadow));

    // Gentle highlight warm-silver roll
    float highMask = smoothstep(0.32, 0.85, luma);
    lin = lerp(lin, lin * float3(1.04, 1.00, 0.95), highMask * 0.20);

    // Perceptual HSV masking (strictly protects pale skin & desaturated brown wood)
    float3 srgbPreview = LinearToSrgb(lin);
    float3 hsv = RgbToHsv(srgbPreview);
    float hueCrimson = saturate(1.0 - min(hsv.x, 1.0 - hsv.x) / 0.055);
    float hueLantern = saturate(1.0 - abs(hsv.x - 0.072) / 0.065);
    float isCrimson = hueCrimson * smoothstep(0.38, 0.68, hsv.y) * smoothstep(0.03, 0.14, hsv.z);
    float isLantern = hueLantern * smoothstep(0.44, 0.74, hsv.y) * smoothstep(0.20, 0.55, hsv.z);
    float accentMask = saturate(max(isCrimson, isLantern)) * saturate(selectiveAccent);

    // Linear bleach-bypass / cinematic contrast compression (bypassed on crimson & lanterns)
    luma = dot(lin, float3(0.2126, 0.7152, 0.0722));
    float3 bleach = lerp(luma.xxx, lin, 1.0 - saturate(bleachAmt) * 0.55);
    lin = lerp(lin, bleach, saturate(bleachAmt) * (1.0 - accentMask * 0.85));

    // Selective saturation: moody desaturated wood/soil, vivid butterflies & lanterns
    luma = dot(lin, float3(0.2126, 0.7152, 0.0722));
    float localSat = lerp(sat, max(sat, 1.28), accentMask);
    lin = max(lerp(luma.xxx, lin, localSat), 0.0.xxx);

    // Subtle filmic glow on crimson butterflies & fiery orange lanterns (zero neon clipping)
    lin *= 1.0 + float3(0.26, 0.02, 0.03) * (isCrimson * selectiveAccent * 0.35);
    lin *= 1.0 + float3(0.22, 0.09, 0.01) * (isLantern * selectiveAccent * 0.30);

    // Linear power contrast around 0.18 middle-grey (true cinema curve)
    float pivot = 0.18;
    lin = pivot * pow(max(lin / pivot, 0.0.xxx), max(contrast, 0.5));
    return max(lin, 0.0.xxx);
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

    // 1. Decode to linear + AMD CAS 5-tap edge-adaptive sharpening
    float3 col = SampleSceneCasLinear(uv, texel, uRemakeParams.x);

    // 2. Ghost-proximity chromatic aberration (strictly zero when no ghost is nearby)
    float caAmount = uLensParams.y + uLensParams.z * 0.0050;
    if (caAmount > 0.00015)
    {
        float2 shift = (uv - 0.5.xx) * caAmount;
        col.r = lerp(col.r, SrgbToLinear(uSceneColor.Sample(uSceneSampler, clamp(uv + shift, 0.001.xx, 0.999.xx)).rgb).r, 0.85);
        col.b = lerp(col.b, SrgbToLinear(uSceneColor.Sample(uSceneSampler, clamp(uv - shift, 0.001.xx, 0.999.xx)).rgb).b, 0.85);
    }

    float rawDepth = uSceneDepth.SampleLevel(uDepthSampler, uv, 0).r;

    // 3. Gentle silhouette clarity (keeps Mio sharp against dark mist at 0.5x)
    if (uRemakeParams.w > 0.01)
    {
        float edge = DepthEdgeMask(uv, texel, rawDepth);
        float nearFade = uFogHeight.w > 0.5 ? saturate(rawDepth * 6.0) : saturate((1.0 - rawDepth) * 6.0);
        col *= (1.0 - edge * nearFade * uRemakeParams.w * 0.24);
    }

    // 4. Contact AO + Linear Height/Depth Fog
    float ao = uAoTex.Sample(uAoSampler, uv).r;
    col *= lerp(1.0, ao, saturate(uBloomParams.z));
    col = ApplyHeightDepthFogLinear(col, uv, rawDepth);

    // 5. Linear God Rays + Dual-Kawase Bloom (warm-crimson halation tint)
    col += SrgbToLinear(uGodRayTex.Sample(uRaySampler, uv).rgb) * max(uBloomParams.y, 0.0);
    float3 bloomLin = SrgbToLinear(uBloomTex.Sample(uBloomSampler, uv).rgb);
    float3 halation = bloomLin * lerp(1.0.xxx, float3(1.16, 0.96, 0.92), saturate(uRemakeParams.y * 0.55));
    col += halation * max(uBloomParams.x, 0.0);

    // 6. Linear Exposure -> Grade -> ACES Filmic -> Vignette
    col *= max(uBloomParams.w, 0.05);
    col = KatanaLinearGrade(col, uGradeParams.x, uGradeParams.y, uGradeParams.z,
                            uRemakeParams.y, uRemakeParams.z);
    col = AcesFilmic(col);

    float2 dir = uv - 0.5.xx;
    float vig = smoothstep(1.32, 0.36, length(dir * float2(1.14, 1.0)));
    col *= lerp(1.0, vig, saturate(uLensParams.w));

    // 7. Encode sRGB ONCE, then apply IGN anti-banding dither (1/255) + midtone film grain
    float3 outSrgb = LinearToSrgb(col);
    float ign = IGN(floor(input.position.xy) + frac(uCameraPos.w * 7.13) * 61.0) - 0.5;
    float lumaSrgb = dot(outSrgb, float3(0.2126, 0.7152, 0.0722));
    float midWeight = 4.0 * lumaSrgb * (1.0 - lumaSrgb);
    outSrgb += ign * ((1.0 / 255.0) + max(uGradeParams.w, 0.0) * (0.45 + 0.55 * midWeight));

    return float4(saturate(outSrgb), 1.0);
}
