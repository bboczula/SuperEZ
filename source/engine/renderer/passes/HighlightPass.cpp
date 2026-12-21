#include "HighlightPass.h"
#include "../RenderContext.h"
#include "../../core/InputLayout.h"
#include "../../bind/RootSignatureBuilder.h"

extern RenderContext renderContext;

HighlightPass::HighlightPass() : RenderPass(L"Highlight", L"highlight.hlsl", Type::Compute)
{
}

void HighlightPass::ConfigurePipelineState()
{
	RootSignatureBuilder builder;
	builder.AddConstants(1, 0, 0, D3D12_SHADER_VISIBILITY_ALL); // Root Constants @ b0
	builder.AddConstants(1, 1, 0, D3D12_SHADER_VISIBILITY_ALL); // Root Constants @ b1
	builder.AddUAVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL); // UAV u0
	builder.AddSRVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL); // SRV t0
	rootSignature = renderContext.CreateRootSignature(builder);

	int viewportWidth = 0;
	int viewportHeight = 0;
	renderContext.GetSceneViewportSize(viewportWidth, viewportHeight);
	TextureCreateDesc textureDesc;
	textureDesc.width = viewportWidth;
	textureDesc.height = viewportHeight;
	textureDesc.format = DXGI_FORMAT_R32_UINT;
	textureDesc.name = "HighlightOutputTexture";
	textureDesc.createUav = true;
	textureDesc.createRtv = true;
	textureDesc.staticSrv = true;
	textureDesc.staticUav = true;
	textureDesc.lifeSpan = APP;
	outputTexture = renderContext.CreateEmptyTexture(textureDesc);
}

void HighlightPass::PostAssetLoad()
{
}

void HighlightPass::Initialize()
{
}

void HighlightPass::Update()
{
}

void HighlightPass::Execute()
{
	HTexture highlightSeedTexture = renderContext.GetTexture("HighlightClearTexture");
	int viewportWidth = 0;
	int viewportHeight = 0;
	renderContext.GetSceneViewportSize(viewportWidth, viewportHeight);

	// The input texture needs to be 4, previous ones don't have valid SRV offset
	renderContext.SetupRenderPass(commandList, pipelineState, rootSignature);
	renderContext.SetDescriptorHeapCompute(commandList);
	renderContext.SetInlineConstantsUAV(commandList, 1, &viewportWidth, 0); // INVALID value
	renderContext.SetInlineConstantsUAV(commandList, 1, &viewportHeight, 1); // INVALID value

	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 2); // Output Texture
	renderContext.BindTextureOnlySRV(commandList, highlightSeedTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, highlightSeedTexture);

	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, highlightSeedTexture, 2);
	renderContext.BindTextureOnlySRV(commandList, outputTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, highlightSeedTexture);
	renderContext.TransitionBack(commandList, outputTexture);

	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 2); // Output Texture
	renderContext.BindTextureOnlySRV(commandList, highlightSeedTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, highlightSeedTexture);

	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, highlightSeedTexture, 2);
	renderContext.BindTextureOnlySRV(commandList, outputTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, highlightSeedTexture);
	renderContext.TransitionBack(commandList, outputTexture);

	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 2); // Output Texture
	renderContext.BindTextureOnlySRV(commandList, highlightSeedTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, highlightSeedTexture);

	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, highlightSeedTexture, 2);
	renderContext.BindTextureOnlySRV(commandList, outputTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, highlightSeedTexture);
	renderContext.TransitionBack(commandList, outputTexture);

	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 2); // Output Texture
	renderContext.BindTextureOnlySRV(commandList, highlightSeedTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, highlightSeedTexture);

	renderContext.TransitionTo(commandList, highlightSeedTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.BindTextureOnlyUAV(commandList, highlightSeedTexture, 2);
	renderContext.BindTextureOnlySRV(commandList, outputTexture, 3);
	renderContext.Dispatch(commandList, 1920 / 8, 1080 / 8, 1);
	renderContext.TransitionBack(commandList, highlightSeedTexture);
	renderContext.TransitionBack(commandList, outputTexture);
}

void HighlightPass::PostSubmit()
{
}

void HighlightPass::Allocate(DeviceContext* deviceContext)
{
}
