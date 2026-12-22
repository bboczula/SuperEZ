#include "ssao_common.hlsl"

// Removes the 4x4 dither of ssao.hlsl without smearing occlusion across object edges.

cbuffer SsaoBlurConstants : register(b0)
{
    row_major float4x4 InverseProjection; // clip -> view
    float2 Size;                          // of every texture here, in texels
    float PlaneTolerance;                 // scene units a neighbour may leave our plane before it stops counting
};

Texture2D<float> RawVisibility : register(t0);
Texture2D<float> SceneDepth : register(t1);
Texture2D<float4> SceneNormals : register(t2);
RWTexture2D<float> OutVisibility : register(u0);

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID)
{
    int2 texel = int2(dtid.xy);
    if (texel.x >= int(Size.x) || texel.y >= int(Size.y))
    {
        return;
    }

    float4 packedNormal = SceneNormals.Load(int3(texel, 0));
    if (packedNormal.a == 0.0f)
    {
        OutVisibility[texel] = 1.0f;
        return;
    }

    float3 normal = normalize(packedNormal.xyz * 2.0f - 1.0f);
    float3 position = ViewPositionFromDepth(texel, SceneDepth.Load(int3(texel, 0)), Size, InverseProjection);

    float sum = 0.0f;
    float weightSum = 0.0f;
    for (int y = -2; y <= 2; ++y)
    {
        for (int x = -2; x <= 2; ++x)
        {
            int2 neighbour = texel + int2(x, y);
            if (any(neighbour < 0) || neighbour.x >= int(Size.x) || neighbour.y >= int(Size.y))
            {
                continue;
            }

            float neighbourDepth = SceneDepth.Load(int3(neighbour, 0));
            if (neighbourDepth >= 1.0f)
            {
                continue; // Background
            }

            // Offsets -2 and +2 hold the same texel of the 4x4 pattern, so each counts half.
            // That keeps the filter centred and still weighs all 16 patterns equally.
            float weight = (abs(x) == 2 ? 0.5f : 1.0f) * (abs(y) == 2 ? 0.5f : 1.0f);

            // Same surface? Then the neighbour lies in the plane through us, however steep it is.
            float3 other = ViewPositionFromDepth(neighbour, neighbourDepth, Size, InverseProjection);
            weight *= saturate(1.0f - abs(dot(other - position, normal)) / PlaneTolerance);

            sum += RawVisibility.Load(int3(neighbour, 0)) * weight;
            weightSum += weight;
        }
    }

    OutVisibility[texel] = sum / weightSum; // Our own texel always has weight 1
}
