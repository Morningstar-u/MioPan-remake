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
        float cosR = MioPanRemakeLightCurve(dot(N, Ln));
        float area = uBouncePos[i].w;
        float3 bCol = uBounceColour[i].rgb;
        float warmB = saturate((bCol.r - bCol.b * 1.04) * 3.4);
        bCol *= lerp(1.0.xxx, float3(1.28, 0.86, 0.48), warmB * 0.80);
        sum += bCol * (area * cosE * cosR / (3.14159265 * d2 + area));
    }
    return sum * 2.65;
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

    float chromatic = smoothstep(0.05, 0.22, sat);
    float achromatic = 1.0 - chromatic;

    float wRed    = MioPanSectorWeight(h6, 0.00, 0.65) * chromatic;
    float wOrange = MioPanSectorWeight(h6, 0.58, 0.55) * chromatic;
    float wYellow = MioPanSectorWeight(h6, 1.12, 0.60) * chromatic;
    float wGreen  = MioPanSectorWeight(h6, 2.05, 0.90) * chromatic;
    float wCyan   = MioPanSectorWeight(h6, 3.00, 0.75) * chromatic;
    float wBlue   = MioPanSectorWeight(h6, 4.02, 0.85) * chromatic;
    float wPurple = MioPanSectorWeight(h6, 5.05, 0.80) * chromatic;

    float skinBand  = wOrange * smoothstep(0.20, 0.44, luma) * (1.0 - smoothstep(0.45, 0.68, sat));
    float woodBand  = saturate(wOrange - skinBand) + wYellow * (1.0 - smoothstep(0.32, 0.62, luma)) * 0.55;
    float darkBand  = achromatic * (1.0 - smoothstep(0.06, 0.20, luma));
    float whiteBand = achromatic * smoothstep(0.56, 0.84, luma);
    float stoneBand = saturate(achromatic - darkBand - whiteBand);

    float litLuma = dot(lit, float3(0.2126, 0.7152, 0.0722));
    float warmLit = saturate((lit.r - lit.b * 1.01) * 2.6);
    float coolLit = saturate((lit.b - lit.r * 1.01) * 2.6);
    float litNorm = smoothstep(0.08, 0.90, litLuma);
    float upFace  = saturate((-N.y) * 0.65 + 0.35);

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
        sheen = pow(saturate(dot(N, H)), 22.0);
    }

    float3 modRgb = 1.0.xxx;
    float3 addLit = 0.0.xxx;

    /* 0 deg Red: unmistakable crimson/scarlet -> deep wine */
    modRgb = lerp(modRgb, lerp(float3(0.90, 0.46, 0.56), float3(1.36, 0.92, 0.90), litNorm), wRed * 0.85);
    addLit += float3(0.14, 0.06, 0.08) * (wRed * fresnel * litNorm);

    /* 35 deg Skin: warm living peach/rose SSS */
    float sss = smoothstep(0.06, 0.50, litLuma) * (1.0 - smoothstep(0.60, 1.30, litLuma));
    modRgb = lerp(modRgb, lerp(float3(1.08, 0.92, 0.86), float3(1.18, 0.88, 0.78), sss), skinBand * 0.70);
    addLit += float3(0.13, 0.06, 0.045) * (skinBand * sss);

    /* Wood / Earth / Bark */
    modRgb = lerp(modRgb, lerp(float3(0.76, 0.86, 1.12), float3(1.26, 0.98, 0.74),
                  saturate(0.42 + warmLit * 0.62 - coolLit * 0.40)), saturate(woodBand) * 0.72);
    addLit += float3(0.15, 0.16, 0.18) * (saturate(woodBand) * sheen * upFace * 0.62);

    /* Yellow / Gold / Brass / Lantern / Flame / Tatami */
    modRgb = lerp(modRgb, lerp(float3(0.84, 0.82, 0.72), float3(1.32, 1.08, 0.68),
                  saturate(litNorm * 0.7 + warmLit * 0.5)), wYellow * 0.78);
    addLit += float3(0.28, 0.20, 0.08) * (wYellow * (sheen * 0.95 + litNorm * 0.35) * saturate(sat * 1.4));

    /* Green / Leaves / Moss / Trees */
    modRgb = lerp(modRgb, float3(0.72, 0.90, 1.14), wGreen * 0.82);
    addLit += float3(0.11, 0.19, 0.22) * (wGreen * fresnel * (coolLit * 0.85 + 0.25));

    /* Cyan / Mist / Water / Ghost */
    modRgb = lerp(modRgb, lerp(float3(0.68, 0.92, 1.22), float3(1.08, 1.10, 1.14), litNorm), wCyan * 0.78);
    addLit += float3(0.18, 0.24, 0.30) * (wCyan * (sheen + fresnel * 0.50));

    /* Blue / Sky / Roof / Wet Stone */
    modRgb = lerp(modRgb, lerp(float3(0.66, 0.82, 1.34), float3(1.04, 1.08, 1.14), litNorm), wBlue * 0.78);
    addLit += float3(0.18, 0.24, 0.34) * (wBlue * (sheen * 0.85 + fresnel * 0.40));

    /* Purple / Magenta / Spectral */
    modRgb = lerp(modRgb, lerp(float3(0.88, 0.70, 1.20), float3(1.14, 0.96, 1.22), litNorm), wPurple * 0.74);
    addLit += float3(0.17, 0.10, 0.24) * (wPurple * fresnel * litNorm);

    /* Dark Hair / Eyes / Iron */
    modRgb = lerp(modRgb, lerp(float3(0.62, 0.70, 0.92), 1.0.xxx, litNorm), darkBand * 0.72);
    addLit += float3(0.36, 0.40, 0.48) * (darkBand * (sheen * 1.25 + fresnel * 0.50) * saturate(litLuma * 1.6 + 0.20));

    /* Stone / Stairs / Ground / Walls */
    float3 stnCurve = lerp(float3(0.72, 0.85, 1.22), float3(1.08, 1.10, 1.14), smoothstep(0.36, 1.02, litLuma));
    modRgb = lerp(modRgb, lerp(1.0.xxx, stnCurve, saturate(coolLit * 0.75 + upFace * 0.45)), stoneBand * 0.76);
    addLit += float3(0.18, 0.22, 0.28) * (stoneBand * sheen * upFace * 0.75);

    /* Bright Shoji / Porcelain / White Cloth */
    modRgb = lerp(modRgb, lerp(float3(0.90, 0.96, 1.12), float3(1.10, 1.02, 0.92), warmLit * 0.65), whiteBand * 0.68);
    addLit += float3(0.18, 0.19, 0.22) * (whiteBand * fresnel * 0.62);

    /* Emissive pop on bright bulbs / lanterns / candles so Bloom catches them strongly */
    float bulbMask = smoothstep(0.62, 0.92, luma) * smoothstep(0.32, 0.88, litLuma);
    addLit += lerp(float3(0.62, 0.66, 0.76), float3(0.88, 0.62, 0.28), warmLit) * bulbMask;

    /* Clamp albedo at exact 254/255 ceiling (0.9960784) so color never slams flat to 1.0 */
    texRgb = clamp(texRgb * modRgb, 0.0.xxx, kMioPanMax8Bit.xxx);
    lit += addLit;

    /* Tight dark undersides taper toward #000000 */
    float underMask = saturate(N.y * 0.5 + 0.5);
    float creviceDark = lerp(1.0, lerp(1.0, 0.32, underMask), smoothstep(0.28, 0.03, litLuma));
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
                  max(uVu1.ambient.www * kMioPanGsModulateUnity, 2.5.xxx));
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
    col.rgb = clamp(col.rgb, 0.0.xxx, kMioPanMax8Bit.xxx);
    return col;
}
