#include "RenderContext.h"
#include "../core/DeviceContext.h"
#include "../engine/WindowContext.h"
#include "../core/DepthBuffer.h"
#include "../asset/Mesh.h"
#include "../asset/Material.h"
#include "../core/VertexBuffer.h"
#include "../core/InputLayout.h"
#include "../core/Buffer.h"
#include "Shader.h"
#include "../engine/camera/Camera.h"
#include "../bind/RootSignatureBuilder.h"
#include "../bind/CommandList.h"
#include "../bind/PipelineState.h"
#include "../bind/RootSignature.h"
#include "RenderTarget.h"

#include <Windows.h>
#include <d3dcompiler.h>
#include "../../externals/SimpleMath/SimpleMath.h"
#include <tracy/Tracy.hpp>
#include "debugapi.h"
#include "../Utils.h"
#include "MipGeneration.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

extern WindowContext windowContext;
extern DeviceContext deviceContext;

RenderContext::RenderContext()
{
	OutputDebugString(L"RenderContext Constructor\n");
}

RenderContext::~RenderContext()
{
	OutputDebugString(L"RenderContext Destructor\n");

	// Reelease Render Resources
	for (auto& pipelineState : pipelineStates)
	{
		delete pipelineState;
	}
	for (auto& shader : shaders)
	{
		delete shader;
	}
	for (auto& rootSignature : rootSignatures)
	{
		delete rootSignature;
	}
	for (auto& camera : cameras)
	{
		delete camera;
	}
}

void RenderContext::CreateDescriptorHeap(DeviceContext* deviceContext)
{
	OutputDebugString(L"CreateDescriptorHeap\n");
	rtvHeap.Create(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, deviceContext);
	dsvHeap.Create(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, deviceContext);
	cbvSrvUavHeap.Create(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, deviceContext);
	samplerHeap.Create(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, deviceContext);
}

void RenderContext::UnloadAssets()
{
	// Pending copies may target buffers deleted below
	FlushUploads(true);

	//for(int i = 0; i < meshes.size(); i++)
	//{
	//	delete meshes[i];
	//	delete materials[i];
	//}

	while(!vertexBuffers.empty())
	{
		delete vertexBuffers.back();
		vertexBuffers.pop_back();
	}

	while(!meshes.empty())
	{
		delete meshes.back();
		meshes.pop_back();
	}

	// Delete everything from index 2 onward
	// This is very bad, it so happens that first two textures are the back buffer textures
	// Next is the one we render to, and the last one is the depth buffer
	// But this is basically just a coincidence I think at least for the last two
	for (size_t i = 0; i < textures.size(); ++i)
	{
		if (textures[i]->GetLifeSpan() == SCENE)
		{
			delete textures[i];
		}
	}

	// Shrink the vector to just keep the first two
	//textures.resize(4);

	while(!materials.empty())
	{
		delete materials.back();
		materials.pop_back();
	}

	while (!cameras.empty())
	{
		delete cameras.back();
		cameras.pop_back();
	}

	renderItems.clear();
	currentSelectedObjectID = ~0u;
	wasObjectSeleced = false;
	activeCameraIndex = 0;

	cbvSrvUavHeap.Reset();
	rtvHeap.Reset();
	dsvHeap.Reset();
}

std::vector<RenderItem>& RenderContext::GetRenderItems()
{
	// TODO: insert return statement here
	return renderItems;
}

RenderItem* RenderContext::GetRenderItemById(uint32_t id)
{
	for (auto& item : renderItems)
	{
		if (item.id == id)
		{
			return &item;
		}
	}
	return nullptr;
}

void RenderContext::UpdateSunlightViewProjection()
{
	using DirectX::SimpleMath::Matrix;
	using DirectX::SimpleMath::Vector3;

	Vector3 lightDirection(
		sunlightConstants.lightDirection[0],
		sunlightConstants.lightDirection[1],
		sunlightConstants.lightDirection[2]);
	if (lightDirection.LengthSquared() < 0.0001f)
	{
		lightDirection = Vector3(-0.4f, -1.0f, -0.3f);
	}
	lightDirection.Normalize();

	Vector3 up = Vector3::UnitY;
	if (fabsf(lightDirection.Dot(up)) > 0.95f)
	{
		up = Vector3::UnitZ;
	}

	Vector3 sceneMin(FLT_MAX, FLT_MAX, FLT_MAX);
	Vector3 sceneMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	for (const RenderItem& item : renderItems)
	{
		if (!item.mesh.IsValid())
		{
			continue;
		}

		const Mesh* mesh = meshes[item.mesh.Index()];
		const Vector3 localMin = mesh->GetLocalMin();
		const Vector3 localMax = mesh->GetLocalMax();
		const Matrix world = item.World();
		for (int x = 0; x < 2; ++x)
		{
			for (int y = 0; y < 2; ++y)
			{
				for (int z = 0; z < 2; ++z)
				{
					const Vector3 localCorner(
						x == 0 ? localMin.x : localMax.x,
						y == 0 ? localMin.y : localMax.y,
						z == 0 ? localMin.z : localMax.z);
					const Vector3 worldCorner = Vector3::Transform(localCorner, world);
					sceneMin = Vector3::Min(sceneMin, worldCorner);
					sceneMax = Vector3::Max(sceneMax, worldCorner);
				}
			}
		}
	}

	if (sceneMin.x == FLT_MAX)
	{
		sceneMin = Vector3(-1.0f, -1.0f, -1.0f);
		sceneMax = Vector3(1.0f, 1.0f, 1.0f);
	}

	const Vector3 sceneCenter = (sceneMin + sceneMax) * 0.5f;
	const Vector3 sceneExtents = (sceneMax - sceneMin) * 0.5f;
	const float sceneRadius = (std::max)(sceneExtents.Length(), 0.5f);
	const float lightDistance = sceneRadius * 2.0f;
	const Vector3 lightPosition = sceneCenter - lightDirection * lightDistance;
	const Matrix lightView = Matrix::CreateLookAt(lightPosition, sceneCenter, up);

	Vector3 lightMin(FLT_MAX, FLT_MAX, FLT_MAX);
	Vector3 lightMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	for (int x = 0; x < 2; ++x)
	{
		for (int y = 0; y < 2; ++y)
		{
			for (int z = 0; z < 2; ++z)
			{
				const Vector3 worldCorner(
					x == 0 ? sceneMin.x : sceneMax.x,
					y == 0 ? sceneMin.y : sceneMax.y,
					z == 0 ? sceneMin.z : sceneMax.z);
				const Vector3 lightCorner = Vector3::Transform(worldCorner, lightView);
				lightMin = Vector3::Min(lightMin, lightCorner);
				lightMax = Vector3::Max(lightMax, lightCorner);
			}
		}
	}

	const float padding = sceneRadius * 0.15f;
	const float nearPlane = (std::max)(-lightMax.z - padding, 0.1f);
	const float farPlane = (std::max)(-lightMin.z + padding, nearPlane + 0.5f);
	const Matrix lightProjection = Matrix::CreateOrthographicOffCenter(
		lightMin.x - padding,
		lightMax.x + padding,
		lightMin.y - padding,
		lightMax.y + padding,
		nearPlane,
		farPlane);
	sunlightViewProjection.viewProjection = lightView * lightProjection;
}

HRenderTarget RenderContext::CreateRenderTarget(const char* name, RenderTargetFormat format)
{
	int width = windowContext.GetWidth();
	int height = windowContext.GetHeight();
	return CreateRenderTarget(name, format, width, height);
}

HRenderTarget RenderContext::CreateRenderTarget(const char* name, RenderTargetFormat format, int width, int height)
{
	OutputDebugString(L"CreateRenderTarget\n");

	DXGI_FORMAT dxgiFormat = DXGI_FORMAT_UNKNOWN;
	switch (format)
	{
	case RenderTargetFormat::RGB8_UNORM:
		dxgiFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
		break;
	case RenderTargetFormat::R32G32_UINT:
		dxgiFormat = DXGI_FORMAT_R32G32_UINT;
		break;
	case RenderTargetFormat::R32_UINT:
		dxgiFormat = DXGI_FORMAT_R32_FLOAT;
		break;
	case RenderTargetFormat::RGBA16_FLOAT:
		dxgiFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
		break;
	};

	HTexture texture = CreateRenderTargetTexture(width, height, name, dxgiFormat);
	deviceContext.GetDevice()->CreateRenderTargetView(
		textures[texture.Index()]->GetResource(), nullptr, rtvHeap.Allocate(DescriptorHeap::HeapPartition::STATIC));

	renderTargets.push_back(new RenderTarget(
		width, height, texture.Index(), rtvHeap.Size(DescriptorHeap::HeapPartition::STATIC) - 1, name, dxgiFormat));

	return HRenderTarget(renderTargets.size() - 1);
}

HRenderTarget RenderContext::CreateRenderTarget(const char* name, HTexture texture)
{
	OutputDebugString(L"CreateRenderTarget (from Texture)\n");

	deviceContext.GetDevice()->CreateRenderTargetView(
		textures[texture.Index()]->GetResource(), nullptr, rtvHeap.Allocate(DescriptorHeap::HeapPartition::STATIC));

	D3D12_RESOURCE_DESC desc = textures[texture.Index()]->GetResource()->GetDesc();
	renderTargets.push_back(new RenderTarget(
		static_cast<UINT>(desc.Width), desc.Height, texture.Index(), rtvHeap.Size(DescriptorHeap::HeapPartition::STATIC) - 1, name, desc.Format));
	return HRenderTarget(renderTargets.size() - 1);
}

void RenderContext::GetSceneViewportSize(int& width, int& height) const
{
	width = 1920;
	height = 1080;
#if IS_EDITOR
	// The Editor shows the scene in a panel: minus the 400 px side panel,
	// the 20 px menu bar and the 25 px status bar (see ImGuiPass).
	width -= 400;
	height -= 20 + 25;
#endif
}

HTexture RenderContext::CreateSsaoTexture(const char* name)
{
	int width = 0;
	int height = 0;
	GetSceneViewportSize(width, height);

	TextureCreateDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = DXGI_FORMAT_R8_UNORM;
	desc.name = name;
	desc.createUav = true;
	desc.createRtv = true;
	desc.staticSrv = true;
	desc.staticUav = true;
	desc.lifeSpan = APP;
	const HTexture texture = CreateEmptyTexture(desc);
	CreateRenderTarget(name, texture);
	return texture;
}

HDepthBuffer RenderContext::CreateDepthBuffer()
{
	OutputDebugString(L"CreateDepthBuffer\n");

	return CreateDepthBuffer(windowContext.GetWidth(), windowContext.GetHeight(), "DB_Custom");
}

HDepthBuffer RenderContext::CreateDepthBuffer(UINT width, UINT height, const char* name)
{
	OutputDebugString(L"CreateDepthBuffer\n");

	CHAR textureName[32];
	snprintf(textureName, sizeof(textureName), "%s_Texture", name);
	HTexture depth = CreateDepthTexture(width, height, textureName);
	D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
	dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
	dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	dsvDesc.Texture2D.MipSlice = 0;
	deviceContext.GetDevice()->CreateDepthStencilView(
		textures[depth.Index()]->GetResource(),
		&dsvDesc,
		dsvHeap.Allocate(DescriptorHeap::HeapPartition::STATIC));

	depthBuffers.push_back(new DepthBuffer(width, height, depth.Index(), dsvHeap.Size(DescriptorHeap::HeapPartition::STATIC) - 1, name));

	return HDepthBuffer(depthBuffers.size() - 1);
}

void RenderContext::CreateRenderTargetFromBackBuffer(DeviceContext* deviceContext)
{
	OutputDebugString(L"CreateRenderTargetFromBackBuffer\n");
	
	// Create a RTV for each frame
	ID3D12Resource* backBuffer[2];
	for (UINT i = 0; i < FRAME_COUNT; i++)
	{
		// Here, we don't really create the underlying resource for the RTV
		// We just get the back buffer from the swap chain and create a RTV for it
		IDXGISwapChain* swapChain = deviceContext->GetSwapChain();
		ExitIfFailed(swapChain->GetBuffer(i, IID_PPV_ARGS(&backBuffer[i])));
		backBuffer[i]->SetName(L"Render Context Back Buffer");
		CHAR name[] = "BackBuffer";
		textures.push_back(new Texture(windowContext.GetWidth(), windowContext.GetHeight(), 1, backBuffer[i], &name[0], 0));

		deviceContext->GetDevice()->CreateRenderTargetView(backBuffer[i], nullptr, rtvHeap.Allocate(DescriptorHeap::HeapPartition::STATIC));
		renderTargets.push_back(new RenderTarget(windowContext.GetWidth(), windowContext.GetHeight(), textures.size() - 1,
			rtvHeap.Size(DescriptorHeap::HeapPartition::STATIC) - 1, "RT_BackBuffer", backBuffer[i]->GetDesc().Format));
		OutputDebugString(L"CreateRenderTargetFromBackBuffer succeeded\n");
	}
}

HRootSignature RenderContext::CreateRootSignature(RootSignatureBuilder& builder)
{
	OutputDebugString(L"CreateRootSignature\n");

	RootSignature* rootSig = new RootSignature();
	rootSig->Create(builder);

	rootSignatures.push_back(rootSig);
	OutputDebugString(L"CreateRootSignature succeeded\n");

	return HRootSignature(rootSignatures.size() - 1);
}

HShader RenderContext::CreateShader(LPCWSTR shaderFileName, LPCSTR entryPoint, LPCSTR shaderModel)
{
	OutputDebugString(L"CreateShaders\n");

	Shader* shader = new Shader();
	shader->Compile(shaderFileName, entryPoint, shaderModel);

	shaders.push_back(shader);
	OutputDebugString(L"CreateShaders succeeded\n");

	return HShader(shaders.size() - 1);
}

HPipelineState RenderContext::CreatePipelineState(DeviceContext* deviceContext, HRootSignature rootSignature, HShader vertexShader,
	HShader pixelShader, HInputLayout inputLayout, HRenderTarget renderTarget, bool depthReadOnly)
{
	OutputDebugString(L"CreatePipelineState\n");

	assert(inputLayout.IsValid() && "InputLayout is not valid");
	assert(rootSignature.IsValid() && "RootSignature is not valid");

	//D3D12_GRAPHICS_PIPELINE_STATE_DESC psoDesc = {};
	//psoDesc.InputLayout = inputLayouts[inputLayout.Index()]->GetInputLayoutDesc();
	//psoDesc.pRootSignature = rootSignatures[rootSignature.Index()];
	//psoDesc.VS = CD3DX12_SHADER_BYTECODE(shaders[vertexShader.Index()]->GetBlob());
	//psoDesc.PS = CD3DX12_SHADER_BYTECODE(shaders[pixelShader.Index()]->GetBlob());
	//psoDesc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
	//psoDesc.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
	//psoDesc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
	//psoDesc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
	//psoDesc.SampleMask = UINT_MAX;
	//psoDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	//psoDesc.NumRenderTargets = 1;
	//psoDesc.RTVFormats[0] = GetRenderTarget(renderTarget)->GetFormat();
	//psoDesc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
	//psoDesc.SampleDesc.Count = 1;
	//
	//ID3D12PipelineState* pipelineState;
	//HRESULT hr = deviceContext->GetDevice()->CreateGraphicsPipelineState(&psoDesc, IID_PPV_ARGS(&pipelineState));
	//DX_TRY(hr, "CreateGraphicsPipelineState", "Did you forget to update your root signature or input layout?");
	//pipelineState->SetName(L"Render Context Pipeline State");

	PipelineState* pipelineState = new PipelineState();
	pipelineState->Create(inputLayouts[inputLayout.Index()]->GetInputLayoutDesc(),
		rootSignatures[rootSignature.Index()]->GetRootSignature(),
		CD3DX12_SHADER_BYTECODE(shaders[vertexShader.Index()]->GetBlob()),
		CD3DX12_SHADER_BYTECODE(shaders[pixelShader.Index()]->GetBlob()),
		GetRenderTarget(renderTarget)->GetFormat(),
		depthReadOnly);

	pipelineStates.push_back(pipelineState);

	OutputDebugString(L"CreatePipelineState succeeded\n");
	return HPipelineState(pipelineStates.size() - 1);
}

HPipelineState RenderContext::CreateDepthOnlyPipelineState(DeviceContext* deviceContext, HRootSignature rootSignature,
	HShader vertexShader, HInputLayout inputLayout)
{
	OutputDebugString(L"CreateDepthOnlyPipelineState\n");

	assert(inputLayout.IsValid() && "InputLayout is not valid");
	assert(rootSignature.IsValid() && "RootSignature is not valid");

	PipelineState* pipelineState = new PipelineState();
	pipelineState->CreateDepthOnly(inputLayouts[inputLayout.Index()]->GetInputLayoutDesc(),
		rootSignatures[rootSignature.Index()]->GetRootSignature(),
		CD3DX12_SHADER_BYTECODE(shaders[vertexShader.Index()]->GetBlob()));

	pipelineStates.push_back(pipelineState);

	OutputDebugString(L"CreateDepthOnlyPipelineState succeeded\n");
	return HPipelineState(pipelineStates.size() - 1);
}

HPipelineState RenderContext::CreatePipelineState(DeviceContext* deviceContext, HRootSignature rootSignature, HShader computeShader)
{
	OutputDebugString(L"CreateComputePipelineState\n");

	assert(rootSignature.IsValid() && "RootSignature is not valid");

	PipelineState* pipelineState = new PipelineState();
	pipelineState->Create(rootSignatures[rootSignature.Index()]->GetRootSignature(),
		CD3DX12_SHADER_BYTECODE(shaders[computeShader.Index()]->GetBlob()));

	pipelineStates.push_back(pipelineState);

	OutputDebugString(L"CreatePipelineState succeeded\n");
	return HPipelineState(pipelineStates.size() - 1);
}

HInputLayout RenderContext::CreateInputLayout()
{
	OutputDebugString(L"CreateInputLayout\n");
	inputLayouts.push_back(new InputLayout());
	return HInputLayout(inputLayouts.size() - 1);
}

HVertexBuffer RenderContext::CreateVertexBuffer(const VertexBufferCreateDesc& desc, FLOAT* meshData)
{
	ZoneScoped;
	using DirectX::SimpleMath::Vector3;

	OutputDebugString(L"CreateVertexBuffer\n");
	
	// Each vertex is: 4xFLOAT for position + 4xFLOAT for color
	const UINT vbSizeInBytes = desc.numOfVertices * desc.numOfFloatsPerVertex * sizeof(float);

	// The buffer lives in GPU memory (default heap). Upload heaps are read over
	// PCIe on every draw, which made large scenes GPU bound. The data goes
	// through a staging buffer; FlushUploads submits the copies. Buffers start
	// in COMMON and are promoted to COPY_DEST and then to a vertex buffer
	// state implicitly, so no barriers are needed.
	auto resourceDesc = CD3DX12_RESOURCE_DESC::Buffer(vbSizeInBytes);
	const D3D12_RESOURCE_STATES initResourceState = D3D12_RESOURCE_STATE_COMMON;
	ID3D12Resource* vertexBuffer;
	D3D12_HEAP_FLAGS heapFlags = D3D12_HEAP_FLAG_NONE;
	deviceContext.CreateGpuResource(heapFlags, &resourceDesc, initResourceState, IID_PPV_ARGS(&vertexBuffer));

	CHAR tempName[64];
	snprintf(tempName, sizeof(tempName), "VB_%s", desc.name);
	WCHAR wName[64];
	size_t numOfCharsConverted;;
	mbstowcs_s(&numOfCharsConverted, wName, tempName, 32);
	vertexBuffer->SetName(wName);

	Vector3 localMin(FLT_MAX, FLT_MAX, FLT_MAX);
	Vector3 localMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	if (meshData != nullptr && desc.numOfFloatsPerVertex >= 3)
	{
		// Plain floats instead of Vector3::Min/Max: this runs per vertex and the
		// Editor build is unoptimized.
		float minX = FLT_MAX, minY = FLT_MAX, minZ = FLT_MAX;
		float maxX = -FLT_MAX, maxY = -FLT_MAX, maxZ = -FLT_MAX;
		const FLOAT* vertex = meshData;
		for (UINT vertexIndex = 0; vertexIndex < desc.numOfVertices; ++vertexIndex)
		{
			minX = vertex[0] < minX ? vertex[0] : minX;
			minY = vertex[1] < minY ? vertex[1] : minY;
			minZ = vertex[2] < minZ ? vertex[2] : minZ;
			maxX = vertex[0] > maxX ? vertex[0] : maxX;
			maxY = vertex[1] > maxY ? vertex[1] : maxY;
			maxZ = vertex[2] > maxZ ? vertex[2] : maxZ;
			vertex += desc.numOfFloatsPerVertex;
		}
		localMin = Vector3(minX, minY, minZ);
		localMax = Vector3(maxX, maxY, maxZ);
	}
	else
	{
		localMin = Vector3(-1.0f, -1.0f, -1.0f);
		localMax = Vector3(1.0f, 1.0f, 1.0f);
	}

	vertexBuffers.push_back(new VertexBuffer(vertexBuffer, vbSizeInBytes, desc.numOfVertices, tempName, localMin, localMax));
	
	const auto index = vertexBuffers.size() - 1;
	StageBufferUpload(vertexBuffer, meshData, vbSizeInBytes);

	return HVertexBuffer(index);
}

void RenderContext::StageBufferUpload(ID3D12Resource* destination, const void* data, UINT64 size)
{
	if (size == 0)
	{
		return;
	}

	// Copies may start at any offset; 256 keeps them friendly to every driver.
	const UINT64 alignedSize = (size + 255) & ~UINT64(255);
	if (stagingOffset + alignedSize > stagingCapacity)
	{
		FlushUploads(alignedSize > stagingCapacity);
	}
	if (!stagingBuffer)
	{
		stagingCapacity = (std::max)(StagingBufferSize, alignedSize);
		auto stagingDesc = CD3DX12_RESOURCE_DESC::Buffer(stagingCapacity);
		deviceContext.CreateUploadResource(D3D12_HEAP_FLAG_NONE, &stagingDesc, D3D12_RESOURCE_STATE_GENERIC_READ, IID_PPV_ARGS(&stagingBuffer));
		stagingBuffer->SetName(L"VertexStagingBuffer");
		CD3DX12_RANGE readRange(0, 0); // never read on the CPU
		ExitIfFailed(stagingBuffer->Map(0, &readRange, reinterpret_cast<void**>(&stagingData)));
	}
	if (!uploadPending)
	{
		if (!uploadCommandList.IsValid())
		{
			uploadCommandList = CreateCommandList();
		}
		ResetCommandList(uploadCommandList);
		uploadPending = true;
	}

	memcpy(stagingData + stagingOffset, data, static_cast<size_t>(size));
	commandLists[uploadCommandList.Index()]->GetCommandList()->CopyBufferRegion(destination, 0, stagingBuffer, stagingOffset, size);
	stagingOffset += alignedSize;
}

void RenderContext::FlushUploads(bool releaseStaging)
{
	if (uploadPending)
	{
		ZoneScoped;
		CloseCommandList(uploadCommandList);
		ExecuteCommandList(uploadCommandList);
		deviceContext.Flush();
		uploadPending = false;
	}
	stagingOffset = 0;
	if (releaseStaging && stagingBuffer)
	{
		stagingBuffer->Unmap(0, nullptr);
		stagingBuffer->Release();
		stagingBuffer = nullptr;
		stagingData = nullptr;
		stagingCapacity = 0;
	}
}

HVertexBuffer RenderContext::GenerateColors(float* data, size_t size, UINT numOfTriangles, const CHAR* name)
{
	ZoneScoped;
#define COLOR_1 153.0f / 255.0f, 202.0f / 255.0f, 34.0f / 255.0f, 1.0f
#define COLOR_2 160.0f / 255.0f, 210.0f / 255.0f, 31.0f / 255.0f, 1.0f
#define COLOR_3 173.0f / 255.0f, 223.0f / 255.0f, 44.0f / 255.0f, 1.0f

#define COLOR_4 161.0f / 255.0f, 92.0f / 255.0f, 208.0f / 255.0f, 1.0f
#define COLOR_5 166.0f / 255.0f, 96.0f / 255.0f, 213.0f / 255.0f, 1.0f
#define COLOR_6 179.0f / 255.0f, 110.0f / 255.0f, 227.0f / 255.0f, 1.0f

#define COLOR_7 191.0f / 255.0f, 111.0f / 255.0f, 29.0f / 255.0f, 1.0f
#define COLOR_8 202.0f / 255.0f, 122.0f / 255.0f, 37.0f / 255.0f, 1.0f
#define COLOR_9 225.0f / 255.0f, 152.0f / 255.0f, 58.0f / 255.0f, 1.0f

#define COLOR_10 17.0f / 255.0f, 85.0f / 255.0f, 60.0f / 255.0f, 1.0f
#define COLOR_11 39.0f / 255.0f, 112.0f / 255.0f, 85.0f / 255.0f, 1.0f
#define COLOR_12 85.0f / 255.0f, 154.0f / 255.0f, 119.0f / 255.0f, 1.0f

#define COLOR_13 86.0f / 255.0f, 126.0f / 255.0f, 145.0f / 255.0f, 1.0f
#define COLOR_14 112.0f / 255.0f, 153.0f / 255.0f, 172.0f / 255.0f, 1.0f
#define COLOR_15 138.0f / 255.0f, 180.0f / 255.0f, 200.0f / 255.0f, 1.0f

#define COLOR_16 162.0f / 255.0f, 208.0f / 255.0f, 181.0f / 255.0f, 1.0f
#define COLOR_17 170.0f / 255.0f, 214.0f / 255.0f, 188.0f / 255.0f, 1.0f
#define COLOR_18 179.0f / 255.0f, 220.0f / 255.0f, 195.0f / 255.0f, 1.0f

#define COLOR_19 24.0f / 255.0f, 207.0f / 255.0f, 45.0f / 255.0f, 1.0f
#define COLOR_20 37.0f / 255.0f, 219.0f / 255.0f, 55.0f / 255.0f, 1.0f
#define COLOR_21 51.0f / 255.0f, 231.0f / 255.0f, 66.0f / 255.0f, 1.0f

#define COLOR_22 199.0f / 255.0f, 53.0f / 255.0f, 52.0f / 255.0f, 1.0f
#define COLOR_23 208.0f / 255.0f, 64.0f / 255.0f, 62.0f / 255.0f, 1.0f
#define COLOR_24 218.0f / 255.0f, 75.0f / 255.0f, 73.0f / 255.0f, 1.0f

	// We need a buffer of the same size as the original mesh
	std::vector<float> meshPositionAndColor(size);
	float color[] = { COLOR_1, COLOR_2, COLOR_3,
		COLOR_4, COLOR_5, COLOR_6,
		COLOR_7, COLOR_8, COLOR_9,
		COLOR_10, COLOR_11, COLOR_12,
		COLOR_13, COLOR_14, COLOR_15,
		COLOR_16, COLOR_17, COLOR_18,
		COLOR_19, COLOR_20, COLOR_21,
		COLOR_22, COLOR_23, COLOR_24
	};
	// Currently we handle seven colors, each color has 12 "elements" (three positions of four floats)
	size_t colorOffset = (meshes.size() % 8) * 12;
	// Every vertex of a triangle gets one of the three shades of the mesh color
	float* destination = meshPositionAndColor.data();
	for (size_t i = 0; i < size; i += 4)
	{
		const size_t colorIndex = (i / 12) % 3;
		memcpy(destination + i, &color[(colorIndex * 4) + colorOffset], 4 * sizeof(FLOAT));
	}

	CHAR tempName[64];
	snprintf(tempName, sizeof(tempName), "COLOR_%s", name);

	VertexBufferCreateDesc desc;
	desc.numOfVertices = numOfTriangles * 3;
	desc.numOfFloatsPerVertex = 4;
	desc.name = tempName;
	HVertexBuffer vertexBuffer = CreateVertexBuffer(desc, meshPositionAndColor.data());

	return vertexBuffer;
}

HTexture RenderContext::CreateTextureResource(const TextureCreateDesc& textureDesc)
{
	OutputDebugString(L"CreateTextureResource\n");

	D3D12_RESOURCE_FLAGS resourceFlags = D3D12_RESOURCE_FLAG_NONE;
	if (textureDesc.createUav)
	{
		resourceFlags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
	}
	if (textureDesc.createRtv)
	{
		resourceFlags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
	}
	if (textureDesc.createDsv)
	{
		resourceFlags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
	}

	const UINT mipLevels = textureDesc.mipLevels > 0 ? textureDesc.mipLevels : 1;
	CD3DX12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Tex2D(
		textureDesc.format,
		textureDesc.width,
		textureDesc.height,
		1,
		mipLevels,
		1,
		0,
		resourceFlags);

	ID3D12Resource* resource = nullptr;
	deviceContext.CreateGpuResource(textureDesc.heapFlags, &desc, textureDesc.initialState, IID_PPV_ARGS(&resource));

	size_t textureHandleIndex = textures.size();
	size_t srvDescriptorIndex = 0;
	if (textureDesc.createSrv)
	{
		const DXGI_FORMAT srvFormat = textureDesc.srvFormat == DXGI_FORMAT_UNKNOWN ? textureDesc.format : textureDesc.srvFormat;
		srvDescriptorIndex = CreateShaderResourceView(resource, srvFormat, textureDesc.staticSrv, mipLevels);
	}
	
	CHAR tempName[32];
	strncpy_s(tempName, textureDesc.name ? textureDesc.name : "Texture", _TRUNCATE);
	WCHAR wName[32];
	size_t numOfCharsConverted;;
	mbstowcs_s(&numOfCharsConverted, wName, tempName, 32);
	resource->SetName(wName);
	textures.push_back(new Texture(
		textureDesc.width,
		textureDesc.height,
		mipLevels,
		resource,
		&tempName[0],
		srvDescriptorIndex,
		textureDesc.initialState,
		textureDesc.lifeSpan));

	if (textureDesc.srgbSrvFormat != DXGI_FORMAT_UNKNOWN)
	{
		const size_t srgbDescriptorIndex = CreateShaderResourceView(
			resource,
			textureDesc.srgbSrvFormat,
			textureDesc.staticSrv,
			mipLevels);
		textures[textureHandleIndex]->SetSrgbSrvDescriptorIndex(srgbDescriptorIndex);
	}

	if (textureDesc.createUav)
	{
		size_t uavDescHandleOffset = CreateUnorderedAccessView(resource, textureDesc.format, textureDesc.staticUav);
		textures[textureHandleIndex]->SetUavDescriptorIndex(uavDescHandleOffset);
	}

	return HTexture(textureHandleIndex);
}

HTexture RenderContext::CreateEmptyTexture(TextureCreateDesc desc)
{
	OutputDebugString(L"CreateEmptyTexture\n");

	return CreateTextureResource(desc);
}

HTexture RenderContext::CreateDepthTexture(UINT width, UINT height, const CHAR* name)
{
	OutputDebugString(L"CreateDepthTexture\n");

	TextureCreateDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = DXGI_FORMAT_R32_TYPELESS;
	desc.srvFormat = DXGI_FORMAT_R32_FLOAT;
	desc.name = name;
	desc.createDsv = true;
	desc.initialState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
	desc.staticSrv = true;
	desc.lifeSpan = APP;

	return CreateTextureResource(desc);
}

HTexture RenderContext::CreateRenderTargetTexture(UINT width, UINT height, const CHAR* name, DXGI_FORMAT format)
{
	OutputDebugString(L"CreateRenderTargetTexture\n");

	TextureCreateDesc desc;
	desc.width = width;
	desc.height = height;
	desc.format = format;
	desc.name = name;
	desc.createRtv = true;
	desc.initialState = D3D12_RESOURCE_STATE_RENDER_TARGET;
	desc.staticSrv = true;
	desc.lifeSpan = APP;

	return CreateTextureResource(desc);
}

void RenderContext::CopyTexture(HCommandList commandList, HTexture source, HTexture destination)
{
	D3D12_TEXTURE_COPY_LOCATION destLocation = {};
	destLocation.pResource = textures[destination.Index()]->GetResource();
	destLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	destLocation.SubresourceIndex = 0;

	D3D12_TEXTURE_COPY_LOCATION srcLocation = {};
	srcLocation.pResource = textures[source.Index()]->GetResource();
	srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	srcLocation.SubresourceIndex = 0;
	commandLists[commandList.Index()]->GetCommandList()->CopyTextureRegion(&destLocation, 0, 0, 0, &srcLocation, nullptr);
}

void RenderContext::CopyTextureClamped(HCommandList commandList, HTexture source, HTexture destination)
{
	// Like CopyTexture, but clamps the copied region to the smaller of the two
	// textures so differently sized textures can be copied without tripping the
	// debug layer. The region is copied to the top-left corner of the destination.
	const D3D12_RESOURCE_DESC srcDesc = textures[source.Index()]->GetResource()->GetDesc();
	const D3D12_RESOURCE_DESC dstDesc = textures[destination.Index()]->GetResource()->GetDesc();

	D3D12_TEXTURE_COPY_LOCATION destLocation = {};
	destLocation.pResource = textures[destination.Index()]->GetResource();
	destLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	destLocation.SubresourceIndex = 0;

	D3D12_TEXTURE_COPY_LOCATION srcLocation = {};
	srcLocation.pResource = textures[source.Index()]->GetResource();
	srcLocation.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	srcLocation.SubresourceIndex = 0;

	D3D12_BOX srcBox = {};
	srcBox.left = 0;
	srcBox.top = 0;
	srcBox.front = 0;
	srcBox.right = static_cast<UINT>(srcDesc.Width < dstDesc.Width ? srcDesc.Width : dstDesc.Width);
	srcBox.bottom = srcDesc.Height < dstDesc.Height ? srcDesc.Height : dstDesc.Height;
	srcBox.back = 1;

	commandLists[commandList.Index()]->GetCommandList()->CopyTextureRegion(&destLocation, 0, 0, 0, &srcLocation, &srcBox);
}

HBuffer RenderContext::CreateTextureUploadBuffer(HTexture textureHandle, UINT64 uploadBufferSize)
{
	OutputDebugString(L"CreateTextureUploadBuffer\n");

	auto texture = textures[textureHandle.Index()]->GetResource();
	auto textureDesc = texture->GetDesc();

	D3D12_RESOURCE_DESC desc = CD3DX12_RESOURCE_DESC::Buffer(uploadBufferSize);
	D3D12_RESOURCE_STATES initResourceState = D3D12_RESOURCE_STATE_GENERIC_READ;
	D3D12_HEAP_FLAGS heapFlags = D3D12_HEAP_FLAG_NONE;
	
	ID3D12Resource* textureUploadBuffer;
	deviceContext.CreateUploadResource(heapFlags, &desc, initResourceState, IID_PPV_ARGS(&textureUploadBuffer));

	CHAR name[] = "TextureUploadBuffer";
	buffers.push_back(new Buffer(textureUploadBuffer, name, BufferKind::TextureUpload,
		static_cast<UINT>(uploadBufferSize), nullptr, Buffer::InvalidDescriptorIndex,
		D3D12_RESOURCE_STATE_GENERIC_READ));

	return HBuffer(buffers.size() - 1);
}

std::vector<uint8_t> RenderContext::ReadbackBufferData(HBuffer handle, size_t size)
{
	Buffer* buffer = buffers[handle.Index()];
	void* mappedData = nullptr;
	D3D12_RANGE readRange = { 0, size };
	HRESULT hr = buffer->GetResource()->Map(0, &readRange, &mappedData);

	std::vector<uint8_t> data;
	if (SUCCEEDED(hr))
	{
		data.resize(size);
		memcpy(data.data(), mappedData, size);
		D3D12_RANGE writtenRange = { 0, 0 };
		buffer->GetResource()->Unmap(0, &writtenRange);
	}

	return data;
}

void RenderContext::CopyBufferToTexture(HCommandList commandList, HBuffer buffer, HTexture texture, D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout, UINT subresourceIndex)
{
	OutputDebugString(L"CopyBufferToTexture\n");
	
	auto gpuTexture = textures[texture.Index()]->GetResource();
	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = gpuTexture;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = subresourceIndex;

	auto uploadBuffer = buffers[buffer.Index()]->GetResource();
	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = uploadBuffer;
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = layout;

	commandLists[commandList.Index()]->GetCommandList()->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

}

void RenderContext::CopyTextureToBuffer(HCommandList commandList, HTexture texture, HBuffer buffer, LONG mouseX, LONG mouseY)
{
	auto readbackBuffer = buffers[buffer.Index()]->GetResource();
	D3D12_TEXTURE_COPY_LOCATION dst = {};
	dst.pResource = readbackBuffer;
	dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	dst.PlacedFootprint.Offset = 0;
	dst.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R32_UINT; // Match your texture format
	dst.PlacedFootprint.Footprint.Width = 1;
	dst.PlacedFootprint.Footprint.Height = 1;
	dst.PlacedFootprint.Footprint.Depth = 1;
	dst.PlacedFootprint.Footprint.RowPitch = 4; // 1 texel � 4 bytes (R32_UINT)

	auto sourceTexture = textures[texture.Index()]->GetResource();
	D3D12_TEXTURE_COPY_LOCATION src = {};
	src.pResource = sourceTexture;
	src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	src.SubresourceIndex = 0;

	D3D12_BOX srcBox = {};
	srcBox.left = mouseX;
	srcBox.top = mouseY;
	srcBox.front = 0;
	srcBox.right = mouseX + 1;
	srcBox.bottom = mouseY + 1;
	srcBox.back = 1;

	commandLists[commandList.Index()]->GetCommandList()->CopyTextureRegion(&dst, 0, 0, 0, &src, &srcBox);
}

void RenderContext::CreateDefaultSamplers()
{
	D3D12_SAMPLER_DESC samplerDesc = {};
	samplerDesc.Filter = D3D12_FILTER_ANISOTROPIC;
	samplerDesc.MaxAnisotropy = 16;
	samplerDesc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplerDesc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplerDesc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	samplerDesc.MinLOD = 0.0f;
	samplerDesc.MaxLOD = D3D12_FLOAT32_MAX;
	samplerDesc.MipLODBias = 0.0f;
	samplerDesc.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
	samplerDesc.BorderColor[0] = 0.0f;
	samplerDesc.BorderColor[1] = 0.0f;
	samplerDesc.BorderColor[2] = 0.0f;
	samplerDesc.BorderColor[3] = 0.0f;

	deviceContext.GetDevice()->CreateSampler(&samplerDesc, samplerHeap.Allocate(DescriptorHeap::HeapPartition::STATIC));
}

HBuffer RenderContext::CreateReadbackBuffer()
{
	D3D12_HEAP_FLAGS flags = D3D12_HEAP_FLAG_NONE;
	UINT readbackBufferSize = 1024 * 1024 * 4; // 4 MB buffer size
	D3D12_RESOURCE_DESC readbackBufferDesc = CD3DX12_RESOURCE_DESC::Buffer(readbackBufferSize);
	ID3D12Resource* readbackBuffer;
	deviceContext.CreateReadbackResource(flags, &readbackBufferDesc, D3D12_RESOURCE_STATE_COPY_DEST, IID_PPV_ARGS(&readbackBuffer));

	CHAR name[] = "ReadbackBuffer";
	CHAR tempName[32];
	strcpy_s(tempName, name);
	WCHAR wName[32];
	size_t numOfCharsConverted;;
	mbstowcs_s(&numOfCharsConverted, wName, tempName, 32);
	readbackBuffer->SetName(wName);

	// The layout is not used for readback buffers, but we need to create it to match the Buffer constructor
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout = {};
	buffers.push_back(new Buffer(readbackBuffer, name, BufferKind::Readback,
		readbackBufferSize, nullptr, Buffer::InvalidDescriptorIndex,
		D3D12_RESOURCE_STATE_COPY_DEST));

	return HBuffer(buffers.size() - 1);
}

HMesh RenderContext::CreateMesh(HVertexBuffer position, HVertexBuffer color, HVertexBuffer texture, HVertexBuffer normals, const CHAR* name)
{
	OutputDebugString(L"CreateMesh\n");
	assert(position.IsValid() && "A mesh requires a position vertex buffer.");
	assert(position.Index() < vertexBuffers.size() && "Position vertex buffer handle is out of range.");

	auto createVBV = [&](HVertexBuffer handle, UINT stride) -> D3D12_VERTEX_BUFFER_VIEW
	{
		D3D12_VERTEX_BUFFER_VIEW vbv{};
		if (!handle.IsValid())
		{
			return vbv;
		}

		assert(handle.Index() < vertexBuffers.size() && "Vertex buffer handle is out of range.");
		auto& vb = vertexBuffers[handle.Index()];
		vbv.BufferLocation = vb->GetResource()->GetGPUVirtualAddress();
		vbv.StrideInBytes = stride;
		vbv.SizeInBytes = vb->GetSizeInBytes();
		return vbv;
	};

	D3D12_VERTEX_BUFFER_VIEW vbvPosition = createVBV(position, 4 * sizeof(float));
	D3D12_VERTEX_BUFFER_VIEW vbvColor = createVBV(color, 4 * sizeof(float));
	D3D12_VERTEX_BUFFER_VIEW vbvTexture = createVBV(texture, 2 * sizeof(float));
	D3D12_VERTEX_BUFFER_VIEW vbvNormalsTexture = createVBV(normals, 4 * sizeof(float));

	size_t vbPositionIndex = position.Index();
	UINT vertexCount = vertexBuffers[vbPositionIndex]->GetNumOfVertices();
	const auto localMin = vertexBuffers[vbPositionIndex]->GetLocalMin();
	const auto localMax = vertexBuffers[vbPositionIndex]->GetLocalMax();
	meshes.push_back(new Mesh(position, vbvPosition, color, vbvColor, texture, vbvTexture,
		normals, vbvNormalsTexture, vertexCount, localMin, localMax, name));

	return HMesh(meshes.size() - 1);
}

float RenderContext::GetSceneBoundsRadius() const
{
	if (meshes.empty())
	{
		return 0.0f;
	}

	using DirectX::SimpleMath::Vector3;
	Vector3 sceneMin(FLT_MAX, FLT_MAX, FLT_MAX);
	Vector3 sceneMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
	for (const Mesh* mesh : meshes)
	{
		sceneMin = Vector3::Min(sceneMin, mesh->GetLocalMin());
		sceneMax = Vector3::Max(sceneMax, mesh->GetLocalMax());
	}

	return (sceneMax - sceneMin).Length() * 0.5f;
}

HTexture RenderContext::CreateTexture(const TextureCreateDesc& desc, BYTE* data)
{
	ZoneScoped;
	OutputDebugString(L"CreateTexture\n");

	assert(desc.mipLevels > 0 && "Mip levels must be greater than 0");
	
	auto textureHandle = CreateEmptyTexture(desc);

	std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layout(desc.mipLevels);
	auto textureDesc = GetTexture(textureHandle)->GetResource()->GetDesc();
	UINT64 uploadBufferSize = deviceContext.GetCopyableFootprintsSize(textureDesc, layout);

	auto bufferHandle = CreateTextureUploadBuffer(textureHandle, uploadBufferSize);

	std::vector<UINT32> previousPixels;
	UINT previousWidth = 0;
	UINT previousHeight = 0;
	const bool isSrgb = desc.srgbSrvFormat == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
		|| desc.srvFormat == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

	// Fill every mip into the upload buffer first, then copy all of them with
	// a single command list. A command list per mip made texture creation
	// dominate the load time of scenes with hundreds of textures.
	for (int i = 0; i < desc.mipLevels; ++i)
	{
		auto width = layout[i].Footprint.Width;
		auto height = layout[i].Footprint.Height;
		std::vector<UINT32> pixels(width * height);
		{
		ZoneScopedN("Prepare mip pixels");
		if (data != nullptr)
		{
			if (i == 0)
			{
				PrepareTextureForUpload(pixels, width, height, data);
			}
			else
			{
				PrepareAndDonwsampleTexture(previousPixels, previousWidth, previousHeight, pixels, width, height, isSrgb);
			}
		}
		else
		{
			// Generate Texture For Upload
			GenerateTextureForUpload(pixels, i);
		}
		}

		{
		ZoneScopedN("Upload mip");
		UploadTextureToBuffer(pixels, width, height, bufferHandle, layout[i]);
		}

		previousPixels = std::move(pixels);
		previousWidth = width;
		previousHeight = height;
	}

	{
		ZoneScopedN("Copy mips to texture");
		auto uploadCommandList = CreateCommandList();
		ResetCommandList(uploadCommandList);
		TransitionTo(uploadCommandList, textureHandle, D3D12_RESOURCE_STATE_COPY_DEST);
		for (int i = 0; i < desc.mipLevels; ++i)
		{
			CopyBufferToTexture(uploadCommandList, bufferHandle, textureHandle, layout[i], i);
		}
		TransitionTo(uploadCommandList, textureHandle, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		CloseCommandList(uploadCommandList);
		ExecuteCommandList(uploadCommandList);
	}

	Texture* texture = textures[textureHandle.Index()];
	const UINT rawDescriptorIndex = static_cast<UINT>(texture->GetSrvDescriptorIndex());
	const UINT srgbDescriptorIndex = static_cast<UINT>(texture->GetColorSrvDescriptorIndex(true));
	materials.push_back(new Material(textureHandle, rawDescriptorIndex, srgbDescriptorIndex, desc.name));

	// BindTexture currently uses HTexture as a material-table handle. Return that
	// table index explicitly instead of relying on it matching a mesh index.
	return HTexture(materials.size() - 1);
}

void RenderContext::PrepareTextureForUpload(std::vector<UINT32>& pixels, unsigned int width, unsigned int height, BYTE* data)
{
	pixels.resize(static_cast<size_t>(width) * height);
	PackRgb8Mip(data, width * height, pixels.data());
}

void RenderContext::PrepareAndDonwsampleTexture(
	const std::vector<UINT32>& srcPixels,
	UINT srcWidth,
	UINT srcHeight,
	std::vector<UINT32>& dstPixels,
	UINT dstWidth,
	UINT dstHeight,
	bool isSrgb)
{
	dstPixels.resize(static_cast<size_t>(dstWidth) * dstHeight);
	DownsampleMip(srcPixels.data(), srcWidth, srcHeight, dstPixels.data(), dstWidth, dstHeight, isSrgb);
}

UINT RenderContext::CreateShaderResourceView(HTexture& textureHandle)
{
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = 1;

	auto descriptorHandle = cbvSrvUavHeap.Allocate(DescriptorHeap::HeapPartition::DYNAMIC);
	auto offset = cbvSrvUavHeap.Size(DescriptorHeap::HeapPartition::DYNAMIC) - 1;

	deviceContext.GetDevice()->CreateShaderResourceView(
		textures[textureHandle.Index()]->GetResource(),            // Your texture resource
		&srvDesc,
		descriptorHandle);

	return offset;
}

UINT RenderContext::CreateShaderResourceView(ID3D12Resource* resource, DXGI_FORMAT format, bool isStatic, UINT mipLevels)
{
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srvDesc.Format = format;
	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = mipLevels > 0 ? mipLevels : 1;

	auto heapType = isStatic ? DescriptorHeap::HeapPartition::STATIC : DescriptorHeap::HeapPartition::DYNAMIC;
	auto descriptorHandle = cbvSrvUavHeap.Allocate(heapType);
	auto offset = cbvSrvUavHeap.Size(heapType) - 1;

	deviceContext.GetDevice()->CreateShaderResourceView(
		resource,            // Your texture resource
		&srvDesc,
		descriptorHandle);

	return offset;
}

UINT RenderContext::CreateUnorderedAccessView(ID3D12Resource* resource, DXGI_FORMAT format, bool isStatic)
{
	D3D12_UNORDERED_ACCESS_VIEW_DESC uavDesc = {};
	uavDesc.Format = format;
	uavDesc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
	uavDesc.Texture2D.MipSlice = 0;

	auto heapType = isStatic ? DescriptorHeap::HeapPartition::STATIC : DescriptorHeap::HeapPartition::DYNAMIC;
	auto descriptorHandle = cbvSrvUavHeap.Allocate(heapType);
	auto offset = cbvSrvUavHeap.Size(heapType) - 1;

	deviceContext.GetDevice()->CreateUnorderedAccessView(
		resource,            // Your texture resource
		nullptr,	// Counter resource, whatever that is
		&uavDesc,
		descriptorHandle);

	return offset;
}

UINT RenderContext::CreateCamera(float aspectRatio, DirectX::SimpleMath::Vector3 position, DirectX::SimpleMath::Vector3 rotation)
{
	cameras.push_back(new Camera(aspectRatio, position, rotation));
	if (cameras.size() == 1)
	{
		activeCameraIndex = 0;
	}
	return static_cast<UINT>(cameras.size() - 1);
}

void RenderContext::UploadTextureToBuffer(const std::vector<UINT32>& pixels, unsigned int width, unsigned int height, HBuffer& bufferHandle, D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout)
{
	UINT8* mappedData = nullptr;
	auto uploadBuffer = buffers[bufferHandle.Index()]->GetResource();

	uploadBuffer->Map(0, nullptr, reinterpret_cast<void**>(&mappedData));

	for (UINT y = 0; y < height; ++y) {
		memcpy(mappedData + layout.Offset + y * layout.Footprint.RowPitch,
			&pixels[y * width],
			width * sizeof(UINT32));
	}

	uploadBuffer->Unmap(0, nullptr);
}

void RenderContext::GenerateTextureForUpload(std::vector<UINT32>& pixels, UINT mipIndex)
{
	static constexpr UINT32 mipColors[16] =
	{
		0xFFFF0000, // Red
		0xFF00FF00, // Green
		0xFF0000FF, // Blue
		0xFFFFFF00, // Yellow
		0xFFFF00FF, // Magenta
		0xFF00FFFF, // Cyan
		0xFFFF8000, // Orange
		0xFF8000FF, // Purple
		0xFF00FF80, // Spring green
		0xFF0080FF, // Azure
		0xFFFF0080, // Rose
		0xFF80FF00, // Lime
		0xFFFFFFFF, // White
		0xFFB0B0B0, // Light gray
		0xFF606060, // Dark gray
		0xFF000000  // Black
	};

	const UINT32 color = mipColors[mipIndex % 16];
	std::fill(pixels.begin(), pixels.end(), color);
}

void RenderContext::LoadTextureFromFile(const TextureCreateDesc& desc, HBuffer& bufferHandle)
{
}

HTexture RenderContext::GetTexture(HRenderTarget renderTarget)
{
	return HTexture(renderTargets[renderTarget.Index()]->GetTextureIndex());
}

HTexture RenderContext::GetTexture(HDepthBuffer depthBuffer)
{
	return HTexture(depthBuffers[depthBuffer.Index()]->GetTextureIndex());
}

HTexture RenderContext::GetTexture(const char* name)
{
	size_t index = 0;
	for (const auto& texture : textures)
	{
		if (strcmp(texture->GetName(), name) == 0)
		{
			return HTexture(index);
		}
		++index;
	}
	return HTexture();
}

void RenderContext::SetInlineConstantsRaw(HCommandList commandList,
	UINT num32BitValues,
	const void* data,
	UINT slot) const
{
	commandLists[commandList.Index()]->GetCommandList()
		->SetGraphicsRoot32BitConstants(slot, num32BitValues, data, 0);
}

void RenderContext::SetInlineConstantsUAV(HCommandList commandList, UINT numOfConstants, void* data, UINT slot)
{
	commandLists[commandList.Index()]->GetCommandList()->SetComputeRoot32BitConstants(slot, numOfConstants, data, 0);
}

void RenderContext::BindRenderTarget(HCommandList commandList, HRenderTarget renderTarget)
{
	auto rtvHandleIndex = renderTargets[renderTarget.Index()]->GetDescriptorIndex();
	auto rtvHandle = rtvHeap.Get(DescriptorHeap::HeapPartition::STATIC, rtvHandleIndex);
	auto viewport = renderTargets[renderTarget.Index()]->GetViewport();
	auto scissorRect = renderTargets[renderTarget.Index()]->GetScissorRect();
	commandLists[commandList.Index()]->GetCommandList()->OMSetRenderTargets(1, &rtvHandle, FALSE, nullptr);
	commandLists[commandList.Index()]->GetCommandList()->RSSetViewports(1, &viewport);
	commandLists[commandList.Index()]->GetCommandList()->RSSetScissorRects(1, &scissorRect);
}

void RenderContext::BindRenderTargetWithDepth(HCommandList commandList, HRenderTarget renderTarget, HDepthBuffer depthBuffer)
{
	auto rtvHandleIndex = renderTargets[renderTarget.Index()]->GetDescriptorIndex();
	auto rtvHandle = rtvHeap.Get(DescriptorHeap::HeapPartition::STATIC, rtvHandleIndex);
	auto dsvHandleIndex = depthBuffers[depthBuffer.Index()]->GetDescriptorIndex();
	auto dsvHandle = dsvHeap.Get(DescriptorHeap::HeapPartition::STATIC, dsvHandleIndex);
	auto viewport = renderTargets[renderTarget.Index()]->GetViewport();
	auto scissorRect = renderTargets[renderTarget.Index()]->GetScissorRect();
	commandLists[commandList.Index()]->GetCommandList()->OMSetRenderTargets(1, &rtvHandle, FALSE, &dsvHandle);
	commandLists[commandList.Index()]->GetCommandList()->RSSetViewports(1, &viewport);
	commandLists[commandList.Index()]->GetCommandList()->RSSetScissorRects(1, &scissorRect);
}

void RenderContext::BindDepthBuffer(HCommandList commandList, HDepthBuffer depthBuffer)
{
	auto dsvHandleIndex = depthBuffers[depthBuffer.Index()]->GetDescriptorIndex();
	auto dsvHandle = dsvHeap.Get(DescriptorHeap::HeapPartition::STATIC, dsvHandleIndex);
	D3D12_VIEWPORT viewport = {};
	viewport.TopLeftX = 0.0f;
	viewport.TopLeftY = 0.0f;
	viewport.Width = static_cast<float>(depthBuffers[depthBuffer.Index()]->GetWidth());
	viewport.Height = static_cast<float>(depthBuffers[depthBuffer.Index()]->GetHeight());
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	D3D12_RECT scissorRect = {};
	scissorRect.left = 0;
	scissorRect.top = 0;
	scissorRect.right = static_cast<LONG>(depthBuffers[depthBuffer.Index()]->GetWidth());
	scissorRect.bottom = static_cast<LONG>(depthBuffers[depthBuffer.Index()]->GetHeight());
	commandLists[commandList.Index()]->GetCommandList()->OMSetRenderTargets(0, nullptr, FALSE, &dsvHandle);
	commandLists[commandList.Index()]->GetCommandList()->RSSetViewports(1, &viewport);
	commandLists[commandList.Index()]->GetCommandList()->RSSetScissorRects(1, &scissorRect);
}

void RenderContext::BindTexture(HCommandList commandList, HTexture texture, UINT slot)
{
	assert(texture.IsValid() && "Invalid material handle.");
	assert(texture.Index() < materials.size() && "Material handle is out of range.");
	CD3DX12_GPU_DESCRIPTOR_HANDLE textureHandle(cbvSrvUavHeap.GetHeap()->GetGPUDescriptorHandleForHeapStart(),
		materials[texture.Index()]->GetHandleOffset(linearColorEnabled), cbvSrvUavHeap.GetDescriptorSize());

	commandLists[commandList.Index()]->GetCommandList()->SetGraphicsRootDescriptorTable(slot + 1, samplerHeap.GetHeap()->GetGPUDescriptorHandleForHeapStart());
	commandLists[commandList.Index()]->GetCommandList()->SetGraphicsRootDescriptorTable(slot, textureHandle);
}

void RenderContext::BindTextureSRV(HCommandList commandList, HTexture texture, UINT slot)
{
	CD3DX12_GPU_DESCRIPTOR_HANDLE textureHandle(cbvSrvUavHeap.GetHeap()->GetGPUDescriptorHandleForHeapStart(),
		textures[texture.Index()]->GetSrvDescriptorIndex(), cbvSrvUavHeap.GetDescriptorSize());

	commandLists[commandList.Index()]->GetCommandList()->SetGraphicsRootDescriptorTable(slot, textureHandle);
}

void RenderContext::BindTextureOnlyUAV(HCommandList commandList, HTexture texture, UINT slot)
{
	CD3DX12_GPU_DESCRIPTOR_HANDLE textureHandle(cbvSrvUavHeap.GetHeap()->GetGPUDescriptorHandleForHeapStart(),
		textures[texture.Index()]->GetUavDescriptorIndex(), cbvSrvUavHeap.GetDescriptorSize());

	commandLists[commandList.Index()]->GetCommandList()->SetComputeRootDescriptorTable(slot, textureHandle);
}

void RenderContext::BindTextureOnlySRV(HCommandList commandList, HTexture texture, UINT slot)
{
	CD3DX12_GPU_DESCRIPTOR_HANDLE textureHandle(cbvSrvUavHeap.GetHeap()->GetGPUDescriptorHandleForHeapStart(),
		textures[texture.Index()]->GetSrvDescriptorIndex(), cbvSrvUavHeap.GetDescriptorSize());

	commandLists[commandList.Index()]->GetCommandList()->SetComputeRootDescriptorTable(slot, textureHandle);
}

void RenderContext::BindGeometry(HCommandList commandList, HMesh mesh)
{
	assert(mesh.IsValid() && "Invalid mesh handle.");
	assert(mesh.Index() < meshes.size() && "Mesh handle is out of range.");
	auto theMesh = meshes[mesh.Index()];
	assert(theMesh->HasPosition());

	auto d3dCommandList = commandLists[commandList.Index()]->GetCommandList();
	d3dCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	auto positionView = theMesh->GetPositionVertexBufferView();
	d3dCommandList->IASetVertexBuffers(0, 1, &positionView);

	if (theMesh->HasColor())
	{
		auto colorView = theMesh->GetColorVertexBufferView();
		d3dCommandList->IASetVertexBuffers(1, 1, &colorView);
	}

	if (theMesh->HasTexture())
	{
		auto textureView = theMesh->GetTextureVertexBufferView();
		d3dCommandList->IASetVertexBuffers(2, 1, &textureView);
	}

	if (theMesh->HasNormals())
	{
		auto normalsView = theMesh->GetNormalsVertexBufferView();
		d3dCommandList->IASetVertexBuffers(3, 1, &normalsView);
	}
}

void RenderContext::BindConstantBuffer(HCommandList commandList, HBuffer buffer, UINT slot)
{
	commandLists[commandList.Index()]->GetCommandList()->SetGraphicsRootConstantBufferView(
		slot, buffers[buffer.Index()]->GetResource()->GetGPUVirtualAddress());
}

void RenderContext::UpdateConstantBuffer(HBuffer buffer, const void* data, UINT sizeInBytes)
{
	Buffer* constantBuffer = buffers[buffer.Index()];
	assert(constantBuffer->GetKind() == BufferKind::Constant);
	assert(sizeInBytes <= constantBuffer->GetSizeInBytes());

	UINT8* mappedData = nullptr;
	CD3DX12_RANGE readRange(0, 0);
	ExitIfFailed(constantBuffer->GetResource()->Map(0, &readRange, reinterpret_cast<void**>(&mappedData)));
	memcpy(mappedData, data, sizeInBytes);
	constantBuffer->GetResource()->Unmap(0, nullptr);
}

void RenderContext::CleraRenderTarget(HCommandList commandList, HRenderTarget renderTarget)
{
	auto rtvHandleIndex = renderTargets[renderTarget.Index()]->GetDescriptorIndex();
	auto format = renderTargets[renderTarget.Index()]->GetFormat();
	auto rtvHandle = rtvHeap.Get(DescriptorHeap::HeapPartition::STATIC, rtvHandleIndex);

	if (format == DXGI_FORMAT_R8G8B8A8_UNORM)
	{
		float clearColor[] = { 1.000f, 0.980f, 0.900f, 1.0f };
		commandLists[commandList.Index()]->GetCommandList()->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
	}
	else if (format == DXGI_FORMAT_R32_UINT || format == DXGI_FORMAT_R32_FLOAT)
	{
		// Clear to zero for R32_UINT format
		float clearValue = 0.0f;
		commandLists[commandList.Index()]->GetCommandList()->ClearRenderTargetView(rtvHandle, &clearValue, 0, nullptr);
		return;
	}
	else if (format == DXGI_FORMAT_R16G16B16A16_FLOAT)
	{
		// Clear to zero: a zero-length normal means "no geometry here"
		float clearColor[] = { 0.0f, 0.0f, 0.0f, 0.0f };
		commandLists[commandList.Index()]->GetCommandList()->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);
	}
}

void RenderContext::ClearDepthBuffer(HCommandList commandList, HDepthBuffer depthBuffer)
{
	auto dsvHandleIndex = depthBuffers[depthBuffer.Index()]->GetDescriptorIndex();
	auto dsvHandle = dsvHeap.Get(DescriptorHeap::HeapPartition::STATIC, dsvHandleIndex);
	commandLists[commandList.Index()]->GetCommandList()->ClearDepthStencilView(dsvHandle, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
}

void RenderContext::ResetCommandList(HCommandList commandList, HPipelineState pipelineState)
{
	commandLists[commandList.Index()]->Reset(pipelineStates[pipelineState.Index()]->Get());
}

void RenderContext::ResetCommandList(HCommandList commandList)
{
	commandLists[commandList.Index()]->Reset(nullptr);
}

void RenderContext::CloseCommandList(HCommandList commandList)
{
	commandLists[commandList.Index()]->Close();
}

void RenderContext::SetupRenderPass(HCommandList commandList, HPipelineState pipelineState, HRootSignature rootSignature)
{
	auto pso = pipelineStates[pipelineState.Index()];
	assert(pso->IsValid());
	if(pso->IsGrpahics())
	{
		commandLists[commandList.Index()]->GetCommandList()->
			SetGraphicsRootSignature(rootSignatures[rootSignature.Index()]->GetRootSignature());
	}
	else if(pso->IsCompute())
	{
		commandLists[commandList.Index()]->GetCommandList()->
			SetComputeRootSignature(rootSignatures[rootSignature.Index()]->GetRootSignature());
	}
	commandLists[commandList.Index()]->GetCommandList()->SetPipelineState(pso->Get());
}

void RenderContext::SetDescriptorHeap(HCommandList commandList)
{
	ID3D12DescriptorHeap* heaps[] = { samplerHeap.GetHeap(), cbvSrvUavHeap.GetHeap() };
	commandLists[commandList.Index()]->GetCommandList()->SetDescriptorHeaps(_countof(heaps), heaps);
}

void RenderContext::SetDescriptorHeapCompute(HCommandList commandList)
{
	ID3D12DescriptorHeap* heaps[] = { cbvSrvUavHeap.GetHeap() };
	commandLists[commandList.Index()]->GetCommandList()->SetDescriptorHeaps(_countof(heaps), heaps);
}

void RenderContext::TransitionTo(HCommandList commandList, HTexture texture, D3D12_RESOURCE_STATES state)
{
	assert(texture.IsValid() && "Invalid texture handle.");
	assert(texture.Index() < textures.size() && "Texture handle index out of range.");

	if (textures[texture.Index()]->GetCurrentState() == state)
	{
		return;
	}

	D3D12_RESOURCE_BARRIER barrier;
	ZeroMemory(&barrier, sizeof(barrier));
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = textures[texture.Index()]->GetResource();
	barrier.Transition.StateBefore = textures[texture.Index()]->GetCurrentState();
	barrier.Transition.StateAfter = state;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	commandLists[commandList.Index()]->GetCommandList()->ResourceBarrier(1, &barrier);

	textures[texture.Index()]->SetCurrentState(state);
}

void RenderContext::TransitionBack(HCommandList commandList, HTexture texture)
{
	auto previousState = textures[texture.Index()]->GetPreviousState();
	TransitionTo(commandList, texture, previousState);
}

void RenderContext::TransitionTo(HCommandList commandList, HBuffer buffer, D3D12_RESOURCE_STATES state)
{
	if (buffers[buffer.Index()]->GetCurrentState() == state)
	{
		return;
	}

	D3D12_RESOURCE_BARRIER barrier;
	ZeroMemory(&barrier, sizeof(barrier));
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = buffers[buffer.Index()]->GetResource();
	barrier.Transition.StateBefore = buffers[buffer.Index()]->GetCurrentState();
	barrier.Transition.StateAfter = state;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	commandLists[commandList.Index()]->GetCommandList()->ResourceBarrier(1, &barrier);

	buffers[buffer.Index()]->SetCurrentState(state);
}

void RenderContext::TransitionBack(HCommandList commandList, HBuffer buffer)
{
	auto previousState = buffers[buffer.Index()]->GetPreviousState();
	TransitionTo(commandList, buffer, previousState);
}

void RenderContext::DrawMesh(HCommandList commandList, HMesh mesh)
{
	UINT vertexCount = meshes[mesh.Index()]->GetVertexCount();
	commandLists[commandList.Index()]->GetCommandList()->DrawInstanced(vertexCount, 1, 0, 0);
}

void RenderContext::Dispatch(HCommandList commandList, UINT threadGroupX, UINT threadGroupY, UINT threadGroupZ)
{
	commandLists[commandList.Index()]->GetCommandList()->Dispatch(threadGroupX, threadGroupY, threadGroupZ);
}

HBuffer RenderContext::CreateConstantBufferInternal(UINT bufferSizeInBytes)
{
	D3D12_HEAP_FLAGS flags = D3D12_HEAP_FLAG_NONE;
	D3D12_RESOURCE_DESC bufferDesc = CD3DX12_RESOURCE_DESC::Buffer(bufferSizeInBytes);
	ID3D12Resource* constantBuffer;
	deviceContext.CreateUploadResource(flags, &bufferDesc, D3D12_RESOURCE_STATE_GENERIC_READ, IID_PPV_ARGS(&constantBuffer));

	CHAR tempName[32];
	strcpy_s(tempName, "ConstantBuffer");
	WCHAR wName[32];
	size_t numOfCharsConverted;;
	mbstowcs_s(&numOfCharsConverted, wName, tempName, 32);
	constantBuffer->SetName(wName);

	// Here I need to create a CBV for this buffer and return the handle index, but I also need to store
	// the buffer in the RenderContext so I can update it later. This is a bit tricky, because I need to return both
	// the buffer handle and the descriptor handle index. For now, I'll just return the buffer handle and assume that
	// the caller will create the CBV and store the descriptor handle index somewhere else.
	// This is not ideal, but it will work for now.
	D3D12_CONSTANT_BUFFER_VIEW_DESC cbvDesc = {};
	cbvDesc.BufferLocation = constantBuffer->GetGPUVirtualAddress();
	cbvDesc.SizeInBytes = (bufferSizeInBytes + 255) & ~255; // CB size is required to be 256-byte aligned.
	deviceContext.GetDevice()->CreateConstantBufferView(&cbvDesc, cbvSrvUavHeap.Allocate(DescriptorHeap::HeapPartition::DYNAMIC));
	auto cbvDescriptorIndex = cbvSrvUavHeap.Size(DescriptorHeap::HeapPartition::DYNAMIC) - 1;

	// The layout is not used for readback buffers, but we need to create it to match the Buffer constructor
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout = {};
	buffers.push_back(new Buffer(constantBuffer, tempName, BufferKind::Constant,
		bufferSizeInBytes, nullptr, cbvDescriptorIndex, D3D12_RESOURCE_STATE_GENERIC_READ));
	return HBuffer(buffers.size() - 1);
}

void RenderContext::ExecuteCommandList(HCommandList commandList)
{
	ID3D12CommandList* ppCommandLists[] = { commandLists[commandList.Index()]->GetCommandList()};
	deviceContext.GetCommandQueue()->ExecuteCommandLists(_countof(ppCommandLists), ppCommandLists);
}

HCommandList RenderContext::CreateCommandList()
{
	size_t index = commandLists.size();
	commandLists.push_back(new CommandList());
	commandLists[index]->Create();

	return HCommandList(index);
}
