#pragma once

#include <cstdint>

// Packs tightly stored 8-bit RGB pixels into 0xAABBGGRR with opaque alpha.
void PackRgb8Mip(const uint8_t* rgb, uint32_t pixelCount, uint32_t* dstPixels);

// Box-filters one mip level into the next on the CPU. Pixels are packed
// 0xAABBGGRR. Each destination pixel averages the source pixels it covers.
// For sRGB textures the colour channels are averaged in linear space and
// converted back, alpha is always averaged as stored.
void DownsampleMip(
	const uint32_t* srcPixels,
	uint32_t srcWidth,
	uint32_t srcHeight,
	uint32_t* dstPixels,
	uint32_t dstWidth,
	uint32_t dstHeight,
	bool isSrgb);
