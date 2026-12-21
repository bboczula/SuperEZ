#include "AmbientOcclusionPass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"
#include "../../engine/camera/Camera.h"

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
	// Root index = order of the Add calls, register = the bN/tN/uN the shader declares.
	// 16 + 16 + 8 constants + 3 tables = 43 of the 64 DWORDs a root signature may hold.
	RootSignatureBuilder builder;
	builder.AddConstants(16, 0, 0, D3D12_SHADER_VISIBILITY_ALL); // [0] b0 projection
	builder.AddConstants(16, 1, 0, D3D12_SHADER_VISIBILITY_ALL); // [1] b1 inverse projection
	builder.AddConstants(8, 2, 0, D3D12_SHADER_VISIBILITY_ALL);  // [2] b2 params
	builder.AddUAVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL);      // [3] u0 AO output
	builder.AddSRVTable(0, 1, D3D12_SHADER_VISIBILITY_ALL);      // [4] t0 scene depth
	builder.AddSRVTable(1, 1, D3D12_SHADER_VISIBILITY_ALL);      // [5] t1 view-space normals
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
	params.width = static_cast<float>(viewportWidth);
	params.height = static_cast<float>(viewportHeight);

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
	// Without the prepass there is no fresh depth or normals to work from (Update order:
	// the prepass has already published its flag by now, it comes first in the graph)
	renderContext.SetAmbientOcclusionEnabled(enabled && renderContext.IsDepthPrepassEnabled());

	// Once per frame on the CPU: the shader rebuilds positions with the inverse and
	// projects samples with the projection itself. Inverting per pixel would be wasteful.
	projection = renderContext.GetActiveCamera()->Projection();
	inverseProjection = projection.Invert();
}

void AmbientOcclusionPass::Execute()
{
	if (!renderContext.IsAmbientOcclusionEnabled())
	{
		return; // Forward uses AO = 1, the stale texture is never read
	}

	// The prepass left its outputs as a depth target and a render target. A compute shader
	// reads them as NON_PIXEL_SHADER_RESOURCE ("non pixel" = any stage except the pixel shader)
	// and writes the AO through a UAV.
	HTexture depthTexture = renderContext.GetTexture(renderContext.GetSceneDepthBuffer());
	renderContext.TransitionTo(commandList, depthTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, normalsTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
	renderContext.TransitionTo(commandList, outputTexture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

	// Compute binds: SetCompute* calls, the CBV/SRV/UAV heap only (no samplers in compute)
	renderContext.SetupRenderPass(commandList, pipelineState, rootSignature);
	renderContext.SetDescriptorHeapCompute(commandList);
	renderContext.SetInlineConstantsUAV(commandList, 16, &projection, 0);
	renderContext.SetInlineConstantsUAV(commandList, 16, &inverseProjection, 1);
	renderContext.SetInlineConstantsUAV(commandList, 8, &params, 2);
	renderContext.BindTextureOnlyUAV(commandList, outputTexture, 3);
	renderContext.BindTextureOnlySRV(commandList, depthTexture, 4);
	renderContext.BindTextureOnlySRV(commandList, normalsTexture, 5);

	// One thread per pixel in 8x8 groups. Round up so the last partial row/column of groups
	// still runs (1520 / 8 = 190 exactly, but 1035 / 8 = 129.4 -> 130); the shader skips the extra threads.
	const UINT width = static_cast<UINT>(params.width);
	const UINT height = static_cast<UINT>(params.height);
	renderContext.Dispatch(commandList, (width + 7) / 8, (height + 7) / 8, 1);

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

void AmbientOcclusionPass::RegisterSettings(RenderPassSettings& settings)
{
	settings.AddBool(GetName(), "ssao_enabled", "SSAO enabled", &enabled);
	settings.AddFloat(GetName(), "ssao_radius", "Radius (scene units)", &params.radius, 0.01f, 5.0f, 0.01f);
	settings.AddFloat(GetName(), "ssao_bias", "Bias", &params.bias, 0.0f, 0.5f, 0.001f);
	settings.AddFloat(GetName(), "ssao_intensity", "Intensity (power)", &params.intensity, 0.1f, 8.0f, 0.1f);
}
