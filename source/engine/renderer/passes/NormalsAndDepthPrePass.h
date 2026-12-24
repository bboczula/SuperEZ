#pragma once

#include "../RenderPass.h"

// Type: Graphics
// A normals and depth pre-pass. Can be considered as a mini G-Buffer, required for the Ambient
// Occlusion Render Pass.

class NormalsAndDepthPrePass : public RenderPass
{
public:
	NormalsAndDepthPrePass();
	~NormalsAndDepthPrePass();

	void PostAssetLoad() override;
	void ConfigurePipelineState() override;
	void Initialize() override;
	void Update() override;
	void Execute() override;
	void PostSubmit() override;
	void Allocate(DeviceContext* deviceContext) override;
	void RegisterSettings(RenderPassSettings& settings) override;
private:
	bool enabled = true; // "Use depth prepass" (R12): off = ForwardPass writes its own depth again
};
