#include "AmbientOcclusionPass.h"
#include "../RenderContext.h"
#include "../../bind/RootSignatureBuilder.h"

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
}

void AmbientOcclusionPass::Initialize()
{
}

void AmbientOcclusionPass::Update()
{
}

void AmbientOcclusionPass::Execute()
{
	// Nothing yet: PreExecute/PostExecute still reset and submit an empty command list,
	// so the pass shows up as an "AmbientOcclusion" event in PIX between the prepass and Forward.
}

void AmbientOcclusionPass::PostSubmit()
{
}

void AmbientOcclusionPass::Allocate(DeviceContext* deviceContext)
{
}
