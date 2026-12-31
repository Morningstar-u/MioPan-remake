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

/* Real physical bounce light from walls, floors, and lamps (24 primary bounces: 8 beam + 16 lamps) */
float3 MioPanBounceLight(float3 P, float3 N)
{
    float3 sum = 0.0.xxx;
    int count = min((int)uBounceInfo.x, 24);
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
        float warmB = saturate((bCol.r - bCol.b * 1.04) * 3.0);
        bCol *= lerp(1.0.xxx, float3(1.20, 0.88, 0.56), warmB * 0.72);
        sum += bCol * (area * cosE * cosR / (3.14159265 * d2 + area));
    }
    return sum * 3.50;
}

float3 MioPanFlashRoll(float3 x)
{
    const float knee = 1.0;
    const float room = 14.0 - knee;
    float3 over = max(x - knee.xxx, 0.0.xxx);
    return min(x, knee.xxx) + room * (1.0.xxx - exp(-over / room));
}

float3 MioPanFlashAdd(float3 base, float3 flash)
{
    return base + MioPanFlashRoll(base + flash) - MioPanFlashRoll(base) + flash * 0.45;
}

float MioPanSectorWeight(float h6, float center6, float width6)
{
    float d = abs(h6 - center6);
    d = min(d, 6.0 - d);
    return saturate(1.0 - d / max(width6, 1e-4));
}

/* Pure 360-degree Hue-Value-Material albedo shaping (zero fake camera-direction light) */
void MioPanApplyFullWheel360(inout float3 texRgb, inout float3 lit, float3 N)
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

    float3 modRgb = 1.0.xxx;

    modRgb = lerp(modRgb, lerp(float3(0.88, 0.48, 0.58), float3(1.24, 0.94, 0.92), litNorm), wRed * 0.82);

    float sss = smoothstep(0.08, 0.48, litLuma) * (1.0 - smoothstep(0.55, 1.15, litLuma));
    modRgb = lerp(modRgb, lerp(float3(1.04, 0.92, 0.88), float3(1.10, 0.88, 0.80), sss), skinBand * 0.64);

    modRgb = lerp(modRgb, lerp(float3(0.78, 0.86, 1.10), float3(1.18, 0.98, 0.78),
                  saturate(0.42 + warmLit * 0.60 - coolLit * 0.38)), saturate(woodBand) * 0.68);

    modRgb = lerp(modRgb, lerp(float3(0.84, 0.82, 0.74), float3(1.22, 1.04, 0.72),
                  saturate(litNorm * 0.7 + warmLit * 0.45)), wYellow * 0.72);

    modRgb = lerp(modRgb, float3(0.74, 0.90, 1.12), wGreen * 0.78);
    modRgb = lerp(modRgb, lerp(float3(0.70, 0.90, 1.18), float3(1.04, 1.06, 1.10), litNorm), wCyan * 0.74);
    modRgb = lerp(modRgb, lerp(float3(0.68, 0.82, 1.28), float3(1.02, 1.04, 1.08), litNorm), wBlue * 0.74);
    modRgb = lerp(modRgb, lerp(float3(0.86, 0.72, 1.16), float3(1.08, 0.96, 1.16), litNorm), wPurple * 0.70);
    modRgb = lerp(modRgb, lerp(float3(0.64, 0.70, 0.90), 1.0.xxx, litNorm), darkBand * 0.68);

    float3 stnCurve = lerp(float3(0.74, 0.86, 1.18), float3(1.04, 1.06, 1.08), smoothstep(0.36, 1.02, litLuma));
    modRgb = lerp(modRgb, lerp(1.0.xxx, stnCurve, saturate(coolLit * 0.72 + upFace * 0.40)), stoneBand * 0.70);

    modRgb = lerp(modRgb, lerp(float3(0.90, 0.94, 1.06), float3(1.04, 1.00, 0.94), warmLit * 0.55), whiteBand * 0.58);

    texRgb = clamp(texRgb * modRgb, 0.0.xxx, kMioPanMax8Bit.xxx);

    float underMask = saturate(N.y * 0.5 + 0.5);
    float creviceDark = lerp(1.0, lerp(1.0, 0.55, underMask), smoothstep(0.24, 0.02, litLuma));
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
    bounce *= pow(max(gMioPanRtAo, 1e-5), 2.2);
#endif
    float3 flash = gMioPanFlashLinear;
    if (any(bounce > 0.0) || any(flash > 0.0))
    {
        float3 linearLit = MioPanFlashAdd(pow(max(lit, 1e-5.xxx), 2.2) + bounce,
                                          flash);
        float3 flashCeil = any(flash > 0.001)
            ? 4.2.xxx
            : max(uVu1.ambient.www * kMioPanGsModulateUnity, 3.0.xxx);
        lit = min(pow(max(linearLit, 1e-5.xxx), 1.0 / 2.2), flashCeil);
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
        return float4(saturate(pow(max(bounce, 1e-5.xxx), 1.0 / 2.2) * 0.5), 1.0);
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

    MioPanApplyFullWheel360(texel.rgb, lit, N);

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
