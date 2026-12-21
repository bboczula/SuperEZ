#include "NormalsAndDepthPrePass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"
#include "../../core/InputLayout.h"
#include "../../engine/camera/Camera.h"
#include "../../engine/WindowContext.h"

extern RenderContext renderContext;
extern WindowContext windowContext;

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

	// Menu height seems to be 20 pixels
// The actual viewport size is this ImVec2(1920 - 400, 1080 - menuHeight - 25);
	int viewportWidth = 1920;
	int viewportHeight = 1080;
#if IS_EDITOR
	const int menuHeight = 20;
	viewportWidth -= 400; // Assuming the menu takes 400 pixels
	viewportHeight -= menuHeight - 25; // Assuming the status bar takes 25 pixels
#endif
	renderTarget = renderContext.CreateRenderTarget("RT_NormalsAndDepthPrePass", RenderTargetFormat::RGBA16_FLOAT, viewportWidth, viewportHeight);
	// The scene depth: written and cleared here, reused read-only by ForwardPass
	depthBuffer = renderContext.CreateDepthBuffer(windowContext.GetWidth(), windowContext.GetHeight(), "DB_SceneDepth");
	renderContext.SetSceneDepthBuffer(depthBuffer);
}

void NormalsAndDepthPrePass::Initialize()
{
}

void NormalsAndDepthPrePass::Update()
{
}

void NormalsAndDepthPrePass::Execute()
{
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
}
