cbuffer GlbHeadPsUniforms : register(b0, space3)
{
    float4 uBaseColorFactor;  // rgba linear tint
    float4 uAlphaParams;      // x: 0 opaque, 1 mask, 2 blend; y: cutoff; z: sss wrap; w: unused
    float4 uMoonDir;          // xyz: normalized towards moon, w: intensity
    float4 uMoonColor;        // rgb: moonlight color, w: unused
    float4 uAmbientSky;       // rgb: #08111E linear, w: intensity (0.06 default)
    float4 uAmbientGround;    // rgb: #04060A linear, w: unused
    float4 uFlashPos;         // xyz: flashlight world pos, w: intensity
    float4 uFlashDir;         // xyz: normalized beam dir, w: cos(outer half-angle)
    float4 uFlashColor;       // rgb: #FFE0B2 linear, w: cos(inner half-angle)
    float4 uFogColor;         // rgb: nocturnal mist color, w: density (0 = disabled)
};

Texture2D uBaseColorTex : register(t0, space2);
SamplerState uBaseColorSampler : register(s0, space2);

struct PSInput
{
    float4 position  : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float3 worldNorm : TEXCOORD1;
    float2 uv        : TEXCOORD2;
    float4 fogW      : TEXCOORD3;
};

float3 SafeNormalize(float3 v)
{
    float len2 = dot(v, v);
    return len2 > 1e-8 ? v * rsqrt(len2) : float3(0.0, 1.0, 0.0);
}

float WrapDiffuse(float ndl, float wrap)
{
    return saturate((ndl + wrap) / (1.0 + wrap));
}
float4 main(PSInput input) : SV_Target0
{
    float4 texel = uBaseColorTex.Sample(uBaseColorSampler, input.uv);
    float4 albedo = texel * uBaseColorFactor;

    int alphaMode = (int)(uAlphaParams.x + 0.5);
    float alphaCutoff = uAlphaParams.y;
    if (alphaMode == 1 && albedo.a < alphaCutoff)
    {
        discard;
    }
    if (alphaMode == 2 && albedo.a <= (1.0 / 255.0))
    {
        discard;
    }
    float outAlpha = (alphaMode == 0) ? 1.0 : saturate(albedo.a);

    float3 N = SafeNormalize(input.worldNorm);
    float wrap = max(uAlphaParams.z, 0.0);

    // Nocturnal hemisphere ambient (#08111E sky / #04060A ground)
    float hemi = N.y * 0.5 + 0.5;
    float3 ambient = lerp(uAmbientGround.rgb, uAmbientSky.rgb, hemi) * uAmbientSky.w;

    // Directional moonlight with soft wrap subsurface scattering
    float3 moonDir = SafeNormalize(uMoonDir.xyz);
    float moonNdl = WrapDiffuse(dot(N, moonDir), wrap);
    float3 lighting = ambient + uMoonColor.rgb * (moonNdl * uMoonDir.w);

    // Two-tier flashlight cone with inverse-square falloff
    if (uFlashPos.w > 0.001)
    {
        float3 toLight = uFlashPos.xyz - input.worldPos;
        float dist2 = max(dot(toLight, toLight), 1.0);
        float3 L = toLight * rsqrt(dist2);
        float cosTheta = dot(-L, SafeNormalize(uFlashDir.xyz));
        float cone = smoothstep(uFlashDir.w, uFlashColor.w, cosTheta);
        float spotNdl = WrapDiffuse(dot(N, L), wrap);
        float atten = uFlashPos.w / (1.0 + dist2 * 0.000015);
        lighting += uFlashColor.rgb * (spotNdl * cone * atten);
    }

    float3 color = albedo.rgb * lighting;

    // Exponential depth fog matching the nocturnal mist floor
    if (uFogColor.w > 0.0)
    {
        float dist = max(input.fogW.x * 0.001, 0.0);
        float fogFactor = saturate(exp(-dist * uFogColor.w));
        color = lerp(uFogColor.rgb, color, fogFactor);
    }

    return float4(saturate(color), outAlpha);
}
