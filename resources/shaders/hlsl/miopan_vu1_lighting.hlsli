#ifndef MIOPAN_VU1_LIGHTING_HLSLI
#define MIOPAN_VU1_LIGHTING_HLSLI

#define MIOPAN_VU1_MAX_LANES 16
#define MIOPAN_VU1_TERM_DIRECTIONAL 1
#define MIOPAN_VU1_TERM_SPOT        2
#define MIOPAN_VU1_TERM_POINT       4

/* Exact 8-bit UNORM ceiling: 254.0 / 255.0 (1 step below hard #FFFFFF clip) */
static const float kMioPanMax8Bit = 0.9960784;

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

/* Sculpted Remake terminator curve (peak = 0.9960784 exact 254/255):
 *   ndl = +1.00       -> 0.9960784 (lit peak 1 step under hard white clip)
 *   ndl = +0.50..0.70 -> 0.92..0.95 (bright sculpted lit half along body/face)
 *   ndl = +0.10..0.25 -> 0.63..0.73 (soft fading side transition)
 *   ndl =  0.00       -> 0.38       (clean terminator)
 *   ndl <= -0.18      -> 0.00       (shadow side drops cleanly dark) */
float MioPanRemakeLightCurve(float ndl)
{
    float sideHalf   = smoothstep(-0.18, 0.14, ndl);
    float litPlateau = smoothstep( 0.10, 0.48, ndl);
    float peakTop    = smoothstep( 0.52, 0.98, ndl);
    return 0.6400000 * sideHalf + 0.2800000 * litPlateau + 0.0760784 * peakTop;
}

/* Pronounced per-light spectrum curve:
 * Warm lamps/lanterns/bonfires -> white-gold -> vivid amber-orange -> deep ember;
 * Cool/moon lights -> crisp white -> icy silver -> vivid cobalt-sky blue;
 * Neutral PS2 bulbs -> subtle warm tungsten body so indoor lamps feel alive. */
float3 MioPanVu1LightSpectrumCurve(float3 baseCol, float intensity)
{
    float peak = max(baseCol.r, max(baseCol.g, baseCol.b));
    if (peak <= 0.001) { return baseCol; }
    float warmMask = saturate((baseCol.r - baseCol.b * 0.99) / max(peak, 1.0) * 3.8);
    float coolMask = saturate((baseCol.b - baseCol.r * 1.01) / max(peak, 1.0) * 3.6);

    float3 fireCore  = float3(1.25, 1.06, 0.70);
    float3 fireMid   = float3(1.45, 0.72, 0.22);
    float3 fireEmber = float3(1.20, 0.36, 0.10);
    float3 fireTint  = lerp(fireEmber, lerp(fireMid, fireCore, smoothstep(0.42, 0.92, intensity)),
                            smoothstep(0.05, 0.48, intensity));

    float3 moonCore  = float3(1.10, 1.12, 1.16);
    float3 moonMid   = float3(0.76, 0.94, 1.32);
    float3 moonDeep  = float3(0.44, 0.66, 1.14);
    float3 moonTint  = lerp(moonDeep, lerp(moonMid, moonCore, smoothstep(0.44, 0.92, intensity)),
                            smoothstep(0.05, 0.50, intensity));

    float3 neutralBulb = lerp(float3(1.14, 0.98, 0.84), float3(1.12, 1.10, 1.06),
                              smoothstep(0.35, 0.85, intensity));
    float3 curve = lerp(neutralBulb, fireTint, warmMask * 0.90);
    curve = lerp(curve, moonTint, coolMask * 0.82);
    return baseCol * curve;
}

float3 MioPanVu1Directional(MioPanVu1LightImage img, float3 N)
{
    float3 nd, ns;
    [unroll] for (int d = 0; d < 3; d++)
    {
        float len2 = dot(img.dirLightDif[d].xyz, img.dirLightDif[d].xyz);
        nd[d] = (len2 > 1e-6) ? MioPanRemakeLightCurve(dot(img.dirLightDif[d].xyz * rsqrt(len2), N)) : 0.0;
        float slen2 = dot(img.dirLightSpc[d].xyz, img.dirLightSpc[d].xyz);
        ns[d] = (slen2 > 1e-6) ? max(dot(img.dirLightSpc[d].xyz * rsqrt(slen2), N), 0.0) : 0.0;
    }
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
    result += (MioPanVu1LightSpectrumCurve(img.dirColDif[0].rgb, nd.x) * nd.x +
               MioPanVu1LightSpectrumCurve(img.dirColDif[1].rgb, nd.y) * nd.y +
               MioPanVu1LightSpectrumCurve(img.dirColDif[2].rgb, nd.z) * nd.z) * 1.48;
    result += (img.dirColSpc[0].rgb * ns.x +
               img.dirColSpc[1].rgb * ns.y +
               img.dirColSpc[2].rgb * ns.z) * 2.05;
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
static const float kMioPanFlashLens2 = 75.0;
static const float kMioPanFlashGloss = 20.0;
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
    float hot = 1.0 - smoothstep(0.2, 0.80, u);
    float ring = 1.0 - smoothstep(0.85, 1.32, u);
    float spill = uFlashBeam.w * 1.95 * exp(-t * t * (0.5 / (1.75 * 1.75)));
    return (0.78 * hot + 0.36 * ring + spill) * saturate(cosT * 10.0);
}

float3 MioPanVu1FlashBeam(MioPanVu1LightImage img, int i, float3 P, float3 N)
{
    float3 L = img.spotPos[i].xyz - P;
    float d2 = dot(L, L);
    if (!(d2 > 0.0)) { return 0.0.xxx; }
    float3 Ln = L * rsqrt(d2);
    float ndlShape = MioPanRemakeLightCurve(dot(N, Ln));
    if (ndlShape <= 0.0) { return 0.0.xxx; }
    float profile = MioPanVu1FlashProfile(-dot(img.spotDir[i].xyz, Ln),
                                          img.spotParams[i].y);
    if (profile <= 0.0) { return 0.0.xxx; }
    float white = img.spotParams[i].w;
    float ref = kMioPanFlashRef * white;
    float E = uFlashBeam.y * 2.65 * profile * ndlShape * (ref * ref) / (d2 + kMioPanFlashLens2);
    float scale = img.spotParams[i].x / (255.0 * white);
    float3 beamTint = lerp(float3(1.00, 0.86, 0.68), float3(1.08, 1.03, 0.96), saturate(profile * 1.1));
    float3 result = pow(max(img.spotColDif[i].rgb * scale, 0.0.xxx), 2.2) * beamTint * 1.80;
    if (uFlashEye.w > 0.5)
    {
        float3 V = MioPanVu1SafeNormalize(uFlashEye.xyz - P);
        float3 H = MioPanVu1SafeNormalize(Ln + V);
        result += pow(max(img.spotColSpc[i].rgb * scale, 0.0.xxx), 2.2) *
                  float3(1.06, 1.02, 0.96) *
                  pow(saturate(dot(N, H)), kMioPanFlashGloss) * 2.15;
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
    float ndl = MioPanRemakeLightCurve(dot(N, Lmoon));
    float ndv = saturate(dot(N, V));
    float f1 = max(1.0 - ndv, 0.0);
    float fresnel = f1 * f1 * f1;

    float upMask = saturate((-N.y) * 0.72 + 0.28);
    float rim = fresnel * (0.36 + 0.64 * max(ndl, upMask));

    float3 H = MioPanVu1SafeNormalize(Lmoon + V);
    float s = saturate(dot(N, H));
    s = s * s; s = s * s; s = s * s; s = s * s;
    float spec = s * s * (0.48 + 0.52 * upMask);

    float pathLift = upMask * (0.36 + 0.64 * ndl);

    float3 moonWhitePeak = kMioPanMax8Bit.xxx;
    float3 moonMidSilver = float3(0.76, 0.90, 0.9960784);
    float3 moonBlueFill  = float3(0.38, 0.60, 0.9960784);

    float3 rimCol = lerp(moonMidSilver, moonWhitePeak, saturate(rim * 0.85 + spec));
    return rimCol * (rim * 120.0 + spec * 114.0) + moonBlueFill * (pathLift * 56.0);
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
        float invLen = rsqrt(len2);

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

        float ndlShape = MioPanRemakeLightCurve(dot(N, L * invLen));
        float att = min(img.spotParams[i].x * invLen * 2.35, 1.0);
        float c = ndlShape * att;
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

        result += difCol * (c * cone) * 2.15;
        float e = c * c; e = e * e; e = e * e;
        result += (spcCol * cone) * e * 2.70;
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

        float invLenDot = rsqrt(max(dot(Ldot, Ldot), 1e-6));
        float ndlShape = MioPanRemakeLightCurve(dot(N, Ldot * invLenDot));
        float att = min(img.pointParams[i].x * invLen2 * 2.65, 1.0);
        float c = ndlShape * att;
        float3 difCol = MioPanVu1LightSpectrumCurve(img.pointColDif[i].rgb, c);
        float3 spcCol = MioPanVu1LightSpectrumCurve(img.pointColSpc[i].rgb, c);

#ifdef MIOPAN_VU1_SHADOW_RAYS
        {
            float e4 = c * c; e4 = e4 * e4;
            float3 lane = difCol * c * 2.20 + spcCol * e4 * 2.80;
            result += lane * MioPanRtLaneVisibility(MIOPAN_RT_POINT, P, N, L,
                                                    MioPanRtMax3(lane), false,
                                                    img.pointParams[i].w > 0.5);
            continue;
        }
#endif

        result += difCol * c * 2.20;
        float e = c * c; e = e * e;
        result += spcCol * e * 2.80;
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

    return clamp(result, 0.0.xxx, max(img.ambient.www, 320.0.xxx));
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
