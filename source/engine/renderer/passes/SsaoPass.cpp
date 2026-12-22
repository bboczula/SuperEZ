#include "SsaoPass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"
#include "../../engine/camera/Camera.h"

#include <cstdio>

extern RenderContext renderContext;

namespace
{
	const char* const SampleCountItems[] = { "8", "16", "32", "64" };
	constexpr unsigned int SampleCounts[] = { 8, 16, 32, 64 };

	// Mirrors SsaoConstants in ssao.hlsl
	struct SsaoConstants
	{
		DirectX::SimpleMath::Matrix projection;
		DirectX::SimpleMath::Matrix inverseProjection;
		float width;
		float height;
		float radius;
		float bias;
		unsigned int sampleCount;
	};
	constexpr UINT SsaoConstantCount = sizeof(SsaoConstants) / 4;
}

SsaoPass::SsaoPass() : RenderPass(L"Ssao", L"ssao.hlsl", Type::Compute)
{
}

SsaoPass::~SsaoPass()
{
}

void SsaoPass::ConfigurePipelineState()
{
	RootSignatureBuilder builder;
	builder.AddConstants(SsaoConstantCount, 0, 0, D3D12_SHADER_VISIBILITY_ALL); // [0] b0
	builder.AddUAVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL); // [1] u0 visibility
	builder.AddSRVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL); // [2] t0 scene depth
	builder.AddSRVTable(1, 1, D3D12_SHADER_VISIBILITY_ALL); // [3] t1 view-space normals
	rootSignature = renderContext.CreateRootSignature(builder);

	outputTexture = renderContext.CreateSsaoTexture("RT_SsaoRaw");
}

void SsaoPass::PostAssetLoad()
{
}

void SsaoPass::Initialize()
{
}

void SsaoPass::Update()
{
	// Runs before any pass executes and after the prepass's own Update, so the blur and
	// Forward see this frame's values.
	SsaoSettings& ssao = renderContext.GetSsaoSettings();
	ssao.radius = renderContext.GetSceneBoundsRadius() * ssao.radiusPercent * 0.01f;
	// Without the prepass the depth and normals are stale; without a radius there is no scene
	ssao.active = ssao.enabled && renderContext.IsDepthPrepassEnabled() && ssao.radius > 0.0f;
	snprintf(radiusInfo, sizeof(radiusInfo), "%.4f scene units", ssao.radius);
}

void SsaoPass::Execute()
{
	const SsaoSettings& ssao = renderContext.GetSsaoSettings();
	if (!ssao.active)
	{
		return; // Forward ignores the texture
	}

	int width = 0;
	int height = 0;
	renderContext.GetSceneViewportSize(width, height);

	SsaoConstants constants;
	constants.projection = renderContext.GetActiveCamera()->Projection();
	constants.inverseProjection = constants.projection.Invert();
	constants.width = static_cast<float>(width);
	constants.height = static_cast<float>(height);
	constants.radius = ssao.radius;
	constants.bias = ssao.radius * ssao.biasPercent * 0.01f;
	constants.sampleCount = SampleCounts[sampleCountIndex];

	const HTexture depthTexture = renderContext.GetTexture(renderContext.GetSceneDepthBuffer());
	const HTexture normalsTexture = renderContext.GetTexture("RT_NormalsAndDepthPrePass");

	renderContext.SetupRenderPass(commandList, pipelineState, rootSignature);
	renderContext.SetDescriptorHeapCompute(commandList);
	renderContext.SetInlineConstantsUAV(commandList, SsaoConstantCount, &constants, 0);

	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, depthTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, normalsTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 1);
	renderContext.BindTextureOnlySRV(commandList, depthTexture, 2);
	renderContext.BindTextureOnlySRV(commandList, normalsTexture, 3);
	renderContext.Dispatch(commandList, (width + 7) / 8, (height + 7) / 8, 1);
	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, depthTexture);
	renderContext.TransitionBack(commandList, normalsTexture);
}

void SsaoPass::PostSubmit()
{
}

void SsaoPass::Allocate(DeviceContext* deviceContext)
{
}

void SsaoPass::RegisterSettings(RenderPassSettings& settings)
{
	SsaoSettings& ssao = renderContext.GetSsaoSettings();
	settings.AddBool(GetName(), "ssao_enabled", "Enabled (needs the depth prepass)", &ssao.enabled);
	settings.AddBool(GetName(), "ssao_show", "Show visibility only", &ssao.showVisibility);
	settings.AddBool(GetName(), "ssao_blur", "Blur", &ssao.blur);
	settings.AddCombo(GetName(), "ssao_samples", "Samples", &sampleCountIndex, SampleCountItems,
		static_cast<int>(sizeof(SampleCountItems) / sizeof(SampleCountItems[0])));
	settings.AddFloat(GetName(), "ssao_radius", "Radius (% of scene radius)", &ssao.radiusPercent, 0.1f, 25.0f, 0.05f);
	settings.AddFloat(GetName(), "ssao_bias", "Bias (% of AO radius)", &ssao.biasPercent, 0.0f, 50.0f, 0.1f);
	settings.AddFloat(GetName(), "ssao_power", "Power (1 = as measured)", &ssao.power, 0.1f, 8.0f, 0.05f);
	settings.AddText(GetName(), "ssao_radius_info", "AO radius", radiusInfo);
}
