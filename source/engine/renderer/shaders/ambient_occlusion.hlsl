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

// R7: 16 sample offsets in the +Z hemisphere (z = along the normal), length <= 1.
// Generated once offline; the lengths grow as lerp(0.1, 1, t^2) with t = k / 16, so most
// samples sit close to the pixel, where nearby geometry matters most for contact shadows.
static const float3 sampleKernel[16] =
{
    float3(-0.0571,  0.0048,  0.0244),
    float3( 0.0569, -0.0334,  0.0115),
    float3(-0.0478,  0.0789,  0.0226),
    float3( 0.0344, -0.0316,  0.0678),
    float3(-0.0250, -0.0640,  0.1009),
    float3(-0.0526,  0.0773,  0.0918),
    float3( 0.0338,  0.0115,  0.1989),
    float3(-0.0633,  0.1987,  0.0587),
    float3( 0.0504,  0.2592,  0.1083),
    float3( 0.1310,  0.1109,  0.3166),
    float3(-0.0318, -0.2755,  0.0486),
    float3( 0.2249, -0.3108,  0.1038),
    float3( 0.3461, -0.2107,  0.1975),
    float3(-0.4091, -0.3387,  0.1474),
    float3(-0.1947, -0.3141,  0.6803),
    float3( 0.4068,  0.0331,  0.6595)
};

// R6: view-space position of the surface at pixel px, rebuilt from the depth buffer.
// Uses the inverse projection instead of a hand-written perspective formula, so it also
// works for the orthographic camera (numpad 5). Load, not Sample: exact texels, no sampler.
float3 ViewPositionAt(int2 px)
{
    float d = SceneDepth.Load(int3(px, 0));             // 0..1, 0 = near plane
    float2 uv = (float2(px) + 0.5f) / screenSize;       // pixel centre, 0..1, y down
    float4 ndc = float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, d, 1.0f);
    float4 v = mul(ndc, inverseProjection);             // row_major + mul(v, M), as everywhere
    return v.xyz / v.w;                                 // RH view space: visible points have z < 0
}

// R7: interleaved gradient noise (Jimenez 2014). A cheap per-pixel random number that
// repeats in a small pattern, which the 4x4 blur (R9) then averages away.
float InterleavedGradientNoise(float2 px)
{
    return frac(52.9829189f * frac(dot(px, float2(0.06711056f, 0.00583715f))));
}

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID)
{
    // R5: the dispatch is rounded up to whole 8x8 groups, so some threads fall outside the image
    if (dtid.x >= (uint)screenSize.x || dtid.y >= (uint)screenSize.y)
    {
        return;
    }

    int2 px = int2(dtid.xy);
    float4 encodedNormal = Normals.Load(int3(px, 0));

    // R8: nothing was drawn here (prepass cleared alpha to 0), so there is nothing to occlude
    if (encodedNormal.a == 0.0f)
    {
        OutAO[px] = 1.0f;
        return;
    }

    float3 P = ViewPositionAt(px);
    float3 N = normalize(encodedNormal.xyz * 2.0f - 1.0f);
    // Double-sided geometry (foliage) can show its back face: point the hemisphere at the camera
    if (dot(N, -P) < 0.0f)
    {
        N = -N;
    }

    // R7: build a tangent frame around N, rotated by a random angle per pixel, so neighbouring
    // pixels use differently oriented kernels (noise instead of banding).
    float angle = 6.2831853f * InterleavedGradientNoise(float2(px));
    float3 randomVector = float3(cos(angle), sin(angle), 0.0f);
    // If N is almost (0, 0, +-1) the random vector lies in the XY plane, so it is never parallel to N
    float3 T = normalize(randomVector - N * dot(randomVector, N)); // Gram-Schmidt
    float3 B = cross(N, T);
    float3x3 TBN = float3x3(T, B, N);                    // rows: kernel.x -> T, .y -> B, .z -> N

    // R8: the occlusion test
    float occlusion = 0.0f;
    [unroll]
    for (int k = 0; k < 16; ++k)
    {
        float3 S = P + mul(sampleKernel[k], TBN) * radius;     // sample point in view space

        float4 clip = mul(float4(S, 1.0f), projection);
        if (clip.w <= 0.0f)
        {
            continue;                                    // behind the camera
        }
        float2 suv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
        if (any(suv < 0.0f) || any(suv > 1.0f))
        {
            continue;                                    // off screen: no information, count as open
        }
        int2 spx = min(int2(suv * screenSize), int2(screenSize) - 1);
        float sceneZ = ViewPositionAt(spx).z;            // the surface actually visible there

        // RH view space: bigger z = closer to the camera. The sample is occluded when the visible
        // surface is in front of it by more than bias. (If AO comes out inverted, it's this line.)
        float occluded = sceneZ >= S.z + bias ? 1.0f : 0.0f;
        // Range check: a surface far in front (e.g. a pillar between the camera and the wall)
        // should not darken the wall. Fades out once the depth gap exceeds the radius.
        float range = smoothstep(0.0f, 1.0f, radius / max(abs(P.z - sceneZ), 1e-4f));
        occlusion += occluded * range;
    }

    float ao = 1.0f - occlusion / 16.0f;
    OutAO[px] = pow(saturate(ao), intensity);
}
