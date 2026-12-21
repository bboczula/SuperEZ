#include "AmbientOcclusionPass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"

#include <assert.h>

extern RenderContext renderContext;

AmbientOcclusionPass::AmbientOcclusionPass() : RenderPass(L"AmbientOcclusion", L"ambient_occlusion.hlsl", Type::Compute)
{
}

AmbientOcclusionPass::~AmbientOcclusionPass()
{
}

void AmbientOcclusionPass::PostAssetLoad()
{
}

void AmbientOcclusionPass::ConfigurePipelineState()
{
	// A compute PSO still needs a root signature, even an empty one.
	// The real parameters (matrices, UAV u0, depth t0, normals t1) arrive in R4.
	RootSignatureBuilder builder;
	rootSignature = renderContext.CreateRootSignature(builder);

	// The AO output. One channel is enough, R8_UNORM stores 0..1 in a byte.
	// It must match the scene depth exactly, since AO pixel (x, y) is read by Forward at SV_Position (x, y).
	int viewportWidth = 0;
	int viewportHeight = 0;
	renderContext.GetSceneViewportSize(viewportWidth, viewportHeight);

	TextureCreateDesc textureDesc;
	textureDesc.width = viewportWidth;
	textureDesc.height = viewportHeight;
	textureDesc.format = DXGI_FORMAT_R8_UNORM;
	textureDesc.name = "RT_AmbientOcclusionRaw"; // same name as the RT below, so GetTexture("RT_AmbientOcclusionRaw") finds it
	textureDesc.createUav = true;  // the compute shader writes it (u0)
	textureDesc.staticUav = true;
	textureDesc.staticSrv = true;  // the blur and Forward read it (createSrv is already true by default)
	textureDesc.createRtv = true;  // only so it can be wrapped as a render target below
	textureDesc.lifeSpan = APP;
	outputTexture = renderContext.CreateEmptyTexture(textureDesc);

	// Not drawn to as a render target: the wrapper only puts it in the Blit debug list.
	renderTarget = renderContext.CreateRenderTarget("RT_AmbientOcclusionRaw", outputTexture);
}

void AmbientOcclusionPass::Initialize()
{
	// The prepass created the scene depth in its ConfigurePipelineState, so it exists by now
	const auto aoDesc = renderContext.GetTexture(outputTexture)->GetResource()->GetDesc();
	const auto depthDesc = renderContext.GetTexture(renderContext.GetTexture(renderContext.GetSceneDepthBuffer()))->GetResource()->GetDesc();
	assert(aoDesc.Width == depthDesc.Width && aoDesc.Height == depthDesc.Height && "AO texture and scene depth sizes differ");
	(void)aoDesc; (void)depthDesc; // unused when asserts are compiled out

	// Look the normals up once: GetTexture(name) is a linear strcmp over every texture
	normalsTexture = renderContext.GetTexture("RT_NormalsAndDepthPrePass");
	assert(normalsTexture.IsValid() && "AO needs the prepass normals");
}

void AmbientOcclusionPass::Update()
{
}

void AmbientOcclusionPass::Execute()
{
	// The prepass left its outputs as a depth target and a render target. A compute shader
	// reads them as NON_PIXEL_SHADER_RESOURCE ("non pixel" = any stage except the pixel shader)
	// and writes the AO through a UAV.
	HTexture depthTexture = renderContext.GetTexture(renderContext.GetSceneDepthBuffer());
	renderContext.TransitionTo(commandList, depthTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, normalsTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	// (R4/R5: bind and dispatch here)

	// Put everything back, so Forward still finds the depth in DEPTH_WRITE as it expects
	renderContext.TransitionBack(commandList, outputTexture);
	renderContext.TransitionBack(commandList, normalsTexture);
	renderContext.TransitionBack(commandList, depthTexture);
}

void AmbientOcclusionPass::PostSubmit()
{
}

void AmbientOcclusionPass::Allocate(DeviceContext* deviceContext)
{
}
