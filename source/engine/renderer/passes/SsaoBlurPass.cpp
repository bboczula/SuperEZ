#include "SsaoBlurPass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"
#include "../../engine/camera/Camera.h"

extern RenderContext renderContext;

namespace
{
	// Mirrors SsaoBlurConstants in ssao_blur.hlsl
	struct SsaoBlurConstants
	{
		DirectX::SimpleMath::Matrix inverseProjection;
		float width;
		float height;
		float planeTolerance;
	};
	constexpr UINT SsaoBlurConstantCount = sizeof(SsaoBlurConstants) / 4;

	// How far a neighbour may leave the pixel's plane, as a fraction of the AO radius
	constexpr float PlaneToleranceFraction = 0.1f;
}

SsaoBlurPass::SsaoBlurPass() : RenderPass(L"SsaoBlur", L"ssao_blur.hlsl", Type::Compute)
{
}

SsaoBlurPass::~SsaoBlurPass()
{
}

void SsaoBlurPass::ConfigurePipelineState()
{
	RootSignatureBuilder builder;
	builder.AddConstants(SsaoBlurConstantCount, 0, 0, D3D12_SHADER_VISIBILITY_ALL); // [0] b0
	builder.AddUAVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL); // [1] u0 blurred visibility
	builder.AddSRVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL); // [2] t0 raw visibility
	builder.AddSRVTable(1, 1, D3D12_SHADER_VISIBILITY_ALL); // [3] t1 scene depth
	builder.AddSRVTable(2, 1, D3D12_SHADER_VISIBILITY_ALL); // [4] t2 view-space normals
	rootSignature = renderContext.CreateRootSignature(builder);

	outputTexture = renderContext.CreateSsaoTexture("RT_SsaoBlurred");
}

void SsaoBlurPass::PostAssetLoad()
{
}

void SsaoBlurPass::Initialize()
{
}

void SsaoBlurPass::Update()
{
}

void SsaoBlurPass::Execute()
{
	const SsaoSettings& ssao = renderContext.GetSsaoSettings();
	if (!ssao.active || !ssao.blur)
	{
		return; // Forward reads RT_SsaoRaw, or nothing
	}

	int width = 0;
	int height = 0;
	renderContext.GetSceneViewportSize(width, height);

	SsaoBlurConstants constants;
	constants.inverseProjection = renderContext.GetActiveCamera()->Projection().Invert();
	constants.width = static_cast<float>(width);
	constants.height = static_cast<float>(height);
	constants.planeTolerance = ssao.radius * PlaneToleranceFraction;

	const HTexture rawTexture = renderContext.GetTexture("RT_SsaoRaw");
	const HTexture depthTexture = renderContext.GetTexture(renderContext.GetSceneDepthBuffer());
	const HTexture normalsTexture = renderContext.GetTexture("RT_NormalsAndDepthPrePass");

	renderContext.SetupRenderPass(commandList, pipelineState, rootSignature);
	renderContext.SetDescriptorHeapCompute(commandList);
	renderContext.SetInlineConstantsUAV(commandList, SsaoBlurConstantCount, &constants, 0);

	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, rawTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, depthTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, normalsTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 1);
	renderContext.BindTextureOnlySRV(commandList, rawTexture, 2);
	renderContext.BindTextureOnlySRV(commandList, depthTexture, 3);
	renderContext.BindTextureOnlySRV(commandList, normalsTexture, 4);
	renderContext.Dispatch(commandList, (width + 7) / 8, (height + 7) / 8, 1);
	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, rawTexture);
	renderContext.TransitionBack(commandList, depthTexture);
	renderContext.TransitionBack(commandList, normalsTexture);
}

void SsaoBlurPass::PostSubmit()
{
}

void SsaoBlurPass::Allocate(DeviceContext* deviceContext)
{
}
