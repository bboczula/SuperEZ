#include "ssao_common.hlsl"

// Screen space ambient occlusion.
// For every pixel: throw SampleCount points into the hemisphere above the surface and count
// how many end up hidden behind something the depth buffer knows about.
// Output is plain visibility: 1 = open, 0 = fully enclosed.

cbuffer SsaoConstants : register(b0)
{
    row_major float4x4 Projection;        // view -> clip
    row_major float4x4 InverseProjection; // clip -> view
    float2 Size;                          // of every texture here, in texels
    float Radius;                         // how far occluders can be, in scene units
    float Bias;                           // how far above the surface an occluder must rise, in scene units
    uint SampleCount;
};

Texture2D<float> SceneDepth : register(t0);
Texture2D<float4> SceneNormals : register(t1); // view-space n * 0.5 + 0.5, alpha 0 = no geometry
RWTexture2D<float> OutVisibility : register(u0);

static const float TwoPi = 6.28318531f;
static const float GoldenAngle = 2.39996323f;

// Every texel of a 4x4 tile gets its own number, and neighbours get very different ones.
// ssao_blur.hlsl averages over exactly one tile, so each pixel ends up seeing all 16 patterns.
static const float TilePattern[16] =
{
     0.0f,  8.0f,  2.0f, 10.0f,
    12.0f,  4.0f, 14.0f,  6.0f,
     3.0f, 11.0f,  1.0f,  9.0f,
    15.0f,  7.0f, 13.0f,  5.0f
};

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
        OutVisibility[texel] = 1.0f; // Background: nothing to shade
        return;
    }

    // 1. The surface under this pixel
    float3 normal = normalize(packedNormal.xyz * 2.0f - 1.0f);
    float3 position = ViewPositionFromDepth(texel, SceneDepth.Load(int3(texel, 0)), Size, InverseProjection);

    // 2. A frame standing on that surface, so "up" in the sample pattern is the normal
    float3 helper = abs(normal.z) < 0.99f ? float3(0.0f, 0.0f, 1.0f) : float3(1.0f, 0.0f, 0.0f);
    float3 tangent = normalize(cross(helper, normal));
    float3 bitangent = cross(normal, tangent);

    float tile = TilePattern[(texel.y & 3) * 4 + (texel.x & 3)] / 16.0f;

    float occluded = 0.0f;
    float tested = 0.0f;
    for (uint i = 0; i < SampleCount; ++i)
    {
        // 3. Direction: even points on a disk, lifted onto the hemisphere. That lands more samples
        //    near the normal, in proportion to cos(angle), which is how much ambient light counts
        //    from there. So every sample is worth the same and the result is a plain average.
        float disk = (float(i) + 0.5f) / float(SampleCount);
        float angle = float(i) * GoldenAngle + tile * TwoPi;
        float2 onDisk = sqrt(disk) * float2(cos(angle), sin(angle));
        float3 direction = tangent * onDisk.x + bitangent * onDisk.y + normal * sqrt(1.0f - disk);

        // 4. Distance: squared, so samples crowd near the surface where contact shadows live
        float t = frac(float(i) * 0.61803399f + tile);
        float3 samplePosition = position + direction * Radius * lerp(0.05f, 1.0f, t * t);

        // 5. Which texel would this point be drawn to?
        float4 clip = mul(float4(samplePosition, 1.0f), Projection);
        if (clip.w <= 0.0f)
        {
            continue; // Behind the camera
        }
        float2 uv = clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
        if (any(uv < 0.0f) || any(uv >= 1.0f))
        {
            continue; // Off screen: we know nothing, so it counts neither way
        }
        tested += 1.0f;

        // 6. What did the camera really see there?
        int2 sceneTexel = int2(uv * Size);
        float sceneDepth = SceneDepth.Load(int3(sceneTexel, 0));
        if (sceneDepth >= 1.0f)
        {
            continue; // Background: open
        }
        float3 scenePosition = ViewPositionFromDepth(sceneTexel, sceneDepth, Size, InverseProjection);

        // 7. Hidden if the seen surface is in front of the sample...
        bool inFront = scenePosition.z > samplePosition.z;
        // ...and rises above our own tangent plane. A flat surface never does, at any viewing
        // angle, so it cannot occlude itself.
        bool abovePlane = dot(scenePosition - position, normal) > Bias;
        // Something far in front of us is a different object, not an occluder: full weight up to
        // one radius of depth difference, none from two.
        float inRange = saturate(2.0f - abs(scenePosition.z - position.z) / Radius);

        occluded += (inFront && abovePlane) ? inRange : 0.0f;
    }

    OutVisibility[texel] = tested > 0.0f ? 1.0f - occluded / tested : 1.0f;
}
