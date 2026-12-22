#pragma once

#include <vector>
#include "../bind/DescriptorHeap.h" // It includes d3d12.h
#include "../asset/Handle.h"
#include "RenderItem.h"
#include "../bind/CommandList.h"
#include "../core/Texture.h"
#include "ColorPipeline.h"

#pragma comment(lib, "D3DCompiler.lib")

class DeviceContext;
class RenderTarget;
class DepthBuffer;
class Buffer;
class VertexBuffer;
class Mesh;
class Material;
class InputLayout;
class Shader;
class Camera;
class RootSignatureBuilder;

enum RenderTargetFormat
{
	RGB8_UNORM,
	R32G32_UINT,
	R32_UINT,
	RGBA16_FLOAT
};

struct SunlightConstants
{
	float lightDirection[4] = { -0.4f, -1.0f, -0.3f, 0.0f };
	float lightColor[4] = { 1.0f, 0.98f, 0.92f, 0.0f };
	float ambientStrength = 0.2f;
	float diffuseStrength = 1.0f;
	float shadowBias = 0.001f;
	float shadowSlopeBias = 0.002f;
};

struct DebugSettings
{
	float forceMipLevel = 0.0f;
	int mipMode = 0;
	float shaderMipBias = 0.0f;
	int visualizeSelectedMip = 0;
	float mipVisualizationStrength = 0.75f;
	float debugSettingsPadding[3] = {};
};

struct SunlightViewProjection
{
	DirectX::SimpleMath::Matrix viewProjection = DirectX::SimpleMath::Matrix::Identity;
};

// Shared by SsaoPass (owns the UI), SsaoBlurPass and ForwardPass
struct SsaoSettings
{
	bool enabled = true;
	bool blur = true;
	bool showVisibility = false;
	float radiusPercent = 4.0f; // of the scene radius, so one default fits a chess board and a courtyard
	float biasPercent = 2.0f;   // of the AO radius
	float power = 1.5f;         // applied in Forward; 1 = visibility exactly as measured
	// Worked out by SsaoPass::Update every frame
	bool active = false;
	float radius = 0.0f; // scene units
};

struct TextureCreateDesc
{
public:
	UINT width = 1;
	UINT height = 1;
	UINT mipLevels = 1;
	DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;
	DXGI_FORMAT srvFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT srgbSrvFormat = DXGI_FORMAT_UNKNOWN;
	const CHAR* name = "UNNAMED_TEXTURE";

	D3D12_HEAP_FLAGS heapFlags = D3D12_HEAP_FLAG_NONE;
	D3D12_RESOURCE_STATES initialState = D3D12_RESOURCE_STATE_COMMON;

	bool createSrv = true;
	bool createUav = false;
	bool createRtv = false;
	bool createDsv = false;
	bool staticSrv = false;
	bool staticUav = false;

	TextuureLifeSpan lifeSpan = SCENE;

	void UseSingleMip()
	{
		mipLevels = 1;
	}

	void UseFullMipChain()
	{
		mipLevels = CalculateFullMipChainLevels();
	}
private:
	UINT CalculateFullMipChainLevels() const
	{
		UINT maxDimension = width > height ? width : height;
		maxDimension = maxDimension > 1 ? maxDimension : 1;

		UINT fullMipChainLevels = 1;
		while (maxDimension > 1)
		{
			maxDimension /= 2;
			++fullMipChainLevels;
		}

		return fullMipChainLevels;
	}
};

struct EditorViewport
{
	float x = 0, y = 0, width = 0, height = 0;
	bool pickable = false;
};

struct VertexBufferCreateDesc
{
	UINT numOfVertices = 0;
	UINT numOfFloatsPerVertex = 0;
	const CHAR* name = "UNNAMED_VERTEX_BUFFER";
};

class RenderContext
{
public:
	// --- Key Functionality ---
	HTexture CreateTexture(const TextureCreateDesc& desc, BYTE* data);
	HVertexBuffer CreateVertexBuffer(const VertexBufferCreateDesc& desc, FLOAT* meshData);
	// Vertex buffers live in GPU memory and are filled through a staging buffer.
	// Copies are batched; this submits them and waits. Call it before drawing
	// newly created buffers. releaseStaging frees the staging memory too.
	void FlushUploads(bool releaseStaging = false);
	// -------------------------
	RenderContext();
	const EditorViewport& GetEditorViewport() const { return editorViewport; }
	void SetEditorViewport(float x, float y, float width, float height, bool pickable)
	{
		editorViewport = { x, y, width, height, pickable };
	}
	~RenderContext();
	void CreateDescriptorHeap(DeviceContext* deviceContext);
	void CreateRenderTargetFromBackBuffer(DeviceContext* deviceContext);
	HRootSignature CreateRootSignature(RootSignatureBuilder& builder);
	HShader CreateShader(LPCWSTR shaderFileName, LPCSTR entryPoint, LPCSTR shaderModel);
	HPipelineState CreatePipelineState(DeviceContext* deviceContext, HRootSignature rootSignature, HShader vertexShader,
		HShader pixelShader, HInputLayout inputLayout, HRenderTarget renderTarget, bool depthReadOnly = false);
	HPipelineState CreateDepthOnlyPipelineState(DeviceContext* deviceContext, HRootSignature rootSignature,
		HShader vertexShader, HInputLayout inputLayout);
	HPipelineState CreatePipelineState(DeviceContext* deviceContext, HRootSignature rootSignature, HShader computeShader);
	HInputLayout CreateInputLayout();
	InputLayout* GetInputLayout(HInputLayout inputLayout) { return inputLayouts[inputLayout.Index()]; }
	void CreateIndexBuffer(DeviceContext* deviceContext);
	void CreateConstantBuffer(DeviceContext* deviceContext);
	void CreateSampler(DeviceContext* deviceContext);
	void CreateShader(DeviceContext* deviceContext);
	void ExecuteCommandList(HCommandList commandList);
	HCommandList CreateCommandList();
	CommandList* GetCommandList(HCommandList commandList) { return commandLists[commandList.Index()]; }
	UINT GetNumOfMeshes() { return static_cast<UINT>(meshes.size()); }
	float GetSceneBoundsRadius() const;
	DescriptorHeap& GetSrvHeap() { return cbvSrvUavHeap; }
	void UnloadAssets();
	// High Level
	std::vector<RenderItem>& GetRenderItems();
	RenderItem* GetRenderItemById(uint32_t id);
	const SunlightConstants& GetSunlightConstants() const { return sunlightConstants; }
	void SetSunlightConstants(const SunlightConstants& constants) { sunlightConstants = constants; }
	void UpdateSunlightViewProjection();
	const SunlightViewProjection& GetSunlightViewProjection() const { return sunlightViewProjection; }
	void SetShadowMapTexture(HTexture texture) { shadowMapTexture = texture; }
	HTexture GetShadowMapTexture() const { return shadowMapTexture; }
	void SetSceneDepthBuffer(HDepthBuffer depthBuffer) { sceneDepthBuffer = depthBuffer; }
	HDepthBuffer GetSceneDepthBuffer() const { return sceneDepthBuffer; }
	// Set by NormalsAndDepthPrePass from its "Use depth prepass" setting, read by ForwardPass
	void SetDepthPrepassEnabled(bool enabled) { depthPrepassEnabled = enabled; }
	bool IsDepthPrepassEnabled() const { return depthPrepassEnabled; }
	SsaoSettings& GetSsaoSettings() { return ssaoSettings; }
	// Scene-sized R8 visibility texture. Also registered as a render target, so Blit can show it.
	HTexture CreateSsaoTexture(const char* name);
	// Size of the 3D scene image (Forward's colour target, the prepass targets and the scene depth).
	// Single source of truth: every scene-sized texture must use this.
	void GetSceneViewportSize(int& width, int& height) const;
	HRenderTarget CreateRenderTarget(const char* name, RenderTargetFormat format);
	HRenderTarget CreateRenderTarget(const char* name, RenderTargetFormat format, int width, int height);
	HRenderTarget CreateRenderTarget(const char* name, HTexture texture);
	HDepthBuffer CreateDepthBuffer();
	HDepthBuffer CreateDepthBuffer(UINT width, UINT height, const char* name);
	HMesh CreateMesh(HVertexBuffer position, HVertexBuffer color = HVertexBuffer::Invalid(),
		HVertexBuffer texture = HVertexBuffer::Invalid(), HVertexBuffer normals = HVertexBuffer::Invalid(), const CHAR* name = "Unnamed");
	void PrepareTextureForUpload(std::vector<UINT32>& pixels, unsigned int width, unsigned int height, BYTE* data);
	void PrepareAndDonwsampleTexture(const std::vector<UINT32>& srcPixels, UINT srcWidth, UINT srcHeight, std::vector<UINT32>& dstPixels, UINT dstWidth, UINT dstHeight, bool isSrgb);
	UINT CreateUnorderedAccessView(ID3D12Resource* resource, DXGI_FORMAT format, bool isStatic);
	UINT CreateCamera(float aspectRatio, DirectX::SimpleMath::Vector3 position, DirectX::SimpleMath::Vector3 rotation);
	Camera* GetCamera(UINT index) { return cameras[index]; }
	Camera* GetActiveCamera() { return cameras[activeCameraIndex]; }
	UINT GetActiveCameraIndex() const { return activeCameraIndex; }
	void SetActiveCamera(UINT index) { activeCameraIndex = index; }
	HTexture GetTexture(HRenderTarget renderTarget);
	HTexture GetTexture(HDepthBuffer depthBuffer);
	HTexture GetTexture(const char* name);
	std::vector<uint8_t> ReadbackBufferData(HBuffer handle, size_t size);
	void SetSelectedObjectId(uint32_t id) { currentSelectedObjectID = id; }
	// Debug RT viewer (BlitPass writes, ImGuiPass reads)
	void SetDebugViewActive(bool active) { debugViewActive = active; }
	bool IsDebugViewActive() const { return debugViewActive; }
	void SetLinearColorEnabled(bool enabled) { linearColorEnabled = enabled; }
	bool IsLinearColorEnabled() const { return linearColorEnabled; }
	bool WasObjectSelected() { return wasObjectSeleced; }
	void SetWasObjectSelected(bool value) { wasObjectSeleced = value; }
	uint32_t GetSelectedObjectId() const { return currentSelectedObjectID; }
	RenderTarget* GetRenderTarget(HRenderTarget renderTarget) { return renderTargets[renderTarget.Index()]; }
	const std::vector<RenderTarget*>& GetRenderTargets() const { return renderTargets; }
	const std::vector<DepthBuffer*>& GetDepthBuffers() const { return depthBuffers; }
	// Textures
	HTexture CreateTextureResource(const TextureCreateDesc& desc);
	HTexture CreateEmptyTexture(TextureCreateDesc desc);
	HTexture CreateDepthTexture(UINT width, UINT height, const CHAR* name);
	HTexture CreateRenderTargetTexture(UINT width, UINT height, const CHAR* name, DXGI_FORMAT format);
	void CopyTexture(HCommandList commandList, HTexture source, HTexture destination);
	void CopyTextureClamped(HCommandList commandList, HTexture source, HTexture destination);
	void CopyBufferToTexture(HCommandList commandList, HBuffer buffer, HTexture texture, D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout, UINT subresourceIndex);
	void CopyTextureToBuffer(HCommandList commandList, HTexture texture, HBuffer buffer, LONG mouseX, LONG mouseY);
	void CreateDefaultSamplers();
	UINT CreateShaderResourceView(HTexture& textureHandle);
	UINT CreateShaderResourceView(ID3D12Resource* resource, DXGI_FORMAT format, bool isStatic, UINT mipLevels = 1);
	void UploadTextureToBuffer(const std::vector<UINT32>& pixels, unsigned int width, unsigned int height, HBuffer& bufferHandle, D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout);
	void GenerateTextureForUpload(std::vector<UINT32>& pixels, UINT mipIndex);
	void LoadTextureFromFile(const TextureCreateDesc& desc, HBuffer& bufferHandle);
	Texture* GetTexture(HTexture texture) { return textures[texture.Index()]; }
	// Buffers
	HBuffer CreateReadbackBuffer();
	template<typename T>
	HBuffer CreateConsantBuffer();
	HBuffer CreateTextureUploadBuffer(HTexture textureHandle, UINT64 uploadBufferSize);
	// Geometry
	HVertexBuffer GenerateColors(float* data, size_t size, UINT numOfTriangles, const CHAR* name);
	Mesh* GetMesh(HMesh mesh) { return meshes[mesh.Index()]; }
	// Constants
	// Non-template, implemented in .cpp (can include CommandList.h there)
	void SetInlineConstantsRaw(HCommandList commandList,
		UINT num32BitValues,
		const void* data,
		UINT slot) const;

	template<typename T>
	void SetInlineConstants(HCommandList commandList, const T& data, UINT slot) const
	{
		static_assert((sizeof(T) % 4) == 0, "Root constants must be 32-bit aligned.");
		SetInlineConstantsRaw(commandList, (UINT)(sizeof(T) / 4), &data, slot);
	}
	void SetInlineConstantsUAV(HCommandList commandList, UINT numOfConstants, void* data, UINT slot);
	// Binding
	void BindRenderTarget(HCommandList commandList, HRenderTarget renderTarget);
	void BindRenderTargetWithDepth(HCommandList commandList, HRenderTarget renderTarget, HDepthBuffer depthBuffer);
	void BindDepthBuffer(HCommandList commandList, HDepthBuffer depthBuffer);
	void ResetCommandList(HCommandList commandList, HPipelineState pipelineState);
	void ResetCommandList(HCommandList commandList);
	void CloseCommandList(HCommandList commandList);
	void SetupRenderPass(HCommandList commandList, HPipelineState pipelineState, HRootSignature rootSignature);
	void SetDescriptorHeap(HCommandList commandList);
	void SetDescriptorHeapCompute(HCommandList commandList);
	void BindGeometry(HCommandList commandList, HMesh mesh);
	void BindConstantBuffer(HCommandList commandList, HBuffer buffer, UINT slot);
	void UpdateConstantBuffer(HBuffer buffer, const void* data, UINT sizeInBytes);
	void BindTexture(HCommandList commandList, HTexture texture, UINT slot);
	void BindTextureSRV(HCommandList commandList, HTexture texture, UINT slot);
	void BindTextureOnlyUAV(HCommandList commandList, HTexture texture, UINT slot);
	void BindTextureOnlySRV(HCommandList commandList, HTexture texture, UINT slot);
	// Clearing
	void CleraRenderTarget(HCommandList commandList, HRenderTarget renderTarget);
	void ClearDepthBuffer(HCommandList commandList, HDepthBuffer depthBuffer);
	// Barriers
	void TransitionTo(HCommandList commandList, HTexture texture, D3D12_RESOURCE_STATES state);
	void TransitionBack(HCommandList commandList, HTexture texture);
	void TransitionTo(HCommandList commandList, HBuffer buffer, D3D12_RESOURCE_STATES state);
	void TransitionBack(HCommandList commandList, HBuffer buffer);
	// Drawing
	void DrawMesh(HCommandList commandList, HMesh mesh);
	void Dispatch(HCommandList commandList, UINT threadGroupX, UINT threadGroupY, UINT threadGroupZ);
	// Rebuilt from ECS components before rendering; GPU resources live independently.
private:
	std::vector<RenderItem> renderItems;
private:
	HBuffer CreateConstantBufferInternal(UINT bufferSizeInBytes);
	void StageBufferUpload(ID3D12Resource* destination, const void* data, UINT64 size);
	static constexpr UINT64 StagingBufferSize = 256ull * 1024 * 1024;
	ID3D12Resource* stagingBuffer = nullptr;
	UINT8* stagingData = nullptr;
	UINT64 stagingCapacity = 0;
	UINT64 stagingOffset = 0;
	HCommandList uploadCommandList;
	bool uploadPending = false;
private:
	DescriptorHeap rtvHeap;
	EditorViewport editorViewport;
	DescriptorHeap dsvHeap;
	DescriptorHeap cbvSrvUavHeap;
	DescriptorHeap samplerHeap;
private:
	std::vector<RenderTarget*> renderTargets;
	std::vector<DepthBuffer*> depthBuffers;
	std::vector<CommandList*> commandLists;
	std::vector<Texture*> textures;
	std::vector<Buffer*> buffers;
	std::vector<VertexBuffer*> vertexBuffers;
	std::vector<Mesh*> meshes;
	std::vector<Material*> materials;
	std::vector<Shader*> shaders;
	std::vector<RootSignature*> rootSignatures;
	std::vector<PipelineState*> pipelineStates;
	std::vector<InputLayout*> inputLayouts;
	std::vector<Camera*> cameras;
	SunlightConstants sunlightConstants;
	SunlightViewProjection sunlightViewProjection;
	HTexture shadowMapTexture;
	HDepthBuffer sceneDepthBuffer;
	bool depthPrepassEnabled = true;
	SsaoSettings ssaoSettings;
private:
	uint32_t currentSelectedObjectID = ~0u; // ~0u == invalid ID (aka nothing selected)
	bool wasObjectSeleced = false;
	bool debugViewActive = false;
	bool linearColorEnabled = true;
	UINT activeCameraIndex = 0;
};

template<typename T>
inline HBuffer RenderContext::CreateConsantBuffer()
{
	// Round size up to 256
	UINT cbSize = (sizeof(T) + 255) & ~255;

	return CreateConstantBufferInternal(cbSize);
}
