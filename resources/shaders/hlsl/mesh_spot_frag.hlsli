#define MIKUPAN_CUSTOM_LIGHT_BLOCK
#define MIOPAN_VU1_SOFT_FLASHLIGHT 1
#include "mikupan_common.hlsli"
#include "miopan_vu1_lighting.hlsli"

cbuffer MioPanFragmentLightBlock : register(b1, MIKUPAN_UNIFORM_SPACE)
{
    MioPanVu1LightImage uVu1;
};

#define MIOPAN_BOUNCE_LIGHTS 48
cbuffer MioPanBounceBlock : register(b3, MIKUPAN_UNIFORM_SPACE)
{
    float4 uBounceInfo;
    float4 uBouncePos[MIOPAN_BOUNCE_LIGHTS];
    float4 uBounceNormal[MIOPAN_BOUNCE_LIGHTS];
    float4 uBounceColour[MIOPAN_BOUNCE_LIGHTS];
};

float3 MioPanBounceLight(float3 P, float3 N)
{
    float3 sum = 0.0.xxx;
    int count = min((int)uBounceInfo.x, MIOPAN_BOUNCE_LIGHTS);
    [loop]
    for (int i = 0; i < count; i++)
    {
        float3 L = uBouncePos[i].xyz - P;
        float d2 = max(dot(L, L), 1.0);
        float3 Ln = L * rsqrt(d2);
        float cosE = saturate(-dot(uBounceNormal[i].xyz, Ln));
        float cosR = saturate(dot(N, Ln));
        float area = uBouncePos[i].w;
        float3 bCol = uBounceColour[i].rgb;
        float warmB = saturate((bCol.r - bCol.b * 1.12) * 2.5);
        bCol *= lerp(1.0.xxx, float3(1.12, 0.86, 0.60), warmB * 0.65);
        sum += bCol * (area * cosE * cosR / (3.14159265 * d2 + area));
    }
    return sum;
}

float3 MioPanFlashRoll(float3 x)
{
    const float knee = 1.0;
    const float room = 4.55 - knee;
    float3 over = max(x - knee.xxx, 0.0.xxx);
    return min(x, knee.xxx) + room * (1.0.xxx - exp(-over / room));
}

float3 MioPanFlashAdd(float3 base, float3 flash)
{
    return base + MioPanFlashRoll(base + flash) - MioPanFlashRoll(base);
}

/* Continuous 360-degree Hue-Wheel + Value/Saturation Diamond Material System.
 * Every hue sector (Red, Orange/Skin/Wood, Yellow/Gold/Tatami, Green/Foliage/Moss,
 * Cyan/Mist/Water, Blue/Sky/Tile/Stone, Purple/Spectral) and every achromatic value
 * (Black Hair/Eyes/Iron, Mid Stone/Dirt, Bright Shoji/Porcelain) has its own smooth
 * curve that interacts dynamically with incoming warm/cool light and surface normal. */
float MioPanSectorWeight(float h6, float center6, float width6)
{
    float d = abs(h6 - center6);
    d = min(d, 6.0 - d);
    return saturate(1.0 - d / max(width6, 1e-4));
}

void MioPanApplyFullWheel360(inout float3 texRgb, inout float3 lit, float3 N, float3 P)
{
    float cMax = max(texRgb.r, max(texRgb.g, texRgb.b));
    float cMin = min(texRgb.r, min(texRgb.g, texRgb.b));
    float delta = cMax - cMin;
    float sat = delta / max(cMax, 1e-4);
    float luma = dot(texRgb, float3(0.2126, 0.7152, 0.0722));

    float h6 = 0.0;
    if (delta > 1e-4)
    {
        if (cMax == texRgb.r)      h6 = fmod((texRgb.g - texRgb.b) / delta + 6.0, 6.0);
        else if (cMax == texRgb.g) h6 = (texRgb.b - texRgb.r) / delta + 2.0;
        else                       h6 = (texRgb.r - texRgb.g) / delta + 4.0;
    }

    float chromatic = smoothstep(0.05, 0.24, sat);
    float achromatic = 1.0 - chromatic;

    /* 7 overlapping periodic hue-wheel sectors covering full 0..360 deg */
    float wRed    = MioPanSectorWeight(h6, 0.00, 0.65) * chromatic;
    float wOrange = MioPanSectorWeight(h6, 0.58, 0.55) * chromatic;
    float wYellow = MioPanSectorWeight(h6, 1.12, 0.60) * chromatic;
    float wGreen  = MioPanSectorWeight(h6, 2.05, 0.90) * chromatic;
    float wCyan   = MioPanSectorWeight(h6, 3.00, 0.75) * chromatic;
    float wBlue   = MioPanSectorWeight(h6, 4.02, 0.85) * chromatic;
    float wPurple = MioPanSectorWeight(h6, 5.05, 0.80) * chromatic;

    /* Sub-bands within warm & neutral sectors (skin vs wood, hair/eyes/iron vs stone vs shoji) */
    float skinBand  = wOrange * smoothstep(0.20, 0.44, luma) * (1.0 - smoothstep(0.45, 0.68, sat));
    float woodBand  = saturate(wOrange - skinBand) + wYellow * (1.0 - smoothstep(0.32, 0.62, luma)) * 0.55;
    float darkBand  = achromatic * (1.0 - smoothstep(0.06, 0.20, luma));
    float whiteBand = achromatic * smoothstep(0.56, 0.84, luma);
    float stoneBand = saturate(achromatic - darkBand - whiteBand);

    /* Incoming light temperature & luminance */
    float litLuma = dot(lit, float3(0.2126, 0.7152, 0.0722));
    float warmLit = saturate((lit.r - lit.b * 1.06) * 1.8);
    float coolLit = saturate((lit.b - lit.r * 1.03) * 1.8);
    float litNorm = smoothstep(0.10, 0.95, litLuma);
    float upFace  = saturate((-N.y) * 0.65 + 0.35);

    /* Shared view-space specular & Fresnel */
    float fresnel = 0.0;
    float sheen = 0.0;
    if (uFlashEye.w > 0.5)
    {
        float3 V = MioPanVu1SafeNormalize(uFlashEye.xyz - P);
        float ndv = saturate(dot(N, V));
        float f1 = max(1.0 - ndv, 0.0);
        fresnel = f1 * f1 * f1;
        float3 Lmoon = float3(0.382, -0.785, 0.487);
        float3 H = MioPanVu1SafeNormalize(Lmoon + V);
        sheen = pow(saturate(dot(N, H)), 26.0);
    }

    /* Per-sector continuous Hue-Value-Specular curves */
    float3 modRgb = 1.0.xxx;
    float3 addLit = 0.0.xxx;

    /* 0 deg Red (kimono, ribbons, lacquer, blood): scarlet peak -> deep wine -> #000000 */
    float3 redCurve = lerp(float3(0.86, 0.54, 0.62), float3(1.18, 0.96, 0.94), litNorm);
    modRgb = lerp(modRgb, redCurve, wRed * 0.72);
    addLit += float3(0.07, 0.05, 0.06) * (wRed * fresnel * litNorm);

    /* 35 deg Skin (Mio/Mayu face, neck, hands): warm subsurface terminator + clean rim */
    float sss = smoothstep(0.08, 0.46, litLuma) * (1.0 - smoothstep(0.55, 1.15, litLuma));
    float3 skinCurve = lerp(float3(1.04, 0.93, 0.89), float3(1.10, 0.88, 0.82), sss);
    modRgb = lerp(modRgb, skinCurve, skinBand * 0.58);
    addLit += float3(0.06, 0.032, 0.025) * (skinBand * sss);

    /* 35-65 deg Wood, Earth, Bark, Rust: warm cedar near lantern, cool oak in moonlight */
    float3 woodCurve = lerp(float3(0.82, 0.89, 1.05), float3(1.12, 0.98, 0.82), saturate(0.45 + warmLit * 0.55 - coolLit * 0.35));
    modRgb = lerp(modRgb, woodCurve, saturate(woodBand) * 0.58);
    addLit += float3(0.08, 0.09, 0.11) * (saturate(woodBand) * sheen * upFace * 0.45);

    /* 65 deg Yellow/Gold/Brass/Tatami/Ofuda/Flame: gold-amber in light, muted olive-slate in dark */
    float3 yelCurve = lerp(float3(0.80, 0.82, 0.78), float3(1.14, 1.02, 0.78), saturate(litNorm * 0.7 + warmLit * 0.4));
    modRgb = lerp(modRgb, yelCurve, wYellow * 0.62);
    addLit += float3(0.11, 0.09, 0.05) * (wYellow * sheen * saturate(sat * 1.4));

    /* 120 deg Green (leaves, trees, grass, moss, damp walls): pine-teal curve + translucent rim */
    float3 grnCurve = float3(0.76, 0.88, 1.06);
    modRgb = lerp(modRgb, grnCurve, wGreen * 0.72);
    addLit += float3(0.06, 0.11, 0.13) * (wGreen * fresnel * (coolLit * 0.8 + 0.2));

    /* 180 deg Cyan (mist, water, damp reflection, spirit glow): ice-silver -> abyssal teal */
    float3 cynCurve = lerp(float3(0.72, 0.88, 1.10), float3(1.02, 1.04, 1.06), litNorm);
    modRgb = lerp(modRgb, cynCurve, wCyan * 0.68);
    addLit += float3(0.09, 0.13, 0.16) * (wCyan * (sheen + fresnel * 0.4));

    /* 240 deg Blue (sky, roof tiles, indigo cloth, wet stone): silver peak -> royal blue -> indigo */
    float3 bluCurve = lerp(float3(0.72, 0.82, 1.18), float3(1.00, 1.02, 1.06), litNorm);
    modRgb = lerp(modRgb, bluCurve, wBlue * 0.66);
    addLit += float3(0.10, 0.13, 0.18) * (wBlue * (sheen * 0.7 + fresnel * 0.3));

    /* 300 deg Purple/Magenta (wraith aura, plum silk): lavender peak -> deep plum-black */
    float3 purCurve = lerp(float3(0.84, 0.72, 1.06), float3(1.06, 0.96, 1.08), litNorm);
    modRgb = lerp(modRgb, purCurve, wPurple * 0.64);
    addLit += float3(0.09, 0.06, 0.12) * (wPurple * fresnel * litNorm);

    /* Achromatic Dark (hair, eyes, cast iron): pure indigo-black + crisp specular catchlight */
    float3 drkCurve = lerp(float3(0.66, 0.72, 0.88), 1.0.xxx, litNorm);
    modRgb = lerp(modRgb, drkCurve, darkBand * 0.70);
    addLit += float3(0.22, 0.24, 0.28) * (darkBand * (sheen * 0.95 + fresnel * 0.35) * saturate(litLuma * 1.5 + 0.15));

    /* Achromatic Mid (stone stairs, paths, plaster, gravel): cool moonlit slate ramp + relief */
    float3 stnCurve = lerp(float3(0.78, 0.87, 1.10), float3(1.02, 1.03, 1.05), smoothstep(0.42, 1.05, litLuma));
    modRgb = lerp(modRgb, lerp(1.0.xxx, stnCurve, saturate(coolLit * 0.7 + upFace * 0.35)), stoneBand * 0.65);
    addLit += float3(0.10, 0.12, 0.15) * (stoneBand * sheen * upFace * 0.55);

    /* Achromatic Bright (shoji paper, porcelain, white blouse/skirt): warm ivory under lantern, crisp silver under moon */
    float3 whtCurve = lerp(float3(0.88, 0.93, 1.04), float3(1.02, 0.99, 0.95), warmLit * 0.6);
    modRgb = lerp(modRgb, whtCurve, whiteBand * 0.55);
    addLit += float3(0.08, 0.09, 0.11) * (whiteBand * fresnel * 0.45);

    texRgb = saturate(texRgb * modRgb);
    lit += addLit;

    /* Downward undersides & tight dark crevices taper cleanly toward #000000 */
    float underMask = saturate(N.y * 0.5 + 0.5);
    float creviceDark = lerp(1.0, lerp(1.0, 0.36, underMask), smoothstep(0.32, 0.03, litLuma));
    lit *= creviceDark;
}

struct PSInput
{
    float4 position : SV_Position;
    float2 vUV : TEXCOORD0;
    float2 vDstUV : TEXCOORD1;
    float4 uColor : TEXCOORD2;
    float4 worldPosition : TEXCOORD3;
    float3 worldNormal : TEXCOORD4;
    float4 fogW : TEXCOORD5;
};

float4 main(PSInput input) : SV_Target0
{
#ifdef MIOPAN_VU1_SHADOW_RAYS
    gMioPanRtPixel = input.position.xy;
    MioPanRtLoadMask(input.position.xy, input.worldPosition.xyz,
                     normalize(input.worldNormal));
#endif
    float4 texel = uTexture.Sample(uTextureSampler, input.vUV);

    if (uPadFlags.z != 0)
    {
        float2 texelSize = 1.0 / max(uTextureSize.xy, 1.0.xx);
        float4 soft = texel * 0.40;
        soft += uTexture.Sample(uTextureSampler, input.vUV + float2( texelSize.x, 0.0)) * 0.15;
        soft += uTexture.Sample(uTextureSampler, input.vUV + float2(-texelSize.x, 0.0)) * 0.15;
        soft += uTexture.Sample(uTextureSampler, input.vUV + float2(0.0,  texelSize.y)) * 0.15;
        soft += uTexture.Sample(uTextureSampler, input.vUV + float2(0.0, -texelSize.y)) * 0.15;
        texel = soft;
    }

    float3 N = normalize(input.worldNormal);
    float3 lit = MioPanVu1ToModulate(
        MioPanVu1Evaluate(uVu1, input.worldPosition.xyz, N,
                          MioPanVu1FromModulate(input.uColor.rgb),
                          uVu1.config.z));

    float3 bounce = MioPanBounceLight(input.worldPosition.xyz, N);
#ifdef MIOPAN_VU1_SHADOW_RAYS
    bounce *= pow(gMioPanRtAo, 2.2);
#endif
    float3 flash = gMioPanFlashLinear;
    if (any(bounce > 0.0) || any(flash > 0.0))
    {
        float3 linearLit = MioPanFlashAdd(pow(max(lit, 0.0.xxx), 2.2) + bounce,
                                          flash);
        lit = min(pow(linearLit, 1.0 / 2.2),
                  uVu1.ambient.www * kMioPanGsModulateUnity);
    }

#ifdef MIOPAN_VU1_SHADOW_RAYS
    if ((uRtFlags.x & MIOPAN_RT_DEBUG_LIGHT) != 0)
    {
        return float4(saturate(lit * 0.5), 1.0);
    }
    if ((uRtFlags.x & MIOPAN_RT_DEBUG_AO) != 0)
    {
        return float4(gMioPanRtAo.xxx, 1.0);
    }
    if ((uRtFlags.x & MIOPAN_RT_DEBUG_BOUNCE) != 0)
    {
        return float4(saturate(pow(bounce, 1.0 / 2.2) * 0.5), 1.0);
    }
    if ((uRtFlags.x & MIOPAN_RT_DEBUG_RAYS) != 0)
    {
        float grey = dot(saturate(lit * 0.25), float3(0.3, 0.4, 0.3));
        float shadowed = gMioPanRtTraced > 0.0
            ? gMioPanRtShadowed / gMioPanRtTraced : 0.0;
        float traced = gMioPanRtTraced > 0.0 ? 1.0 : 0.0;
        float missed = gMioPanRtTraced > 0.0
            ? (gMioPanRtTraced - gMioPanRtFromMask) / gMioPanRtTraced : 0.0;
        return float4(grey + shadowed * 0.8,
                      grey + traced * (1.0 - shadowed) * 0.5,
                      grey + missed * 0.7, 1.0);
    }
#endif

    texel.a = MikuPanSharpenAlpha(texel.a, input.vUV);
    if (MikuPanAlphaCutoffFails(texel.a))
    {
        discard;
    }

    MioPanApplyFullWheel360(texel.rgb, lit, N, input.worldPosition.xyz);

    float4 col = texel * float4(lit, input.uColor.a);

    if (MikuPanAlphaTestFails(col.a))
    {
        discard;
    }

    col.rgb = MikuPanApplyGsFog(col.rgb, input.fogW.x);

    if (uParams1.y > 0.001)
    {
        float strength = clamp(uParams1.y, 0.0, 1.0);
        float3 negativeColor = clamp((96.0 / 255.0).xxx - col.rgb,
                                     0.0.xxx, 1.0.xxx);
        col.rgb = lerp(col.rgb, negativeColor, strength);
    }

    if (col.a <= 0.0)
    {
        discard;
    }
    return col;
}
