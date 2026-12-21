#include "RenderGraph.h"
#include "RenderPass.h"
#include "passes/ForwardPass.h"
#include "passes/ImGuiPass.h"
#include "passes/BlitPass.h"
#include "passes/SelectionPass.h"
#include "passes/HighlightClearPass.h"
#include "passes/HighlightInputPass.h"
#include "passes/HighlightPass.h"
#include "passes/GrayscalePass.h"
#include "passes/CompositionPass.h"
#include "passes/ShadowMapPass.h"
#include "passes/UserInterfacePass.h"
#include "passes/NormalsAndDepthPrePass.h"
#include "passes/AmbientOcclusionPass.h"
#include "passes/AmbientOcclusionBlurPass.h"

#include <cstdlib>
#include <tracy/Tracy.hpp>

RenderGraph::RenderGraph(const EngineAssets& engineAssets)
	: engineAssets(engineAssets)
{
	RenderPass* selectionPass = new SelectionPass();
	renderPasses.push_back(selectionPass);

	RenderPass* shadowMapPass = new ShadowMapPass();
	renderPasses.push_back(shadowMapPass);

	RenderPass* normalsAndDepthPrePass = new NormalsAndDepthPrePass();
	renderPasses.push_back(normalsAndDepthPrePass);

	// Reads the prepass depth and normals, its AO texture is read by ForwardPass
	RenderPass* ambientOcclusionPass = new AmbientOcclusionPass();
	renderPasses.push_back(ambientOcclusionPass);

	RenderPass* ambientOcclusionBlurPass = new AmbientOcclusionBlurPass();
	renderPasses.push_back(ambientOcclusionBlurPass);

	RenderPass* forwardPass = new ForwardPass();
	renderPasses.push_back(forwardPass);

#if IS_EDITOR
	RenderPass* highlightClearPass = new HighlightClearPass();
	renderPasses.push_back(highlightClearPass);

	RenderPass* highlightInputPass = new HighlightInputPass();
	renderPasses.push_back(highlightInputPass);

	RenderPass* highlightPass = new HighlightPass();
	renderPasses.push_back(highlightPass);

	RenderPass* grayscalePass = new GrayscalePass();
	renderPasses.push_back(grayscalePass);
#endif

	RenderPass* compositionPass = new CompositionPass();
	renderPasses.push_back(compositionPass);

	RenderPass* userInterface = new UserInterfacePass(engineAssets);
	renderPasses.push_back(userInterface);

#if IS_EDITOR
	RenderPass* imguiPass = new ImGuiPass(&settings);
	renderPasses.push_back(imguiPass);
#endif

	RenderPass* blitPass = new BlitPass();
	renderPasses.push_back(blitPass);

	// Here we could define the dependencies between the render passes

	// Maybe we could put the final blit here too
}

void RenderGraph::Execute()
{
	// Update every pass before executing any of them. ForwardPass::Update moves the camera,
	// and passes that run before it (like the depth prepass) must see the same camera.
	for (RenderPass* renderPass : renderPasses)
	{
		renderPass->Update();
	}

	for (RenderPass* renderPass : renderPasses)
	{
		// One profiler zone per pass, named after it (pass names are ASCII).
		char passName[64];
		size_t converted = 0;
		wcstombs_s(&converted, passName, renderPass->GetName(), _TRUNCATE);
		ZoneTransientN(passZone, passName, true);
		renderPass->PreExecute();
		renderPass->Execute();
 		renderPass->PostExecute();
		renderPass->PostSubmit();
	}
}

void RenderGraph::Initialize()
{
	for (RenderPass* renderPass : renderPasses)
	{
		renderPass->ConfigurePipelineState();
		renderPass->AutomaticInitialize();
		renderPass->Initialize();
		renderPass->RegisterSettings(settings);
	}
}

void RenderGraph::PostAssetLoad()
{
	for (RenderPass* renderPass : renderPasses)
	{
		renderPass->PostAssetLoad();
	}
}
