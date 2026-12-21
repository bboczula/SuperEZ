#include "NormalsAndDepthPrePass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"
#include "../../core/InputLayout.h"
#include "../../engine/camera/Camera.h"

#include <assert.h>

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
	renderContext.GetInputLayout(inputLayout)->AppendElementT(VertexStream::Position, VertexStream::Color, VertexStream::TexCoord, VertexStream::Normal);

	// Now we can create the root signature
	RootSignatureBuilder builder;
	builder.AddConstants(16, 0, 0, D3D12_SHADER_VISIBILITY_VERTEX); // [0] b0 viewProjection
	builder.AddConstants(16, 1, 0, D3D12_SHADER_VISIBILITY_VERTEX); // [1] b1 world
	builder.AddConstants(16, 2, 0, D3D12_SHADER_VISIBILITY_VERTEX); // [2] b2 view (needed at R10)
	rootSignature = renderContext.CreateRootSignature(builder);

	int viewportWidth = 0;
	int viewportHeight = 0;
	renderContext.GetSceneViewportSize(viewportWidth, viewportHeight);
	renderTarget = renderContext.CreateRenderTarget("RT_NormalsAndDepthPrePass", RenderTargetFormat::RGBA16_FLOAT, viewportWidth, viewportHeight);
	// The scene depth: written and cleared here, reused read-only by ForwardPass
	depthBuffer = renderContext.CreateDepthBuffer(viewportWidth, viewportHeight, "DB_SceneDepth");
	renderContext.SetSceneDepthBuffer(depthBuffer);

	// R6: the normals and the depth must line up pixel for pixel
	const auto normalsDesc = renderContext.GetTexture(renderContext.GetTexture(renderTarget))->GetResource()->GetDesc();
	const auto depthDesc = renderContext.GetTexture(renderContext.GetTexture(depthBuffer))->GetResource()->GetDesc();
	assert(normalsDesc.Width == depthDesc.Width && normalsDesc.Height == depthDesc.Height && "Normals and scene depth sizes differ");
	(void)normalsDesc; (void)depthDesc; // unused when asserts are compiled out
}

void NormalsAndDepthPrePass::Initialize()
{
}

void NormalsAndDepthPrePass::Update()
{
	// Runs before any pass executes, so ForwardPass sees this frame's choice
	renderContext.SetDepthPrepassEnabled(enabled);
}

void NormalsAndDepthPrePass::Execute()
{
	if (!enabled)
	{
		// Draw nothing: the normals and DB_SceneDepth keep their last contents
		return;
	}

	renderContext.SetupRenderPass(commandList, pipelineState, rootSignature);
	renderContext.SetDescriptorHeap(commandList);
	renderContext.BindRenderTargetWithDepth(commandList, renderTarget, depthBuffer);
	renderContext.CleraRenderTarget(commandList, renderTarget);
	renderContext.ClearDepthBuffer(commandList, depthBuffer);

	renderContext.SetInlineConstants(commandList, renderContext.GetActiveCamera()->ViewProjecttion(), 0);
	renderContext.SetInlineConstants(commandList, renderContext.GetActiveCamera()->View(), 2);

	const auto& items = renderContext.GetRenderItems();
	for (const RenderItem& item : items)
	{
		renderContext.SetInlineConstants(commandList, item.World(), 1);
		renderContext.BindGeometry(commandList, item.mesh);
		renderContext.DrawMesh(commandList, item.mesh);
	}
}

void NormalsAndDepthPrePass::PostSubmit()
{
}

void NormalsAndDepthPrePass::Allocate(DeviceContext* deviceContext)
{
}

void NormalsAndDepthPrePass::RegisterSettings(RenderPassSettings& settings)
{
	settings.AddBool(GetName(), "use_depth_prepass", "Use depth prepass", &enabled);
}
