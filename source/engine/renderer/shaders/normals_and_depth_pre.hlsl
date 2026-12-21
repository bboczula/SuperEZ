#include "transform_common.hlsl"

cbuffer CameraData : register(b0)
{
    row_major float4x4 viewProjection;
};

cbuffer ObjectData : register(b1)
{
    row_major float4x4 world;
};

cbuffer ViewData : register(b2)
{
    row_major float4x4 view;
};

struct VSInput
{
    float4 position : POSITION;
    float4 normal : NORMAL;
};

struct PSInput
{
    float4 position : SV_POSITION;
    float3 viewNormal : TEXCOORD1;
};

PSInput VSMain(VSInput input)
{
    PSInput result;
    float4 worldPos;
    TransformPosition(input.position.xyz, world, viewProjection, worldPos, result.position);
    // Object -> world -> view. Rotation only (3x3), so translation doesn't touch the normal.
    float3 worldNormal = mul(input.normal.xyz, (float3x3)world);
    result.viewNormal = mul(worldNormal, (float3x3)view);
    return result;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    // Interpolation shortens normals, so renormalise per pixel.
    // Stored as n * 0.5 + 0.5 so it is viewable; alpha 1 marks "geometry here" (cleared to 0).
    float3 n = normalize(input.viewNormal);
    return float4(n * 0.5f + 0.5f, 1.0f);
}
