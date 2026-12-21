#pragma once

#include "../RenderPass.h"
#include "../../externals/SimpleMath/SimpleMath.h"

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
	void RegisterSettings(RenderPassSettings& settings) override;
private:
	// Root parameter [2], b2 in the shader. Exactly 8 floats, the size the root signature declares.
	struct Params
	{
		float width = 0.0f;
		float height = 0.0f;
		float radius = 0.5f;     // sample hemisphere radius, in scene units
		float bias = 0.025f;     // how far in front a surface must be to count as an occluder
		float intensity = 1.0f;  // final AO = pow(ao, intensity)
		float padding[3] = {};
	};
	static_assert(sizeof(Params) == 8 * sizeof(float), "Params must match the 8 root constants");

	bool enabled = true; // "SSAO enabled"
	Params params;
	DirectX::SimpleMath::Matrix projection;
	DirectX::SimpleMath::Matrix inverseProjection;
	HTexture normalsTexture; // RT_NormalsAndDepthPrePass: view-space normal * 0.5 + 0.5, alpha 0 = sky
	HTexture outputTexture; // R8_UNORM AO, 1 = unoccluded, written as a UAV, read as an SRV
};
