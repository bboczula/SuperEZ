#include "HighlightInputPass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"
#include "../../core/InputLayout.h"
#include "../../engine/camera/Camera.h"

extern RenderContext renderContext;

HighlightInputPass::HighlightInputPass() : RenderPass(L"HighlightInput", L"highlight_input.hlsl", Type::Graphics)
{
}

HighlightInputPass::~HighlightInputPass()
{
}

void HighlightInputPass::ConfigurePipelineState()
{
    // Pre-AutomaticInitialize Procedure
    inputLayout = renderContext.CreateInputLayout();
    renderContext.GetInputLayout(inputLayout)->AppendElementT(VertexStream::Position);

    // Now we can create the root signature
    RootSignatureBuilder builder;
    builder.AddConstants(16, 0, 0, D3D12_SHADER_VISIBILITY_ALL); // Root Constants @ b0
    builder.AddConstants(16, 1, 0, D3D12_SHADER_VISIBILITY_ALL); // Root Constants @ b1
    rootSignature = renderContext.CreateRootSignature(builder);

    int viewportWidth = 0;
    int viewportHeight = 0;
    renderContext.GetSceneViewportSize(viewportWidth, viewportHeight);
    renderTarget = renderContext.CreateRenderTarget("RT_HighlightInputPass", renderContext.GetTexture("HighlightClearTexture"));
    depthBuffer = renderContext.CreateDepthBuffer();
}

void HighlightInputPass::PostAssetLoad()
{
}

void HighlightInputPass::Initialize()
{
}

void HighlightInputPass::Update()
{
}

void HighlightInputPass::Execute()
{
	renderContext.SetupRenderPass(commandList, pipelineState, rootSignature);
	renderContext.SetDescriptorHeap(commandList);
	renderContext.TransitionTo(commandList, renderContext.GetTexture(renderTarget), D3D12_RESOURCE_STATE_RENDER_TARGET);
	renderContext.BindRenderTargetWithDepth(commandList, renderTarget, depthBuffer);
	renderContext.ClearDepthBuffer(commandList, depthBuffer);
	renderContext.SetInlineConstants(commandList, renderContext.GetActiveCamera()->ViewProjecttion(), 0);

	auto selectedObjectId = renderContext.GetSelectedObjectId();
	RenderItem* selectedItem = renderContext.GetRenderItemById(selectedObjectId);
	if (selectedItem == nullptr)
	{
		return;
	}
	//{
	//	renderContext.BindGeometry(commandList, HMesh(selectedObjectId));
	//	renderContext.DrawMesh(commandList, HMesh(selectedObjectId));
	//}

	RenderItem item = *selectedItem;
	renderContext.SetInlineConstants(commandList, item.World(), 1);
	renderContext.BindGeometry(commandList, item.mesh);
	renderContext.DrawMesh(commandList, item.mesh);

	//const auto& items = renderContext.GetRenderItems();
	//for (const RenderItem& item : items)
	//{
	//	renderContext.SetInlineConstants(commandList, item.World(), 1);
	//	renderContext.BindGeometry(commandList, item.mesh);
	//	renderContext.BindTexture(commandList, item.texture, 2);
	//	renderContext.DrawMesh(commandList, item.mesh);
	//}

	renderContext.TransitionBack(commandList, renderContext.GetTexture(renderTarget));
}

void HighlightInputPass::PostSubmit()
{
}

void HighlightInputPass::Allocate(DeviceContext* deviceContext)
{
}
