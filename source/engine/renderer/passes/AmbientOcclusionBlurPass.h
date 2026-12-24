#pragma once

#include "../RenderPass.h"

// Type: Compute
// Smooths the raw SSAO (RT_AmbientOcclusionRaw) with a 4x4 box blur into RT_AmbientOcclusion,
// which ForwardPass reads. The raw AO uses a per-pixel rotated kernel, so it is noisy in a
// small repeating pattern; averaging 4x4 neighbours removes most of that noise.

class AmbientOcclusionBlurPass : public RenderPass
{
public:
	AmbientOcclusionBlurPass();
	~AmbientOcclusionBlurPass();

	void PostAssetLoad() override;
	void ConfigurePipelineState() override;
	void Initialize() override;
	void Update() override;
	void Execute() override;
	void PostSubmit() override;
	void Allocate(DeviceContext* deviceContext) override;
private:
	struct Params
	{
		float width = 0.0f;
		float height = 0.0f;
		float padding[2] = {};
	};
	static_assert(sizeof(Params) == 4 * sizeof(float), "Params must match the 4 root constants");

	Params params;
	HTexture inputTexture;  // RT_AmbientOcclusionRaw, owned by AmbientOcclusionPass
	HTexture outputTexture; // RT_AmbientOcclusion, R8_UNORM, same size
};
