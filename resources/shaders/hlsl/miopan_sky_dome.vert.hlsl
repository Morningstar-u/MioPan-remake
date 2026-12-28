cbuffer SkyDomeVsUniforms : register(b0, space1)
{
    column_major float4x4 uInvViewProj;
    float4 uDepthParams; // x = 0.0 for reversed-Z far plane (MioPan default), 1.0 for forward-Z
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 worldRay : TEXCOORD0;
    float2 uv       : TEXCOORD1;
};

VSOutput main(uint id : SV_VertexID)
{
    VSOutput output;
    float2 uv = float2(float((id << 1) & 2u), float(id & 2u));
    float2 ndc = uv * float2(2.0, -2.0) + float2(-1.0, 1.0);
    float farZ = uDepthParams.x > 0.5 ? 1.0 : 0.0;

    float4 farClip = float4(ndc, farZ, 1.0);
    float4 farWorld = mul(uInvViewProj, farClip);
    float3 farPos = farWorld.xyz / max(abs(farWorld.w), 1e-6);

    float nearZ = uDepthParams.x > 0.5 ? 0.0 : 1.0;
    float4 nearClip = float4(ndc, nearZ, 1.0);
    float4 nearWorld = mul(uInvViewProj, nearClip);
    float3 nearPos = nearWorld.xyz / max(abs(nearWorld.w), 1e-6);

    output.position = float4(ndc, farZ, 1.0);
    output.worldRay = farPos - nearPos;
    output.uv = uv;
    return output;
}
