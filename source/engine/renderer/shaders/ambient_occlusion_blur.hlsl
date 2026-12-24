// 4x4 box blur of the raw SSAO (compute).
// Root signature (AmbientOcclusionBlurPass.cpp): [0] b0 params, [1] u0 blurred AO, [2] t0 raw AO

cbuffer Params : register(b0)
{
    float2 screenSize;
    float2 paramsPadding;
};

RWTexture2D<float> OutAO : register(u0);   // RT_AmbientOcclusion
Texture2D<float> RawAO : register(t0);     // RT_AmbientOcclusionRaw

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID)
{
    if (dtid.x >= (uint)screenSize.x || dtid.y >= (uint)screenSize.y)
    {
        return;
    }

    // 4x4 window = offsets -2..+1, the classic SSAO blur size. The half-pixel shift of an even window is invisible.
    int2 maxPx = int2(screenSize) - 1;
    float sum = 0.0f;
    [unroll]
    for (int y = -2; y < 2; ++y)
    {
        [unroll]
        for (int x = -2; x < 2; ++x)
        {
            int2 px = clamp(int2(dtid.xy) + int2(x, y), int2(0, 0), maxPx); // clamp at the image edges
            sum += RawAO.Load(int3(px, 0));
        }
    }
    OutAO[dtid.xy] = sum / 16.0f;
}
