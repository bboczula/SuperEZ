// Shared by ssao.hlsl and ssao_blur.hlsl.
// (Named .hlsl, not .hlsli, so the existing premake copy-to-bin step picks it up.)
#ifndef SSAO_COMMON_HLSL
#define SSAO_COMMON_HLSL

// Turns a texel and the depth stored in it back into the view-space point that was drawn there.
// View space is right-handed: the camera sits at the origin and looks down -Z,
// so of two points the one with the larger Z is closer to the camera.
float3 ViewPositionFromDepth(int2 texel, float depth, float2 size, float4x4 inverseProjection)
{
    float2 uv = (float2(texel) + 0.5f) / size;
    float4 ndc = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f);
    float4 view = mul(ndc, inverseProjection);
    return view.xyz / view.w;
}

#endif
