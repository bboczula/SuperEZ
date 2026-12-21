#include "NormalsAndDepthPrePass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"
#include "../../core/InputLayout.h"

extern RenderContext renderContext;

NormalsAndDepthPrePass::NormalsAndDepthPrePass() : RenderPass(L"NormalsAndDepthPre", L"normals_and_depth_pre.hlsl", Type::Graphics)
{
}

NormalsAndDepthPrePass::~NormalsAndDepthPrePass()
{
}

void NormalsAndDepthPrePass::PostAssetLoad()
{
}

void NormalsAndDepthPrePass::ConfigurePipelineState()
{
	// Pre-AutomaticInitialize Procedure
	inputLayout = renderContext.CreateInputLayout();
	renderContext.GetInputLayout(inputLayout)->AppendElementT(VertexStream::Position);

	// Now we can create the root signature
	RootSignatureBuilder builder;
	rootSignature = renderContext.CreateRootSignature(builder);

	renderTarget = renderContext.CreateRenderTarget("RT_NormalsAndDepthPrePass", RenderTargetFormat::RGB8_UNORM, 64, 64);
}

void NormalsAndDepthPrePass::Initialize()
{
}

void NormalsAndDepthPrePass::Update()
{
}

void NormalsAndDepthPrePass::Execute()
{
}

void NormalsAndDepthPrePass::PostSubmit()
{
}

void NormalsAndDepthPrePass::Allocate(DeviceContext* deviceContext)
{
}

void NormalsAndDepthPrePass::RegisterSettings(RenderPassSettings& settings)
{
}
