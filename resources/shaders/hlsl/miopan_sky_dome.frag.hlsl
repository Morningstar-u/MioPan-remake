cbuffer SkyDomePsUniforms : register(b0, space3)
{
    float4 uMoonDir;        // xyz: unit vector toward full moon, w: moon intensity
    float4 uMoonColor;      // rgb: linear moonlight tint, w: angular disc radius (rad)
    float4 uSkyZenith;      // rgb: deep nocturnal Rayleigh zenith color, w: time (sec)
    float4 uSkyHorizon;     // rgb: nocturnal mist horizon color, w: cloud coverage (0..1)
    float4 uFogParams;      // rgb: ground fog color, w: fogDensity (0.0095 default)
    float4 uFlags;          // x: y-down world flag (1.0 in PS2 space), y: star intensity, zw: unused
};

struct PSInput
{
    float4 position : SV_Position;
    float3 worldRay : TEXCOORD0;
    float2 uv       : TEXCOORD1;
};

float Hash31(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float ValueNoise3D(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);

    float n000 = Hash31(i + float3(0.0, 0.0, 0.0));
    float n100 = Hash31(i + float3(1.0, 0.0, 0.0));
    float n010 = Hash31(i + float3(0.0, 1.0, 0.0));
    float n110 = Hash31(i + float3(1.0, 1.0, 0.0));
    float n001 = Hash31(i + float3(0.0, 0.0, 1.0));
    float n101 = Hash31(i + float3(1.0, 0.0, 1.0));
    float n011 = Hash31(i + float3(0.0, 1.0, 1.0));
    float n111 = Hash31(i + float3(1.0, 1.0, 1.0));

    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);

    float nxy0 = lerp(nx00, nx10, f.y);
    float nxy1 = lerp(nx01, nx11, f.y);
    return lerp(nxy0, nxy1, f.z);
}
float Fbm3D(float3 p)
{
    float value = 0.0;
    float amp = 0.52;
    float3x3 rot = float3x3(
        0.80, -0.60, 0.00,
        0.60,  0.80, 0.00,
        0.00,  0.00, 1.00
    );
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        value += amp * ValueNoise3D(p);
        p = mul(rot, p * 2.07 + float3(13.1, 7.7, 5.3));
        amp *= 0.48;
    }
    return value;
}

float MiePhase(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4);
    return (1.0 - g2) / (4.0 * 3.14159265 * pow(denom, 1.5));
}

float RayleighPhase(float cosTheta)
{
    return 0.059683103 * (1.0 + cosTheta * cosTheta);
}

float StarField(float3 dir, float elev)
{
    float3 cell = floor(dir * 260.0);
    float h = Hash31(cell);
    float sparkle = smoothstep(0.9965, 0.9998, h);
    float twinkle = 0.72 + 0.28 * sin(uSkyZenith.w * 2.3 + h * 62.8318);
    return sparkle * twinkle * smoothstep(0.03, 0.25, elev);
}
float4 main(PSInput input) : SV_Target0
{
    float3 dir = normalize(input.worldRay);
    if (uFlags.x > 0.5)
    {
        dir.y = -dir.y;
    }

    float3 moonDir = normalize(uMoonDir.xyz);
    if (uFlags.x > 0.5)
    {
        moonDir.y = -moonDir.y;
    }

    float elev = clamp(dir.y, -1.0, 1.0);
    float horizonFactor = pow(1.0 - saturate(elev), 3.2);
    float cosTheta = dot(dir, moonDir);

    // Rayleigh atmospheric gradient + Mie moonlight scattering glow
    float3 baseSky = lerp(uSkyZenith.rgb, uSkyHorizon.rgb, horizonFactor);
    float rayleigh = RayleighPhase(cosTheta);
    float mie = MiePhase(cosTheta, 0.78);
    float3 sky = baseSky * (0.85 + 0.45 * rayleigh) +
                 uMoonColor.rgb * (mie * 0.26 * uMoonDir.w);

    // Crisp full moon disc + soft atmospheric corona
    float discRadius = max(uMoonColor.w, 0.018);
    float angle = acos(clamp(cosTheta, -1.0, 1.0));
    float moonDisc = 1.0 - smoothstep(discRadius * 0.88, discRadius * 1.04, angle);
    float craterDetail = 0.78 + 0.22 * Fbm3D(dir * 42.0 + float3(3.1, 1.7, 9.2));
    float corona = exp(-angle * 7.5) * 0.65 + exp(-angle * 22.0) * 1.35;

    sky += uMoonColor.rgb * (moonDisc * craterDetail * 3.8 + corona) *
           uMoonDir.w * smoothstep(-0.08, 0.06, elev);

    // Subtle cold stars above the mist deck
    float stars = StarField(dir, elev) * max(uFlags.y, 0.0);
    sky += float3(0.75, 0.84, 1.0) * stars;

    // Animated 3D FBM nocturnal clouds coupled to moonlight direction
    if (elev > 0.015)
    {
        float cloudPlane = 1.0 / max(elev + 0.14, 0.14);
        float3 cloudCoord = float3(dir.x * cloudPlane * 1.35 + uSkyZenith.w * 0.018,
                                   dir.z * cloudPlane * 1.35 + uSkyZenith.w * 0.011,
                                   uSkyZenith.w * 0.008);
        float coverage = clamp(uSkyHorizon.w, 0.05, 0.95);
        float rawCloud = Fbm3D(cloudCoord);
        float cloudMask = smoothstep(1.0 - coverage, 1.0 - coverage + 0.34, rawCloud);
        float silverLining = pow(saturate(cosTheta), 6.0) * 1.25 + 0.18;
        float3 cloudLit = lerp(uSkyZenith.rgb * 0.8,
                               uMoonColor.rgb * silverLining * uMoonDir.w,
                               0.55);
        float fade = smoothstep(0.015, 0.22, elev);
        sky = lerp(sky, cloudLit, cloudMask * fade * 0.72);
    }

    // Horizon blend into exponential ground mist
    float mist = exp(-max(elev, 0.0) * (1.0 / max(uFogParams.w * 8.0, 0.04)));
    sky = lerp(sky, uFogParams.rgb, saturate(mist * 0.65));

    return float4(max(sky, 0.0.xxx), 1.0);
}
