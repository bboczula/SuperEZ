#pragma once

#include "../RenderPass.h"

// Type: Compute
// Averages the 4x4 dither out of RT_SsaoRaw into RT_SsaoBlurred, without crossing object edges.

class SsaoBlurPass : public RenderPass
{
public:
	SsaoBlurPass();
	~SsaoBlurPass();

	void ConfigurePipelineState() override;
	void PostAssetLoad() override;
	void Initialize() override;
	void Update() override;
	void Execute() override;
	void PostSubmit() override;
	void Allocate(DeviceContext* deviceContext) override;
private:
	HTexture outputTexture;
};
