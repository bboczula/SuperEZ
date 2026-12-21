#pragma once

#include "../RenderPass.h"

// Type: Compute
// Screen space ambient occlusion. Reads the scene depth and view-space normals written by
// NormalsAndDepthPrePass and writes a single-channel AO term that ForwardPass multiplies into
// its ambient light.

class AmbientOcclusionPass : public RenderPass
{
public:
	AmbientOcclusionPass();
	~AmbientOcclusionPass();

	void PostAssetLoad() override;
	void ConfigurePipelineState() override;
	void Initialize() override;
	void Update() override;
	void Execute() override;
	void PostSubmit() override;
	void Allocate(DeviceContext* deviceContext) override;
private:
	HTexture normalsTexture; // RT_NormalsAndDepthPrePass: view-space normal * 0.5 + 0.5, alpha 0 = sky
	HTexture outputTexture; // R8_UNORM AO, 1 = unoccluded, written as a UAV, read as an SRV
};
