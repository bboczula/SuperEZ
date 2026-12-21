// Screen space ambient occlusion (compute).
// One thread per pixel, 8x8 groups. Root signature (AmbientOcclusionPass.cpp):
// [0] b0 projection, [1] b1 inverse projection, [2] b2 params, [3] u0 AO, [4] t0 depth, [5] t1 normals

cbuffer ProjectionData : register(b0)
{
    row_major float4x4 projection;
};

cbuffer InverseProjectionData : register(b1)
{
    row_major float4x4 inverseProjection;
};

cbuffer Params : register(b2)
{
    float2 screenSize;
    float radius;
    float bias;
    float intensity;
    float3 paramsPadding;
};

RWTexture2D<float> OutAO : register(u0);      // R8_UNORM, 1 = unoccluded
Texture2D<float> SceneDepth : register(t0);   // R32_FLOAT view of the depth buffer, 0..1
Texture2D<float4> Normals : register(t1);     // view-space normal * 0.5 + 0.5, alpha 0 = sky

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID)
{
    // The dispatch is rounded up to whole 8x8 groups, so some threads fall outside the image
    if (dtid.x >= (uint)screenSize.x || dtid.y >= (uint)screenSize.y)
    {
        return;
    }

    OutAO[dtid.xy] = 1.0f; // unoccluded everywhere until the real AO (R6-R8)
}
