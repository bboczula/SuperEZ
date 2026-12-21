// Screen space ambient occlusion (compute).
// R1: an empty kernel so the compute PSO can be created. One thread per pixel, 8x8 groups.

[numthreads(8, 8, 1)]
void CSMain(uint3 dtid : SV_DispatchThreadID)
{
}
