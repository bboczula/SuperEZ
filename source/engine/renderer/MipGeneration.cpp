#include "MipGeneration.h"

#include <cmath>

// Mip generation runs for every texture at load time. The Editor build is
// unoptimized, so turn optimizations on for this file there.
#if defined(IS_EDITOR)
#pragma runtime_checks("", off)
#pragma optimize("gt", on)
#endif

namespace
{
	// sRGB conversions as lookup tables. The previous code called pow() for
	// every sample, which dominated texture load time.
	struct SrgbTables
	{
		// Linear value of each sRGB byte.
		float toLinear[256];
		// thresholds[k] is the smallest linear value that rounds to sRGB byte
		// k + 1, so the byte for a linear value is the number of thresholds at
		// or below it.
		float thresholds[255];

		SrgbTables()
		{
			for (int k = 0; k < 256; ++k)
				toLinear[k] = SrgbToLinear(static_cast<float>(k) / 255.0f);
			// Bisect the exact conversion, so the table gives the same byte
			// as round(255 * srgb(linear)) for every float, boundaries included.
			for (int k = 0; k < 255; ++k)
			{
				float low = 0.0f;
				float high = 1.0f;
				while (std::nextafter(low, 2.0f) < high)
				{
					const float middle = low + (high - low) * 0.5f;
					if (ExactLinearToSrgbByte(middle) > static_cast<uint32_t>(k))
						high = middle;
					else
						low = middle;
				}
				thresholds[k] = high;
			}
		}

		static float SrgbToLinear(float srgb)
		{
			return srgb <= 0.04045f
				? srgb / 12.92f
				: std::pow((srgb + 0.055f) / 1.055f, 2.4f);
		}

		static uint32_t ExactLinearToSrgbByte(float linear)
		{
			linear = linear < 0.0f ? 0.0f : (linear > 1.0f ? 1.0f : linear);
			const float srgb = linear <= 0.0031308f
				? linear * 12.92f
				: 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
			return static_cast<uint32_t>(std::round(srgb * 255.0f));
		}
	};

	const SrgbTables& Tables()
	{
		static const SrgbTables tables;
		return tables;
	}

	uint32_t LinearToSrgbByte(const SrgbTables& tables, float linear)
	{
		// Binary search over the 255 rounding thresholds: same result as
		// round(255 * srgb(linear)), without pow().
		uint32_t low = 0;
		uint32_t count = 255;
		while (count > 0)
		{
			const uint32_t half = count / 2;
			if (tables.thresholds[low + half] <= linear)
			{
				low += half + 1;
				count -= half + 1;
			}
			else
			{
				count = half;
			}
		}
		return low;
	}

	uint32_t RoundToByte(float value)
	{
		return static_cast<uint32_t>(value + 0.5f);
	}
}

void PackRgb8Mip(const uint8_t* rgb, uint32_t pixelCount, uint32_t* dstPixels)
{
	for (uint32_t i = 0; i < pixelCount; ++i, rgb += 3)
	{
		dstPixels[i] = 0xFF000000u
			| (static_cast<uint32_t>(rgb[2]) << 16)
			| (static_cast<uint32_t>(rgb[1]) << 8)
			| static_cast<uint32_t>(rgb[0]);
	}
}

void DownsampleMip(
	const uint32_t* srcPixels,
	uint32_t srcWidth,
	uint32_t srcHeight,
	uint32_t* dstPixels,
	uint32_t dstWidth,
	uint32_t dstHeight,
	bool isSrgb)
{
	const SrgbTables& tables = Tables();

	for (uint32_t y = 0; y < dstHeight; ++y)
	{
		const uint32_t srcY0 = static_cast<uint32_t>((static_cast<uint64_t>(y) * srcHeight) / dstHeight);
		const uint32_t srcY1 = static_cast<uint32_t>((static_cast<uint64_t>(y + 1) * srcHeight) / dstHeight);
		uint32_t* dstRow = dstPixels + static_cast<size_t>(y) * dstWidth;

		for (uint32_t x = 0; x < dstWidth; ++x)
		{
			const uint32_t srcX0 = static_cast<uint32_t>((static_cast<uint64_t>(x) * srcWidth) / dstWidth);
			const uint32_t srcX1 = static_cast<uint32_t>((static_cast<uint64_t>(x + 1) * srcWidth) / dstWidth);

			float r = 0.0f;
			float g = 0.0f;
			float b = 0.0f;
			uint32_t a = 0;
			uint32_t sampleCount = 0;

			for (uint32_t srcY = srcY0; srcY < srcY1; ++srcY)
			{
				const uint32_t* srcRow = srcPixels + static_cast<size_t>(srcY) * srcWidth;
				for (uint32_t srcX = srcX0; srcX < srcX1; ++srcX)
				{
					const uint32_t pixel = srcRow[srcX];
					const uint32_t sourceR = (pixel >> 0) & 0xFF;
					const uint32_t sourceG = (pixel >> 8) & 0xFF;
					const uint32_t sourceB = (pixel >> 16) & 0xFF;
					if (isSrgb)
					{
						r += tables.toLinear[sourceR];
						g += tables.toLinear[sourceG];
						b += tables.toLinear[sourceB];
					}
					else
					{
						r += static_cast<float>(sourceR);
						g += static_cast<float>(sourceG);
						b += static_cast<float>(sourceB);
					}
					a += (pixel >> 24) & 0xFF;
					++sampleCount;
				}
			}

			r /= sampleCount;
			g /= sampleCount;
			b /= sampleCount;
			a = (a + sampleCount / 2) / sampleCount;

			const uint32_t outputR = isSrgb ? LinearToSrgbByte(tables, r) : RoundToByte(r);
			const uint32_t outputG = isSrgb ? LinearToSrgbByte(tables, g) : RoundToByte(g);
			const uint32_t outputB = isSrgb ? LinearToSrgbByte(tables, b) : RoundToByte(b);

			dstRow[x] = (a << 24) | (outputB << 16) | (outputG << 8) | (outputR << 0);
		}
	}
}
