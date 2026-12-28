cbuffer GlbHeadVsUniforms : register(b0, space1)
{
    column_major float4x4 uModel;
    column_major float4x4 uViewProj;
    column_major float4x4 uNormalMatrix;
};

struct VSInput
{
    float3 aPos    : TEXCOORD0;
    float3 aNormal : TEXCOORD1;
    float2 aUV     : TEXCOORD2;
};

struct VSOutput
{
    float4 position  : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float3 worldNorm : TEXCOORD1;
    float2 uv        : TEXCOORD2;
    float4 fogW      : TEXCOORD3;
};

VSOutput main(VSInput input)
{
    VSOutput output;
    float4 worldPos = mul(uModel, float4(input.aPos, 1.0));
    float4 clipPos = mul(uViewProj, worldPos);
    float3 worldNorm = mul((float3x3)uNormalMatrix, input.aNormal);
    float normLen2 = dot(worldNorm, worldNorm);
    worldNorm = normLen2 > 1e-8 ? worldNorm * rsqrt(normLen2) : float3(0.0, 1.0, 0.0);

    output.position = clipPos;
    output.worldPos = worldPos.xyz;
    output.worldNorm = worldNorm;
    output.uv = input.aUV;
    output.fogW = clipPos.wwww;
    return output;
}
