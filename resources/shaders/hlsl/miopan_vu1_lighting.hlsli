#ifndef MIOPAN_VU1_LIGHTING_HLSLI
#define MIOPAN_VU1_LIGHTING_HLSLI

#define MIOPAN_VU1_MAX_LANES 16
#define MIOPAN_VU1_TERM_DIRECTIONAL 1
#define MIOPAN_VU1_TERM_SPOT        2
#define MIOPAN_VU1_TERM_POINT       4

#ifdef MIOPAN_VU1_SHADOW_RAYS
#include "miopan_rt.hlsli"
static float3 gMioPanRtPosition = float3(0.0, 0.0, 0.0);
#endif

struct MioPanVu1LightImage
{
    int4 config;
    int4 counts;
    float4 ambient;
    float4 dirLightDif[3];
    float4 dirLightSpc[3];
    float4 dirColDif[3];
    float4 dirColSpc[3];
    float4 spotPos[MIOPAN_VU1_MAX_LANES];
    float4 spotDir[MIOPAN_VU1_MAX_LANES];
    float4 spotColDif[MIOPAN_VU1_MAX_LANES];
    float4 spotColSpc[MIOPAN_VU1_MAX_LANES];
    float4 spotParams[MIOPAN_VU1_MAX_LANES];
    float4 pointPos[MIOPAN_VU1_MAX_LANES];
    float4 pointColDif[MIOPAN_VU1_MAX_LANES];
    float4 pointColSpc[MIOPAN_VU1_MAX_LANES];
    float4 pointParams[MIOPAN_VU1_MAX_LANES];
};

float3 MioPanVu1SafeNormalize(float3 value)
{
    float length2 = dot(value, value);
    return length2 > 0.0 ? value * rsqrt(length2) : 0.0.xxx;
}

float MioPanVu1Coefficient(float3 normal, float3 toLight, float invLen2, float bTimes)
{
    return min(max(dot(normal, toLight), 0.0) * bTimes * invLen2, 1.0);
}

/* Continuous light-spectrum curve for directional & point lights:
 * Warm lights (lantern, bonfire, candle) ramp white-gold -> vivid orange -> deep ember;
 * Cool/moon lights ramp pure silver-white -> sky/cobalt blue -> midnight indigo;
 * Spectral/ghost lights ramp pale cyan/lavender -> vivid cyan/violet. */
float3 MioPanVu1LightSpectrumCurve(float3 baseCol, float intensity)
{
    float peak = max(baseCol.r, max(baseCol.g, baseCol.b));
    if (peak <= 0.001) { return baseCol; }
    float warmMask = saturate((baseCol.r - baseCol.b * 1.06) / max(peak, 1.0) * 2.2);
    float coolMask = saturate((baseCol.b - baseCol.r * 1.04) / max(peak, 1.0) * 2.2);

    float3 fireCore  = float3(1.08, 0.96, 0.72);
    float3 fireMid   = float3(1.18, 0.66, 0.28);
    float3 fireEmber = float3(0.98, 0.34, 0.14);
    float3 fireTint  = lerp(fireEmber, lerp(fireMid, fireCore, smoothstep(0.42, 0.95, intensity)),
                            smoothstep(0.06, 0.52, intensity));

    float3 moonCore  = float3(0.98, 0.99, 1.02);
    float3 moonMid   = float3(0.76, 0.88, 1.12);
    float3 moonDeep  = float3(0.48, 0.64, 0.96);
    float3 moonTint  = lerp(moonDeep, lerp(moonMid, moonCore, smoothstep(0.48, 0.95, intensity)),
                            smoothstep(0.08, 0.55, intensity));

    float3 curve = lerp(1.0.xxx, fireTint, warmMask * 0.78);
    curve = lerp(curve, moonTint, coolMask * 0.65);
    return baseCol * curve;
}

float3 MioPanVu1Directional(MioPanVu1LightImage img, float3 N)
{
    float3 nd, ns;
    nd.x = dot(img.dirLightDif[0].xyz, N);
    nd.y = dot(img.dirLightDif[1].xyz, N);
    nd.z = dot(img.dirLightDif[2].xyz, N);
    ns.x = dot(img.dirLightSpc[0].xyz, N);
    ns.y = dot(img.dirLightSpc[1].xyz, N);
    ns.z = dot(img.dirLightSpc[2].xyz, N);
    nd = max(nd, 0.0.xxx);
    ns = max(ns, 0.0.xxx);
    ns = ns * ns;
    ns = ns * ns;
    ns = ns * ns;

#ifdef MIOPAN_VU1_SHADOW_RAYS
    [unroll] for (int k = 0; k < 3; k++)
    {
        float contribution = MioPanRtMax3(img.dirColDif[k].rgb * nd[k] +
                                          img.dirColSpc[k].rgb * ns[k]);
        float vis = MioPanRtLaneVisibility(MIOPAN_RT_DIRECTIONAL,
                                           gMioPanRtPosition, N,
                                           img.dirLightDif[k].xyz,
                                           contribution, true, false);
        nd[k] *= vis;
        ns[k] *= vis;
    }
#endif

    float3 result = img.ambient.xyz;
    result += MioPanVu1LightSpectrumCurve(img.dirColDif[0].rgb, nd.x) * nd.x +
              MioPanVu1LightSpectrumCurve(img.dirColDif[1].rgb, nd.y) * nd.y +
              MioPanVu1LightSpectrumCurve(img.dirColDif[2].rgb, nd.z) * nd.z;
    result += img.dirColSpc[0].rgb * ns.x +
              img.dirColSpc[1].rgb * ns.y +
              img.dirColSpc[2].rgb * ns.z;
    return result;
}

#ifdef MIOPAN_VU1_SOFT_FLASHLIGHT
float MioPanVu1SoftCone(float coneDot, float invLen2, float4 params, float cone)
{
    if (params.w < 0.5 || uFlashlight.w < 0.5 || coneDot <= 0.0)
    {
        return cone;
    }
    float cos2 = min(coneDot * coneDot * invLen2, 1.0);
    float x = sqrt(max(1.0 - cos2, 0.0) * params.z);
    float softness = saturate(uFlashlight.x);
    float bell = 1.0 - smoothstep(0.0, 1.0 + 0.5 * softness, x);
    float spill = uFlashlight.y *
                  (1.0 - smoothstep(0.0, max(uFlashlight.z, 1.0), x));
    return lerp(cone, bell, saturate(softness * 2.0)) + spill;
}

static const float kMioPanFlashRef = 0.85;
static const float kMioPanFlashLens2 = 100.0;
static const float kMioPanFlashGloss = 24.0;
static float3 gMioPanFlashLinear = float3(0.0, 0.0, 0.0);

bool MioPanVu1FlashPhysical(float4 params)
{
    return params.w > 0.5 && uFlashBeam.x > 0.5;
}

float MioPanVu1FlashProfile(float cosT, float cos2Half)
{
    float halfAngle = max(acos(sqrt(saturate(cos2Half))), 1e-3);
    float t = acos(clamp(cosT, -1.0, 1.0)) / halfAngle;
    float u = t / max(uFlashBeam.z, 0.05);
    float hot = 1.0 - smoothstep(0.2, 0.75, u);
    float ring = 1.0 - smoothstep(0.85, 1.25, u);
    float spill = uFlashBeam.w * 1.45 * exp(-t * t * (0.5 / (1.55 * 1.55)));
    return (0.70 * hot + 0.30 * ring + spill) * saturate(cosT * 10.0);
}

float3 MioPanVu1FlashBeam(MioPanVu1LightImage img, int i, float3 P, float3 N)
{
    float3 L = img.spotPos[i].xyz - P;
    float d2 = dot(L, L);
    if (!(d2 > 0.0)) { return 0.0.xxx; }
    float3 Ln = L * rsqrt(d2);
    float ndl = dot(N, Ln);
    if (ndl <= 0.0) { return 0.0.xxx; }
    float profile = MioPanVu1FlashProfile(-dot(img.spotDir[i].xyz, Ln),
                                          img.spotParams[i].y);
    if (profile <= 0.0) { return 0.0.xxx; }
    float white = img.spotParams[i].w;
    float ref = kMioPanFlashRef * white;
    float E = uFlashBeam.y * profile * ndl * (ref * ref) / (d2 + kMioPanFlashLens2);
    float scale = img.spotParams[i].x / (255.0 * white);
    float3 beamTint = lerp(float3(0.90, 0.85, 0.78), float3(1.02, 0.99, 0.96), saturate(profile * 1.1));
    float3 result = pow(max(img.spotColDif[i].rgb * scale, 0.0.xxx), 2.2) * beamTint * 1.28;
    if (uFlashEye.w > 0.5)
    {
        float3 V = MioPanVu1SafeNormalize(uFlashEye.xyz - P);
        float3 H = MioPanVu1SafeNormalize(Ln + V);
        result += pow(max(img.spotColSpc[i].rgb * scale, 0.0.xxx), 2.2) *
                  float3(1.02, 1.00, 0.97) *
                  pow(saturate(dot(N, H)), kMioPanFlashGloss);
    }
    return result * E;
}

float MioPanVu1FlashContribution(float3 linearLight)
{
    float peak = max(linearLight.x, max(linearLight.y, linearLight.z));
    return peak > 0.0 ? 128.0 * pow(peak, 1.0 / 2.2) : 0.0;
}

float3 MioPanVu1MoonlightRim(float3 P, float3 N)
{
    float3 V = MioPanVu1SafeNormalize(uFlashEye.xyz - P);
    float3 Lmoon = float3(0.382, -0.785, 0.487);
    float ndl = saturate(dot(N, Lmoon));
    float ndv = saturate(dot(N, V));
    float f1 = max(1.0 - ndv, 0.0);
    float fresnel = f1 * f1 * f1;

    float upMask = saturate((-N.y) * 0.72 + 0.28);
    float rim = fresnel * (0.34 + 0.66 * max(ndl, upMask));

    float3 H = MioPanVu1SafeNormalize(Lmoon + V);
    float s = saturate(dot(N, H));
    s = s * s; s = s * s; s = s * s; s = s * s;
    float spec = s * s * (0.48 + 0.52 * upMask);

    float wrap = smoothstep(0.04, 0.68, ndl);
    float pathLift = upMask * (0.32 + 0.68 * wrap);

    float3 moonWhitePeak = float3(0.98, 0.99, 1.00);
    float3 moonMidSilver = float3(0.76, 0.87, 1.00);
    float3 moonBlueFill  = float3(0.38, 0.55, 0.88);

    float3 rimCol = lerp(moonMidSilver, moonWhitePeak, saturate(rim * 0.88 + spec));
    return rimCol * (rim * 74.0 + spec * 70.0) + moonBlueFill * (pathLift * 28.0);
}
#endif

float3 MioPanVu1Spot(MioPanVu1LightImage img, float3 P, float3 N)
{
    float3 result = 0.0.xxx;
    int count = min(img.counts.x, MIOPAN_VU1_MAX_LANES);

    for (int i = 0; i < count; i++)
    {
        float3 L = img.spotPos[i].xyz - P;
        float len2 = dot(L, L);
        if (len2 <= 0.0) { continue; }
        float invLen2 = 1.0 / len2;

#ifdef MIOPAN_VU1_SOFT_FLASHLIGHT
        if (MioPanVu1FlashPhysical(img.spotParams[i]))
        {
            float3 beam = MioPanVu1FlashBeam(img, i, P, N);
#ifdef MIOPAN_VU1_SHADOW_RAYS
            beam *= MioPanRtLaneVisibility(MIOPAN_RT_SPOT, P, N, L,
                                           MioPanVu1FlashContribution(beam),
                                           false, true);
#endif
            gMioPanFlashLinear += beam;
            continue;
        }
#endif

        float coneDot = max(-dot(img.spotDir[i].xyz, L), 0.0);
        float cone = max(coneDot * coneDot * invLen2 - img.spotParams[i].y, 0.0) * img.spotParams[i].z;
#ifdef MIOPAN_VU1_SOFT_FLASHLIGHT
        cone = MioPanVu1SoftCone(coneDot, invLen2, img.spotParams[i], cone);
#endif

        float c = MioPanVu1Coefficient(N, L, invLen2, img.spotParams[i].x);
        float3 difCol = MioPanVu1LightSpectrumCurve(img.spotColDif[i].rgb, c * cone);
        float3 spcCol = MioPanVu1LightSpectrumCurve(img.spotColSpc[i].rgb, c * cone);
#ifdef MIOPAN_VU1_SHADOW_RAYS
        {
            float e8 = c * c; e8 = e8 * e8; e8 = e8 * e8;
            float contribution = MioPanRtMax3(difCol * (c * cone) +
                                              spcCol * (cone * e8));
            cone *= MioPanRtLaneVisibility(MIOPAN_RT_SPOT, P, N, L,
                                           contribution, false,
                                           img.spotParams[i].w > 0.5);
        }
#endif

        result += difCol * (c * cone);
        float e = c * c; e = e * e; e = e * e;
        result += (spcCol * cone) * e;
    }

    return result;
}

float3 MioPanVu1Point(MioPanVu1LightImage img, float3 P, float3 N)
{
    float3 result = 0.0.xxx;
    int count = min(img.counts.y, MIOPAN_VU1_MAX_LANES);

    for (int i = 0; i < count; i++)
    {
        float3 L = img.pointPos[i].xyz - P;
        float len2 = dot(L, L);
        if (len2 <= 0.0) { continue; }
        float invLen2 = 1.0 / len2;

        float3 Ldot = L;
        if ((i % 3) == 2) { Ldot.y = img.pointPos[i - 1].y - P.y; }

        float c = min(max(dot(N, Ldot), 0.0) * img.pointParams[i].x * invLen2, 1.0);
        float3 difCol = MioPanVu1LightSpectrumCurve(img.pointColDif[i].rgb, c);
        float3 spcCol = MioPanVu1LightSpectrumCurve(img.pointColSpc[i].rgb, c);

#ifdef MIOPAN_VU1_SHADOW_RAYS
        {
            float e4 = c * c; e4 = e4 * e4;
            float3 lane = difCol * c + spcCol * e4;
            result += lane * MioPanRtLaneVisibility(MIOPAN_RT_POINT, P, N, L,
                                                    MioPanRtMax3(lane), false,
                                                    img.pointParams[i].w > 0.5);
            continue;
        }
#endif

        result += difCol * c;
        float e = c * c; e = e * e;
        result += spcCol * e;
    }

    return result;
}

#ifdef MIOPAN_VU1_SHADOW_RAYS
float3 MioPanRtShadowBake(float3 seed)
{
    if (!gMioPanRtBakeOk || uRtMaskFlags.z == 0 || MioPanRtMax3(seed) <= 0.0 ||
        gMioPanRtBakeTotal < uRtParams.w)
    {
        return seed;
    }
    float total = gMioPanRtBakeTotal;
    float vis = saturate(gMioPanRtBakeVis);
    gMioPanRtTraced += 1.0;
    gMioPanRtShadowed += 1.0 - vis;
    gMioPanRtFromMask += 1.0;
    float3 removed = seed - total * (1.0 - vis);
    float3 scaled = seed * vis;
    return max(lerp(scaled, removed, step(total.xxx, seed)), 0.0.xxx);
}
#endif

float3 MioPanVu1Evaluate(MioPanVu1LightImage img, float3 P, float3 N,
                         float3 seed255, int terms)
{
    float3 result = seed255;

#ifdef MIOPAN_VU1_SHADOW_RAYS
    gMioPanRtPosition = P;
    result = MioPanRtShadowBake(result);
#endif

    if ((terms & MIOPAN_VU1_TERM_DIRECTIONAL) != 0)
    {
        result += MioPanVu1Directional(img, N);
    }
#ifdef MIOPAN_VU1_SHADOW_RAYS
    result *= gMioPanRtAo;
#endif
    if ((terms & MIOPAN_VU1_TERM_SPOT) != 0 && (img.config.x & 1) != 0)
    {
        result += MioPanVu1Spot(img, P, N);
    }
    if ((terms & MIOPAN_VU1_TERM_POINT) != 0 && (img.config.x & 2) != 0)
    {
        result += MioPanVu1Point(img, P, N);
    }

#ifdef MIOPAN_VU1_SOFT_FLASHLIGHT
    if (uFlashEye.w > 0.5 && (terms & MIOPAN_VU1_TERM_SPOT) != 0 && (img.config.y & 1) != 0)
    {
        result += MioPanVu1MoonlightRim(P, MioPanVu1SafeNormalize(N));
    }
#endif

    return clamp(result, 0.0.xxx, img.ambient.www);
}

static const float kMioPanGsModulateUnity = 1.0 / 128.0;

float3 MioPanVu1ToModulate(float3 gs255)
{
    return max(gs255, 0.0.xxx) * kMioPanGsModulateUnity;
}

float3 MioPanVu1FromModulate(float3 modulate)
{
    return modulate * 128.0;
}

#endif // MIOPAN_VU1_LIGHTING_HLSLI