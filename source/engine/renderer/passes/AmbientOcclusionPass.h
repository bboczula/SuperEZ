#pragma once

#include "../RenderPass.h"

// Type: Compute
// Screen space ambient occlusion. Reads the scene depth and view-space normals written by
// NormalsAndDepthPrePass and writes a single-channel AO term that ForwardPass multiplies into
// its ambient light. R1: the pass is registered but does nothing yet.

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
};
