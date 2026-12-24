// Shared vertex transform. Every pass that writes or tests the scene depth must use it,
// because ForwardPass tests with LESS_EQUAL against the depth the prepass wrote:
// the two must produce bit-identical clip positions.
// (Named .hlsl, not .hlsli, so the existing premake copy-to-bin step picks it up.)
#ifndef TRANSFORM_COMMON_HLSL
#define TRANSFORM_COMMON_HLSL

void TransformPosition(float3 objectPosition, float4x4 world, float4x4 viewProjection,
    out float4 worldPosition, out float4 clipPosition)
{
    // precise: the compiler may not reorder or fuse this math differently per shader
    precise float4 w = mul(float4(objectPosition, 1.0f), world);
    precise float4 c = mul(w, viewProjection);
    worldPosition = w;
    clipPosition = c;
}

#endif
