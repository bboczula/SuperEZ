#pragma once

#include "../RenderPass.h"

// Type: Compute
// Screen space ambient occlusion: turns the prepass depth and normals into one visibility value
// per pixel (RT_SsaoRaw, 1 = open, 0 = enclosed). Still dithered: SsaoBlurPass cleans it up.

class SsaoPass : public RenderPass
{
public:
	SsaoPass();
	~SsaoPass();

	void ConfigurePipelineState() override;
	void PostAssetLoad() override;
	void Initialize() override;
	void Update() override;
	void Execute() override;
	void PostSubmit() override;
	void Allocate(DeviceContext* deviceContext) override;
	void RegisterSettings(RenderPassSettings& settings) override;
private:
	HTexture outputTexture;
	int sampleCountIndex = 1;
	char radiusInfo[64] = {};
};
