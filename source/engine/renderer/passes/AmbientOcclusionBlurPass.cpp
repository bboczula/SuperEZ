#include "AmbientOcclusionBlurPass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"

#include <assert.h>

extern RenderContext renderContext;

AmbientOcclusionBlurPass::AmbientOcclusionBlurPass() : RenderPass(L"AmbientOcclusionBlur", L"ambient_occlusion_blur.hlsl", Type::Compute)
{
}

AmbientOcclusionBlurPass::~AmbientOcclusionBlurPass()
{
}

void AmbientOcclusionBlurPass::PostAssetLoad()
{
}

void AmbientOcclusionBlurPass::ConfigurePipelineState()
{
	RootSignatureBuilder builder;
	builder.AddConstants(4, 0, 0, D3D12_SHADER_VISIBILITY_ALL); // [0] b0 params (width, height)
	builder.AddUAVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL);     // [1] u0 blurred AO
	builder.AddSRVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL);     // [2] t0 raw AO
	rootSignature = renderContext.CreateRootSignature(builder);

	int viewportWidth = 0;
	int viewportHeight = 0;
	renderContext.GetSceneViewportSize(viewportWidth, viewportHeight);
	params.width = static_cast<float>(viewportWidth);
	params.height = static_cast<float>(viewportHeight);

	// Same format, size and flags as the raw AO (see AmbientOcclusionPass)
	TextureCreateDesc textureDesc;
	textureDesc.width = viewportWidth;
	textureDesc.height = viewportHeight;
	textureDesc.format = DXGI_FORMAT_R8_UNORM;
	textureDesc.name = "RT_AmbientOcclusion";
	textureDesc.createUav = true;
	textureDesc.staticUav = true;
	textureDesc.staticSrv = true;
	textureDesc.createRtv = true; // only for the render target wrapper, which puts it in Blit's list
	textureDesc.lifeSpan = APP;
	outputTexture = renderContext.CreateEmptyTexture(textureDesc);
	renderTarget = renderContext.CreateRenderTarget("RT_AmbientOcclusion", outputTexture);
}

void AmbientOcclusionBlurPass::Initialize()
{
	// AmbientOcclusionPass comes earlier in the graph, so its texture exists by now
	inputTexture = renderContext.GetTexture("RT_AmbientOcclusionRaw");
	assert(inputTexture.IsValid() && "The blur needs AmbientOcclusionPass before it");
}

void AmbientOcclusionBlurPass::Update()
{
}

void AmbientOcclusionBlurPass::Execute()
{
	if (!renderContext.IsAmbientOcclusionEnabled())
	{
		return; // nothing new to blur, Forward uses AO = 1
	}

	renderContext.TransitionTo(commandList, inputTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	renderContext.SetupRenderPass(commandList, pipelineState, rootSignature);
	renderContext.SetDescriptorHeapCompute(commandList);
	renderContext.SetInlineConstantsUAV(commandList, 4, &params, 0);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 1);
	renderContext.BindTextureOnlySRV(commandList, inputTexture, 2);

	const UINT width = static_cast<UINT>(params.width);
	const UINT height = static_cast<UINT>(params.height);
	renderContext.Dispatch(commandList, (width + 7) / 8, (height + 7) / 8, 1);

	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, inputTexture);
}

void AmbientOcclusionBlurPass::PostSubmit()
{
}

void AmbientOcclusionBlurPass::Allocate(DeviceContext* deviceContext)
{
}
