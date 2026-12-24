#include "Engine.h"
#include <algorithm>
#include <fstream>
#include <set>

#include "../core/DeviceContext.h"
#include "WindowContext.h"
#include "../renderer/RenderContext.h"
#include "../renderer/RenderGraph.h"
#include "../renderer/RenderItem.h"
#include "Settings.h"
#include "Observer.h"
#include "input/RawInput.h"
#include "input/ImGuiHandler.h"
#include "input/CursorInput.h"
#include "../../externals/AssetSuite/inc/AssetSuite/AssetSuite.h"
#include <tracy/Tracy.hpp>
#include "IGame.h"
#include "RawInputService.h"
#include "SceneService.h"
#include "IInput.h"
#include "IScene.h"
#include "TimeSystem.h"
#include "Components.h"
#include "ECSTypes.h"
#include "EngineAssets.h"

#include "camera/CameraMove.h"

#include "states/EngineCommandQueue.h"
#include "states/StartupState.h"
#include "states/LoadAssetsState.h"
#include "states/GameLoopState.h"
#include "states/ExitState.h"
#include "states/UnloadAssetsState.h"

#define FRAME_COUNT 2

// Global Entities
Settings settings;
WindowContext windowContext;
DeviceContext deviceContext;
RenderContext renderContext;
EngineAssets engineAssets;
RenderGraph renderGraph(engineAssets);
Subject<WinMessageEvent> winMessageSubject;
RawInput rawInput;
CameraMove cameraMove;
CursorInput cursorInput;
ImGuiHandler imGuiHandler;
Coordinator* editorCoordinator = nullptr;
Engine* editorEngine = nullptr;

std::vector<float> NormalizeNormalStream(const std::vector<float>& rawNormals, UINT vertexCount)
{
	if (vertexCount == 0)
	{
		return {};
	}

	const size_t sourceComponents = rawNormals.size() / vertexCount;
	assert(sourceComponents * vertexCount == rawNormals.size() && "Unexpected normal stream size.");
	assert(sourceComponents >= 3 && "Normal stream must contain at least xyz components.");

	// Plain pointer loops: the Editor build is unoptimized and scenes can have
	// tens of millions of vertices.
	std::vector<float> normalizedNormals(static_cast<size_t>(vertexCount) * 4);
	const float* source = rawNormals.data();
	float* destination = normalizedNormals.data();
	for (UINT vertexIndex = 0; vertexIndex < vertexCount; ++vertexIndex)
	{
		destination[0] = source[0];
		destination[1] = source[1];
		destination[2] = source[2];
		destination[3] = sourceComponents >= 4 ? source[3] : 0.0f;
		source += sourceComponents;
		destination += 4;
	}

	return normalizedNormals;
}

namespace
{
	// Owns an AssetSuite context and, optionally, the decoded model library.
	struct AssetSuiteSession
	{
		AssetSuite::ContextHandle context = nullptr;
		AssetSuite::MeshHandle meshLibrary = nullptr;

		AssetSuiteSession()
		{
			if (AssetSuite::CreateContext(nullptr, &context) != AssetSuite::Result::Success)
				context = nullptr;
		}

		~AssetSuiteSession()
		{
			if (meshLibrary)
				AssetSuite::ReleaseMesh(context, &meshLibrary);
			if (context)
				AssetSuite::DestroyContext(&context);
		}

		AssetSuiteSession(const AssetSuiteSession&) = delete;
		AssetSuiteSession& operator=(const AssetSuiteSession&) = delete;

		bool LoadMeshLibrary(const std::filesystem::path& path)
		{
			ZoneScopedN("Load mesh library");
			const std::string file = path.string();
			ZoneText(file.c_str(), file.size());
			if (!context)
				return false;

			// Read and decode separately so the profiler shows file IO and OBJ parsing apart.
			AssetSuite::BlobHandle blob = nullptr;
			{
				ZoneScopedN("Read file");
				if (AssetSuite::LoadFile(context, file.c_str(), &blob) != AssetSuite::Result::Success)
					return false;
			}
			AssetSuite::Result result;
			{
				ZoneScopedN("AssetSuite DecodeMesh");
				result = AssetSuite::DecodeMesh(context, blob, &meshLibrary);
			}
			AssetSuite::ReleaseBlob(context, &blob);
			return result == AssetSuite::Result::Success;
		}
	};

	// Decodes an image file and copies it as tightly packed RGB8, top row first.
	bool LoadRgb8Image(AssetSuite::ContextHandle context, const std::filesystem::path& path,
		std::vector<uint8_t>& pixels, UINT& width, UINT& height)
	{
		ZoneScopedN("Load image");
		const std::string file = path.string();
		ZoneText(file.c_str(), file.size());
		if (!context)
			return false;

		AssetSuite::BlobHandle blob = nullptr;
		{
			ZoneScopedN("Read file");
			if (AssetSuite::LoadFile(context, file.c_str(), &blob) != AssetSuite::Result::Success)
				return false;
		}
		AssetSuite::ImageHandle image = nullptr;
		AssetSuite::Result decoded;
		{
			ZoneScopedN("AssetSuite DecodeImage");
			decoded = AssetSuite::DecodeImage(context, blob, &image);
		}
		AssetSuite::ReleaseBlob(context, &blob);
		if (decoded != AssetSuite::Result::Success)
			return false;

		AssetSuite::ImageDesc desc{};
		uint64_t requiredSize = 0;
		bool loaded = AssetSuite::GetImageDesc(context, image, &desc) == AssetSuite::Result::Success &&
			desc.width && desc.height &&
			AssetSuite::CopyImagePixels(context, image, AssetSuite::PixelFormat::RGB8, nullptr, 0, &requiredSize) ==
				AssetSuite::Result::ErrorOutputBufferTooSmall;
		if (loaded)
		{
			ZoneScopedN("AssetSuite CopyImagePixels");
			pixels.resize(static_cast<size_t>(requiredSize));
			loaded = AssetSuite::CopyImagePixels(context, image, AssetSuite::PixelFormat::RGB8,
				pixels.data(), requiredSize, nullptr) == AssetSuite::Result::Success;
		}
		AssetSuite::ReleaseImage(context, &image);
		if (!loaded)
			return false;
		width = desc.width;
		height = desc.height;
		return true;
	}

	// Copies one attribute of one submesh as floats (3 per position/normal, 2 per UV).
	bool CopySubmeshAttribute(AssetSuite::ContextHandle context, AssetSuite::MeshHandle mesh, uint32_t submesh,
		AssetSuite::MeshAttributeFlags attribute, std::vector<float>& values)
	{
		uint64_t requiredSize = 0;
		if (AssetSuite::CopyMeshVertices(context, mesh, submesh, attribute, nullptr, 0, &requiredSize) !=
			AssetSuite::Result::ErrorOutputBufferTooSmall)
			return false;
		values.resize(static_cast<size_t>(requiredSize / sizeof(float)));
		return AssetSuite::CopyMeshVertices(context, mesh, submesh, attribute, values.data(), requiredSize, nullptr) ==
			AssetSuite::Result::Success;
	}

	// Names of the decoded library's submeshes (OBJ "g" groups with triangles),
	// sorted and without duplicates, for the asset library window.
	std::vector<std::string> ListSubmeshNames(AssetSuite::ContextHandle context, AssetSuite::MeshHandle mesh)
	{
		ZoneScoped;
		std::vector<std::string> names;
		AssetSuite::MeshDesc desc{};
		if (!context || !mesh || AssetSuite::GetMeshDesc(context, mesh, &desc) != AssetSuite::Result::Success)
			return names;
		std::vector<char> buffer;
		for (uint32_t index = 0; index < desc.submeshCount; ++index)
		{
			uint64_t size = 0;
			if (AssetSuite::GetMeshSubmeshName(context, mesh, index, nullptr, 0, &size) != AssetSuite::Result::ErrorOutputBufferTooSmall)
				continue;
			buffer.resize(static_cast<size_t>(size));
			if (AssetSuite::GetMeshSubmeshName(context, mesh, index, buffer.data(), size, nullptr) == AssetSuite::Result::Success &&
				buffer[0] != '\0')
				names.emplace_back(buffer.data());
		}
		std::sort(names.begin(), names.end());
		names.erase(std::unique(names.begin(), names.end()), names.end());
		return names;
	}

	// Expands xyz positions to xyzw with w = 1, the layout the position buffer uses.
	std::vector<float> ExpandPositionStream(const std::vector<float>& positions)
	{
		const size_t vertexCount = positions.size() / 3;
		std::vector<float> expanded(vertexCount * 4);
		const float* source = positions.data();
		float* destination = expanded.data();
		for (size_t i = 0; i < vertexCount; ++i)
		{
			destination[0] = source[0];
			destination[1] = source[1];
			destination[2] = source[2];
			destination[3] = 1.0f;
			source += 3;
			destination += 4;
		}
		return expanded;
	}
}

Engine::Engine()
{
	OutputDebugString(L"Engine Constructor\n");
	GlobalCommandQueue::Push(EngineCommand{ EngineCommandType::Startup });
}

Engine::~Engine()
{
	OutputDebugString(L"Engine Destructor\n");
}

void Engine::Initialize()
{
	OutputDebugString(L"Engine::Initialize()\n");

	// --- 1. ECS INITIALIZATION START ---
	mCoordinator.Init();

	// Register the components we defined in Step 1
	// (You MUST register them before using them)
	mCoordinator.RegisterComponent<TransformComponent>();
	mCoordinator.RegisterComponent<GeometryComponent>();
	mCoordinator.RegisterComponent<MaterialComponent>();
	mCoordinator.RegisterComponent<InfoComponent>();
	mCoordinator.RegisterComponent<CameraComponent>();
	mCoordinator.RegisterComponent<SunlightComponent>();
	editorCoordinator = &mCoordinator;
	editorEngine = this;

	rawInput.Initialize();
	imGuiHandler.Initialize();
	winMessageSubject.Subscribe(&imGuiHandler);
	winMessageSubject.Subscribe(&rawInput);
	winMessageSubject.Subscribe(&cursorInput);
	renderContext.CreateDescriptorHeap(&deviceContext);
	renderContext.CreateDefaultSamplers();
	renderContext.CreateRenderTargetFromBackBuffer(&deviceContext);
	renderGraph.Initialize();

	// Prepare GameServices
	rawInputService = new RawInputService(rawInput);
	sceneService = new SceneService(renderContext, &mCoordinator);

	timeSystem = new TimeSystem();
	timeSystem->SetMaxDeltaSeconds(0.1);
	timeSystem->SetTimeScale(1.0);
}

void Engine::CreateRenderResources()
{
	// Here we can make engine speciffic allocations
}

std::string Engine::GetLibraryTexture(const std::string& meshName) const
{
	const auto found = libraryTextureAssignments.find(meshName);
	return found != libraryTextureAssignments.end() ? found->second : std::string{};
}

bool Engine::SetLibraryTexture(const std::string& meshName, const std::string& textureName)
{
	if (!std::binary_search(meshLibraryGroups.begin(), meshLibraryGroups.end(), meshName) ||
		(!textureName.empty() && !std::binary_search(libraryTextures.begin(), libraryTextures.end(), textureName)))
		return false;
	libraryTextureAssignments[meshName] = textureName;
	return true;
}

bool Engine::PrepareObjectResources(AssetSuite::ContextHandle context, AssetSuite::MeshHandle meshLibrary, const GameObjectData& object, HMesh& mesh, HTexture& texture)
{
	const auto cachedMesh = loadedMeshes.find(object.meshName);
	if (cachedMesh != loadedMeshes.end())
		mesh = cachedMesh->second;
	else
	{
		ZoneScopedN("Load mesh");
		ZoneText(object.meshName.c_str(), object.meshName.size());
		// AssetSuite 2.0 copies three floats per position and normal. Normals get
		// w = 0 from NormalizeNormalStream and positions get w = 1 below.
		std::vector<float> positions, texcoords, normals;
		uint32_t submesh = 0;
		bool copied = false;
		{
			ZoneScopedN("AssetSuite CopyMeshVertices");
			copied = context && meshLibrary &&
				AssetSuite::FindMeshSubmesh(context, meshLibrary, object.meshName.c_str(), &submesh) == AssetSuite::Result::Success &&
				CopySubmeshAttribute(context, meshLibrary, submesh, AssetSuite::MeshAttributeFlags::Position, positions) &&
				CopySubmeshAttribute(context, meshLibrary, submesh, AssetSuite::MeshAttributeFlags::TexCoord, texcoords) &&
				CopySubmeshAttribute(context, meshLibrary, submesh, AssetSuite::MeshAttributeFlags::Normal, normals);
		}
		if (!copied || positions.empty() || texcoords.empty() || normals.empty())
		{
			libraryInsertionError = "Cannot load mesh '" + object.meshName + "': positions, UVs and normals are required.";
			return false;
		}
		const UINT vertexCount = static_cast<UINT>(positions.size() / 3);
		const UINT triangleCount = vertexCount / 3;
		if (positions.size() != static_cast<size_t>(vertexCount) * 3 || vertexCount % 3 != 0 ||
			texcoords.size() != static_cast<size_t>(vertexCount) * 2 || normals.size() != static_cast<size_t>(vertexCount) * 3)
		{
			libraryInsertionError = "Mesh streams are incomplete: " + object.meshName;
			return false;
		}
		std::vector<float> positions4, normalized;
		{
			ZoneScopedN("Build vertex streams");
			positions4 = ExpandPositionStream(positions);
			normalized = NormalizeNormalStream(normals, vertexCount);
		}
		{
			ZoneScopedN("Create GPU mesh");
			const auto position = renderContext.CreateVertexBuffer(VertexBufferCreateDesc{ vertexCount, 4, ("POSITION_" + object.meshName).c_str() }, positions4.data());
			const auto color = renderContext.GenerateColors(positions4.data(), positions4.size(), triangleCount, object.meshName.c_str());
			const auto uv = renderContext.CreateVertexBuffer(VertexBufferCreateDesc{ vertexCount, 2, ("TEXCOORD_" + object.meshName).c_str() }, texcoords.data());
			const auto normal = renderContext.CreateVertexBuffer(VertexBufferCreateDesc{ vertexCount, 4, ("NORMAL_" + object.meshName).c_str() }, normalized.data());
			mesh = renderContext.CreateMesh(position, color, uv, normal, object.meshName.c_str());
		}
		loadedMeshes.emplace(object.meshName, mesh);
	}

	const auto cachedTexture = loadedTextures.find(object.textureName);
	if (cachedTexture != loadedTextures.end())
		texture = cachedTexture->second;
	else
	{
		ZoneScopedN("Load texture");
		ZoneText(object.textureName.c_str(), object.textureName.size());
		std::vector<uint8_t> pixels;
		UINT width = 0, height = 0;
		const auto path = modelLibraryPath.parent_path() / object.textureName;
		if (!LoadRgb8Image(context, path, pixels, width, height))
		{
			libraryInsertionError = "Cannot load texture: " + object.textureName;
			return false;
		}
		const std::string resourceName = "TEX_" + std::to_string(loadedTextures.size());
		TextureCreateDesc desc;
		desc.width = width;
		desc.height = height;
		desc.format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
		desc.srvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
#if ENABLE_COLOR_PIPELINE_DEBUG
		desc.srgbSrvFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
#else
		desc.srvFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
#endif
		desc.name = resourceName.c_str();
		desc.UseFullMipChain();
		{
			ZoneScopedN("Create GPU texture");
			texture = renderContext.CreateTexture(desc, pixels.data());
		}
		loadedTextures.emplace(object.textureName, texture);
	}
	return true;
}

Entity Engine::CreateSceneObject(const GameObjectData& object, HMesh mesh, HTexture texture)
{
	RenderItem item{};
	item.position = object.position;
	item.rotation = object.rotation;
	item.scale = object.scale;
	item.mesh = mesh;
	item.texture = texture;
	strncpy_s(item.name, object.name.c_str(), _TRUNCATE);
	const Entity entity = CreateEntity(item);
	mCoordinator.GetComponent<InfoComponent>(entity).name = object.name;
	mCoordinator.GetComponent<MaterialComponent>(entity).textureFileName = object.textureName;
	return entity;
}

bool Engine::CanDuplicateObject(Entity entity)
{
	if (entity >= MAX_ENTITIES || !mCoordinator.GetEntityManager()->CanCreateEntity())
		return false;
	const auto signature = mCoordinator.GetEntityManager()->GetSignature(entity);
	return signature.test(mCoordinator.GetComponentType<InfoComponent>()) &&
		signature.test(mCoordinator.GetComponentType<TransformComponent>()) &&
		signature.test(mCoordinator.GetComponentType<GeometryComponent>()) &&
		signature.test(mCoordinator.GetComponentType<MaterialComponent>());
}

void Engine::QueueDuplicateObject(Entity entity)
{
	duplicateError.clear();
	GlobalCommandQueue::Push(EngineCommand{ EngineCommandType::DuplicateObject,
		DuplicateObjectPayload{ entity, sceneGeneration } });
}

void Engine::DuplicateObject(Entity entity)
{
	duplicateError.clear();
	if (!CanDuplicateObject(entity))
	{
		duplicateError = "Cannot duplicate this selection (requires a mesh object and space in the scene).";
		return;
	}
	// Copy values before creating an entity, which may move component storage.
	const auto transform = mCoordinator.GetComponent<TransformComponent>(entity);
	const auto geometry = mCoordinator.GetComponent<GeometryComponent>(entity);
	const auto material = mCoordinator.GetComponent<MaterialComponent>(entity);
	std::string base = mCoordinator.GetComponent<InfoComponent>(entity).name;
	base.resize((std::min)(base.size(), size_t{20}));
	if (base.empty()) base = "Object";
	std::set<std::string> names;
	for (Entity other = 0; other < MAX_ENTITIES; ++other)
		if (mCoordinator.GetEntityManager()->GetSignature(other).test(mCoordinator.GetComponentType<InfoComponent>()))
			names.insert(mCoordinator.GetComponent<InfoComponent>(other).name);
	std::string name;
	for (unsigned int suffix = 1; ; ++suffix)
	{
		name = base + "_" + std::to_string(suffix);
		if (!names.count(name)) break;
	}
	GameObjectData object{ name, {}, material.textureFileName,
		DirectX::SimpleMath::Vector3(transform.position), DirectX::SimpleMath::Vector3(transform.rotation),
		DirectX::SimpleMath::Vector3(transform.scale) };
	const Entity copy = CreateSceneObject(object, geometry.meshHandle, material.textureHandle);
	mCoordinator.GetComponent<MaterialComponent>(copy) = material;
	renderContext.SetSelectedObjectId(copy);
}

void Engine::QueueLibraryAsset(const std::string& meshName)
{
	libraryInsertionError.clear();
	GlobalCommandQueue::Push(EngineCommand{ EngineCommandType::AddLibraryAsset,
		AddLibraryAssetPayload{ meshName, GetLibraryTexture(meshName), sceneGeneration } });
}

void Engine::AddLibraryAsset(const std::string& meshName, const std::string& textureName)
{
	libraryInsertionError.clear();
	if (!std::binary_search(meshLibraryGroups.begin(), meshLibraryGroups.end(), meshName) ||
		textureName.empty() || !std::binary_search(libraryTextures.begin(), libraryTextures.end(), textureName))
	{
		libraryInsertionError = "Choose a mesh and texture before adding to the scene.";
		return;
	}
	if (!mCoordinator.GetEntityManager()->CanCreateEntity())
	{
		libraryInsertionError = "The scene has reached its object limit.";
		return;
	}
	std::set<std::string> names;
	for (Entity entity = 0; entity < MAX_ENTITIES; ++entity)
		if (mCoordinator.GetEntityManager()->GetSignature(entity).test(mCoordinator.GetComponentType<InfoComponent>()))
			names.insert(mCoordinator.GetComponent<InfoComponent>(entity).name);
	std::string baseName = meshName;
	if (baseName.size() > 5 && baseName.compare(baseName.size() - 5, 5, "_Mesh") == 0)
		baseName.resize(baseName.size() - 5);
	baseName.resize((std::min)(baseName.size(), size_t{20}));
	if (baseName.empty()) baseName = "Asset";
	std::string name = baseName;
	for (unsigned int suffix = 1; names.count(name); ++suffix)
		name = baseName + "_" + std::to_string(suffix);
	GameObjectData object{ name, meshName, textureName, {0, 0, 0}, {0, 0, 0}, {1, 1, 1} };
	AssetSuiteSession assets;
	if (!loadedMeshes.count(meshName) && !assets.LoadMeshLibrary(modelLibraryPath))
	{
		libraryInsertionError = "Cannot open the model library.";
		return;
	}
	HMesh mesh;
	HTexture texture;
	if (!PrepareObjectResources(assets.context, assets.meshLibrary, object, mesh, texture))
		return;
	renderContext.FlushUploads(true);
	renderContext.SetSelectedObjectId(CreateSceneObject(object, mesh, texture));
}

void Engine::LoadAssets(GameObjects gameObjects, Cameras cameras, Sunlights sunlights, std::filesystem::path currentPath)
{
	ZoneScopedN("Load scene objects");
	++sceneGeneration;
	duplicateError.clear();
	modelLibraryPath = currentPath;
	loadedMeshes.clear();
	loadedTextures.clear();
	libraryInsertionError.clear();
	meshLibraryGroups.clear();
	meshLibraryError.clear();
	// Decode the library once: it provides both the group list for the asset
	// library window and the geometry for the scene objects. A missing or
	// unreadable library is also reported per object by PrepareObjectResources.
	AssetSuiteSession assets;
	if (assets.LoadMeshLibrary(currentPath))
		meshLibraryGroups = ListSubmeshNames(assets.context, assets.meshLibrary);
	else
		meshLibraryError = "Could not open the model library.";

	libraryTextures.clear();
	libraryTextureAssignments.clear();
	std::set<std::string> textures;
	std::map<std::string, std::set<std::string>> meshTextures;
	for (const auto& object : gameObjects)
	{
		std::error_code error;
		if (object.textureName.empty() ||
			!std::filesystem::is_regular_file(currentPath.parent_path() / object.textureName, error))
			continue;
		textures.insert(object.textureName);
		meshTextures[object.meshName].insert(object.textureName);
	}
	libraryTextures.assign(textures.begin(), textures.end());
	for (const auto& name : meshLibraryGroups)
	{
		const auto found = meshTextures.find(name);
		// Multiple scene variants have no unambiguous default: let the user choose.
		if (found != meshTextures.end() && found->second.size() == 1)
			libraryTextureAssignments[name] = *found->second.begin();
	}

	const auto aspectRatio = static_cast<float>(windowContext.GetWidth()) / static_cast<float>(windowContext.GetHeight());

	if (cameras.empty())
	{
		cameras.push_back(CameraData{
			.name = "DefaultCamera",
			.position = { 0.0f, 0.0f, -3.0f },
			.rotation = { 0.0f, 0.0f, 0.0f },
			.type = Camera::CameraType::PERSPECTIVE,
			.width = 1.0f,
			.height = 1.0f,
			.active = true
			});
	}

	if (sunlights.empty())
	{
		sunlights.push_back(SunlightData{
			.name = "Sunlight",
			.enabled = true,
			.direction = { -0.4f, -1.0f, -0.3f },
			.color = { 1.0f, 0.98f, 0.92f },
			.ambientStrength = 0.2f,
			.diffuseStrength = 1.0f,
			.shadowBias = 0.001f,
			.shadowSlopeBias = 0.002f
			});
	}

	bool hasActiveCamera = false;
	for (const auto& cameraData : cameras)
	{
		const UINT cameraIndex = renderContext.CreateCamera(aspectRatio, cameraData.position, cameraData.rotation);
		Camera* runtimeCamera = renderContext.GetCamera(cameraIndex);
		runtimeCamera->SetType(cameraData.type);
		runtimeCamera->SetWidth(cameraData.width);
		runtimeCamera->SetHeight(cameraData.height);

		Entity cameraEntity = mCoordinator.CreateEntity();
		mCoordinator.AddComponent(cameraEntity, TransformComponent{
			{ cameraData.position.x, cameraData.position.y, cameraData.position.z },
			{ cameraData.rotation.x, cameraData.rotation.y, cameraData.rotation.z },
			{ 1.0f, 1.0f, 1.0f }
			});
		mCoordinator.AddComponent(cameraEntity, InfoComponent{ cameraData.name });
		mCoordinator.AddComponent(cameraEntity, CameraComponent{
			.cameraIndex = cameraIndex,
			.projectionType = cameraData.type == Camera::CameraType::ORTHOGRAPHIC ? CameraProjectionType::Orthographic : CameraProjectionType::Perspective,
			.width = cameraData.width,
			.height = cameraData.height,
			.active = cameraData.active
			});

		if (cameraData.active || !hasActiveCamera)
		{
			renderContext.SetActiveCamera(cameraIndex);
			hasActiveCamera = true;
		}
	}

	bool boundFirstEnabledSunlight = false;
	for (const auto& sunlightData : sunlights)
	{
		Entity sunlightEntity = mCoordinator.CreateEntity();
		mCoordinator.AddComponent(sunlightEntity, InfoComponent{ sunlightData.name });
		mCoordinator.AddComponent(sunlightEntity, SunlightComponent{
			.enabled = sunlightData.enabled,
			.direction = { sunlightData.direction.x, sunlightData.direction.y, sunlightData.direction.z },
			.color = { sunlightData.color.x, sunlightData.color.y, sunlightData.color.z },
			.ambientStrength = sunlightData.ambientStrength,
			.diffuseStrength = sunlightData.diffuseStrength,
			.shadowBias = sunlightData.shadowBias,
			.shadowSlopeBias = sunlightData.shadowSlopeBias
			});

		if (sunlightData.enabled && !boundFirstEnabledSunlight)
		{
			renderContext.SetSunlightConstants(SunlightConstants{
				.lightDirection = { sunlightData.direction.x, sunlightData.direction.y, sunlightData.direction.z, 0.0f },
				.lightColor = { sunlightData.color.x, sunlightData.color.y, sunlightData.color.z, 0.0f },
				.ambientStrength = sunlightData.ambientStrength,
				.diffuseStrength = sunlightData.diffuseStrength,
				.shadowBias = sunlightData.shadowBias,
				.shadowSlopeBias = sunlightData.shadowSlopeBias
				});
			boundFirstEnabledSunlight = true;
		}
	}
	if (!boundFirstEnabledSunlight && !sunlights.empty())
	{
		const auto& sunlightData = sunlights.front();
		renderContext.SetSunlightConstants(SunlightConstants{
			.lightDirection = { sunlightData.direction.x, sunlightData.direction.y, sunlightData.direction.z, 0.0f },
			.lightColor = { sunlightData.color.x, sunlightData.color.y, sunlightData.color.z, 0.0f },
			.ambientStrength = 0.0f,
			.diffuseStrength = 0.0f,
			.shadowBias = sunlightData.shadowBias,
			.shadowSlopeBias = sunlightData.shadowSlopeBias
			});
	}

	for (const auto& gameObject : gameObjects)
	{
		HMesh mesh;
		HTexture texture;
		if (PrepareObjectResources(assets.context, assets.meshLibrary, gameObject, mesh, texture))
			CreateSceneObject(gameObject, mesh, texture);
	}
	// Send the batched vertex copies now and free the staging memory
	renderContext.FlushUploads(true);
	EngineServices services
	{
		.scene = sceneService,
		.input = rawInputService,
		.camera = renderContext.GetActiveCamera(),
		.picker = nullptr,
	};
	game->OnInit(services);
}

void Engine::ProcessScene(GameObjects& gameObjects, Cameras& cameras, Sunlights& sunlights, SceneData& sceneData)
{
	ZoneScopedN("Parse scene XML");
	sceneData.currentPath.append(sceneData.sceneName);
	std::filesystem::path scenePath = sceneData.currentPath / (std::string(sceneData.sceneName) + ".xml");

	tinyxml2::XMLDocument document;
	tinyxml2::XMLError xmlError = document.LoadFile(scenePath.string().c_str());
	assert(xmlError == tinyxml2::XML_SUCCESS, "Failed to load the scene XML file!");

	tinyxml2::XMLElement* scene = document.FirstChildElement("Scene");
	assert(scene != nullptr, "Scene element not found in the scene XML file!");

	tinyxml2::XMLElement* geometryLibrary = scene->FirstChildElement("MeshLibrary");
	assert(geometryLibrary != nullptr, "MeshLibrary element not found in the scene XML file!");

	const char* geometryLibraryFile = geometryLibrary->Attribute("file");
	assert(geometryLibraryFile != nullptr, "GeometryLibrary 'file' attribute not found in the scene XML file!");
	currentMeshLibraryFile = geometryLibraryFile;
	sceneData.currentPath.append(geometryLibraryFile);

	ProcessGameObjects(scene, gameObjects);
	ProcessCameras(scene, cameras);
	ProcessSunlights(scene, sunlights);
}

void Engine::ProcessCameras(tinyxml2::XMLElement* scene, Cameras& cameras)
{
	bool firstCamera = true;
	for (tinyxml2::XMLElement* cameraElem = scene->FirstChildElement("Camera");
		cameraElem != nullptr;
		cameraElem = cameraElem->NextSiblingElement("Camera"))
	{
		CameraData cameraData;
		const char* name = cameraElem->Attribute("name");
		cameraData.name = name ? name : "Camera";
		cameraData.active = cameraElem->BoolAttribute("active", firstCamera);

		const char* type = cameraElem->Attribute("type");
		if (type != nullptr && _stricmp(type, "orthographic") == 0)
		{
			cameraData.type = Camera::CameraType::ORTHOGRAPHIC;
		}

		tinyxml2::XMLElement* cameraPosition = cameraElem->FirstChildElement("Position");
		assert(cameraPosition != nullptr, "Camera position element not found in scene XML file!");
		cameraData.position.x = cameraPosition->FloatAttribute("x", 0.0f);
		cameraData.position.y = cameraPosition->FloatAttribute("y", 0.0f);
		cameraData.position.z = cameraPosition->FloatAttribute("z", 0.0f);

		tinyxml2::XMLElement* cameraRotation = cameraElem->FirstChildElement("Rotation");
		assert(cameraRotation != nullptr, "Camera rotation element not found in scene XML file!");
		cameraData.rotation.x = cameraRotation->FloatAttribute("pitch", cameraRotation->FloatAttribute("x", 0.0f));
		cameraData.rotation.y = cameraRotation->FloatAttribute("yaw", cameraRotation->FloatAttribute("y", 0.0f));
		cameraData.rotation.z = cameraRotation->FloatAttribute("roll", cameraRotation->FloatAttribute("z", 0.0f));

		tinyxml2::XMLElement* cameraProjection = cameraElem->FirstChildElement("Projection");
		if (cameraProjection != nullptr)
		{
			cameraData.width = cameraProjection->FloatAttribute("width", 1.0f);
			cameraData.height = cameraProjection->FloatAttribute("height", 1.0f);
		}

		cameras.emplace_back(cameraData);
		firstCamera = false;
	}
}

void Engine::ProcessSunlights(tinyxml2::XMLElement* scene, Sunlights& sunlights)
{
	for (tinyxml2::XMLElement* sunlightElem = scene->FirstChildElement("Sunlight");
		sunlightElem != nullptr;
		sunlightElem = sunlightElem->NextSiblingElement("Sunlight"))
	{
		SunlightData sunlightData;
		const char* name = sunlightElem->Attribute("name");
		sunlightData.name = name ? name : "Sunlight";
		sunlightData.enabled = sunlightElem->BoolAttribute("enabled", true);

		tinyxml2::XMLElement* direction = sunlightElem->FirstChildElement("Direction");
		if (direction != nullptr)
		{
			sunlightData.direction.x = direction->FloatAttribute("x", sunlightData.direction.x);
			sunlightData.direction.y = direction->FloatAttribute("y", sunlightData.direction.y);
			sunlightData.direction.z = direction->FloatAttribute("z", sunlightData.direction.z);
		}

		tinyxml2::XMLElement* color = sunlightElem->FirstChildElement("Color");
		if (color != nullptr)
		{
			sunlightData.color.x = color->FloatAttribute("r", color->FloatAttribute("x", sunlightData.color.x));
			sunlightData.color.y = color->FloatAttribute("g", color->FloatAttribute("y", sunlightData.color.y));
			sunlightData.color.z = color->FloatAttribute("b", color->FloatAttribute("z", sunlightData.color.z));
		}

		tinyxml2::XMLElement* lighting = sunlightElem->FirstChildElement("Lighting");
		if (lighting != nullptr)
		{
			sunlightData.ambientStrength = lighting->FloatAttribute("ambient", sunlightData.ambientStrength);
			sunlightData.diffuseStrength = lighting->FloatAttribute("diffuse", sunlightData.diffuseStrength);
			sunlightData.shadowBias = lighting->FloatAttribute("shadowBias", sunlightData.shadowBias);
			sunlightData.shadowSlopeBias = lighting->FloatAttribute("shadowSlopeBias", sunlightData.shadowSlopeBias);
		}

		sunlights.emplace_back(sunlightData);
	}
}

void Engine::ProcessGameObjects(tinyxml2::XMLElement* scene, GameObjects& gameObjects)
{
	for (tinyxml2::XMLElement* go = scene->FirstChildElement("GameObject"); go != nullptr; go = go->NextSiblingElement("GameObject"))
	{
		const char* name = go->Attribute("name");
		const char* mesh = go->Attribute("mesh");
		const char* texture = go->Attribute("texture");

		GameObjectData gameObject;
		gameObject.name = name ? name : "default_name";
		gameObject.meshName = mesh ? mesh : "default_mesh";
		gameObject.textureName = texture ? texture : "default_texture";

		tinyxml2::XMLElement* position = go->FirstChildElement("Position");
		assert(position != nullptr, "GameObject position element not found in scene XML file!");
		gameObject.position.x = position->FloatAttribute("x", 0.0f);
		gameObject.position.y = position->FloatAttribute("y", 0.0f);
		gameObject.position.z = position->FloatAttribute("z", 0.0f);

		tinyxml2::XMLElement* rotation = go->FirstChildElement("Rotation");
		assert(rotation != nullptr, "GameObject rotation element not found in scene XML file!");
		// GameObjects author rotation as x/y/z (unlike Camera's pitch/yaw/roll); fall back
		// to pitch/yaw/roll for older files that may have used that naming by mistake.
		gameObject.rotation.x = rotation->FloatAttribute("x", rotation->FloatAttribute("pitch", 0.0f));
		gameObject.rotation.y = rotation->FloatAttribute("y", rotation->FloatAttribute("yaw", 0.0f));
		gameObject.rotation.z = rotation->FloatAttribute("z", rotation->FloatAttribute("roll", 0.0f));

		tinyxml2::XMLElement* scale = go->FirstChildElement("Scale");
		assert(scale != nullptr, "GameObject scale element not found in scene XML file!");
		gameObject.scale.x = scale->FloatAttribute("x", 1.0f);
		gameObject.scale.y = scale->FloatAttribute("y", 1.0f);
		gameObject.scale.z = scale->FloatAttribute("z", 1.0f);

		gameObjects.emplace_back(gameObject);
	}
}

Entity Engine::CreateEntity(RenderItem& renderItem)
{
	// --- NEW ECS CODE ---
		// 1. Create the Entity representation of this object
	Entity newEntity = mCoordinator.CreateEntity();
	renderItem.id = newEntity;

	// 2. Add Transform (Default to 0,0,0 for now)
	mCoordinator.AddComponent(newEntity, TransformComponent{
	    {renderItem.position.x, renderItem.position.y, renderItem.position.z},
	    {renderItem.rotation.x, renderItem.rotation.y, renderItem.rotation.z},
	    {renderItem.scale.x, renderItem.scale.y, renderItem.scale.z}
		});

	// 3. Add Geometry Component
	mCoordinator.AddComponent(newEntity, GeometryComponent{ renderItem.mesh });
	mCoordinator.AddComponent(newEntity, MaterialComponent{ renderItem.texture });
	mCoordinator.AddComponent(newEntity, InfoComponent{ renderItem.name });
	return newEntity;
}

void Engine::SynchronizeRenderWorld()
{
	ZoneScoped;
	// Rebuild the CPU snapshot while retaining storage and GPU resources.
	auto& renderItems = renderContext.GetRenderItems();
	renderItems.clear();
	for (Entity entity = 0; entity < MAX_ENTITIES; ++entity)
	{
		Signature sig = mCoordinator.GetEntityManager()->GetSignature(entity);
		bool hasTransform = sig.test(mCoordinator.GetComponentType<TransformComponent>());
		bool hasGeometry = sig.test(mCoordinator.GetComponentType<GeometryComponent>());
		bool hasMaterial = sig.test(mCoordinator.GetComponentType<MaterialComponent>());
		bool hasInfo = sig.test(mCoordinator.GetComponentType<InfoComponent>());

		if (!hasTransform || !hasGeometry || !hasMaterial || !hasInfo)
			continue;

		//assert(entity != 0 && "Entity 0 is usually reserved/not used.");
		auto& transform = mCoordinator.GetComponent<TransformComponent>(entity);
		auto& geo = mCoordinator.GetComponent<GeometryComponent>(entity);
		auto& mat = mCoordinator.GetComponent<MaterialComponent>(entity);
		auto& info = mCoordinator.GetComponent<InfoComponent>(entity);

		// Create the item
		RenderItem item{};
		item.id = entity;
		item.position = DirectX::SimpleMath::Vector3(transform.position); // assuming vector math matches
		item.rotation = DirectX::SimpleMath::Vector3(transform.rotation);
		item.scale = DirectX::SimpleMath::Vector3(transform.scale);
		item.mesh = geo.meshHandle;
		item.texture = mat.textureHandle;
		item.diffuseStrength = mat.diffuseStrength;
		item.specularStrength = mat.specularStrength;
		item.shininess = mat.shininess;
		strncpy_s(item.name, info.name.c_str(), _TRUNCATE);

		renderItems.push_back(item);
	}
}

void Engine::Tick()
{
	ZoneScopedN("Frame");
	if (rawInput.IsKeyDown(VK_ESCAPE))
	{
		OutputDebugString(L"Engine::Tick() - Escape key pressed\n");
		GlobalCommandQueue::Push(EngineCommand{ EngineCommandType::Exit });
	}
	// Vertex data created since the last frame must be on the GPU before drawing
	renderContext.FlushUploads();
	{
		ZoneScopedN("Record and submit");
		renderGraph.Execute();
	}
	{
		ZoneScopedN("Wait for GPU and present");
		deviceContext.Flush();
		deviceContext.Present();
		deviceContext.Flush();
	}
	FrameMark;
}

void Engine::Run(IGame& game)
{
	startupSceneName = game.GetStartupSceneName();
	this->game = &game;

	while (1)
	{
		ProcessGlobalCommands();
		currentState->Update(*this);
	}
}

void Engine::ProcessSingleFrame()
{
	MSG msg{ 0 };
	while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
	{
		if (msg.message == WM_QUIT)
		{
			OutputDebugString(L"Engine::Run() - WM_QUIT received\n");
			GlobalCommandQueue::Push(EngineCommand{ EngineCommandType::Exit });
		}

		TranslateMessage(&msg);
		DispatchMessage(&msg);
	}

	const FrameTime& frameTime = timeSystem->Tick();
#if !IS_EDITOR
	UpdateWindowTitleWithFrameRate(frameTime.unscaledDt);
#endif
	// F9 plays the scene's camera move, or stops it. Works in every build.
	static bool wasToggled = false;
	const bool toggled = rawInput.WasKeyDown(VK_F9);
	if (toggled && !wasToggled)
	{
		if (cameraMove.IsPlaying())
			cameraMove.Stop();
		else
			cameraMove.Play();
	}
	wasToggled = toggled;

	cameraMove.BeforeGameUpdate();
	game->OnUpdate(frameTime);
	sceneService->Update(frameTime.dt);
	cameraMove.AfterGameUpdate(static_cast<float>(frameTime.unscaledDt));

	SynchronizeRenderWorld();
	Tick();

	winMessageSubject.RunPostFrame();
}

#if !IS_EDITOR
// Game build has no ImGui status bar, so show the frame rate in the window title.
// Averaged over half a second so the numbers are readable.
void Engine::UpdateWindowTitleWithFrameRate(double frameSeconds)
{
	static wchar_t baseTitle[128] = {};
	static double accumulatedSeconds = 0.0;
	static int accumulatedFrames = 0;

	HWND hwnd = windowContext.GetWindowHandle();
	if (baseTitle[0] == L'\0')
	{
		GetWindowTextW(hwnd, baseTitle, 128);
	}

	accumulatedSeconds += frameSeconds;
	++accumulatedFrames;
	if (accumulatedSeconds < 0.5)
	{
		return;
	}

	const double averageMs = accumulatedSeconds * 1000.0 / accumulatedFrames;
	wchar_t title[192];
	swprintf_s(title, L"%s  |  %.1f FPS  |  %.2f ms", baseTitle, 1000.0 / averageMs, averageMs);
	SetWindowTextW(hwnd, title);
	accumulatedSeconds = 0.0;
	accumulatedFrames = 0;
}
#endif

void Engine::LoadSceneAssets(std::string sceneName)
{
	ZoneScopedN("Load scene");
	ZoneText(sceneName.c_str(), sceneName.size());
	currentSceneName = sceneName;
	GameObjects gameObjects;
	Cameras cameras;
	Sunlights sunlights;
	SceneData sceneData =
	{
		std::filesystem::current_path() / "assets",
		sceneName.c_str()
	};
	ProcessScene(gameObjects, cameras, sunlights, sceneData);
	LoadAssets(gameObjects, cameras, sunlights, sceneData.currentPath);

	cameraMove.Load(std::filesystem::current_path() / "assets" / sceneName);
	// --play-camera-move starts it right after loading, without a key press
	if (wcsstr(GetCommandLineW(), L"--play-camera-move"))
		cameraMove.Play();
}

void Engine::LoadEngineAssets()
{
	ZoneScopedN("Load engine assets");
	auto path = std::filesystem::current_path() / "assets" / "engine" / "bitmap_font_minogram.bmp";
	AssetSuiteSession assets;
	std::vector<uint8_t> imageOutput;
	UINT width = 0, height = 0;
	if (!LoadRgb8Image(assets.context, path, imageOutput, width, height))
	{
		OutputDebugStringA(("Cannot load engine asset: " + path.string() + "\n").c_str());
		return;
	}

	TextureCreateDesc textureDesc;
	textureDesc.width = width;
	textureDesc.height = height;
	textureDesc.format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
	textureDesc.srvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
#if ENABLE_COLOR_PIPELINE_DEBUG
	textureDesc.srgbSrvFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
#else
	textureDesc.srvFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
#endif
	textureDesc.name = "BITMAP_FONT";
	textureDesc.UseFullMipChain();

	engineAssets.bitmapFont = renderContext.CreateTexture(textureDesc, imageOutput.data());
}

void Engine::UnloadSceneAssets()
{
	duplicateError.clear();
	++sceneGeneration;
	loadedMeshes.clear();
	loadedTextures.clear();
	modelLibraryPath.clear();
	libraryInsertionError.clear();
	libraryTextures.clear();
	libraryTextureAssignments.clear();
	meshLibraryGroups.clear();
	meshLibraryError.clear();
	cameraMove.Reset();
	sceneService->Reset();
	mCoordinator.Reset();
	renderContext.UnloadAssets();
}

void Engine::ChangeState(IEngineState* newState)
{
	if (currentState)
	{
		currentState->Exit(*this);
		delete currentState;
	}

	currentState = newState;

	if (currentState)
	{
		currentState->Enter(*this);
	}
	else
	{
		OutputDebugString(L"Engine::ChangeState() - No new state provided\n");
	}
}

void Engine::ProcessGlobalCommands()
{
	auto commands = GlobalCommandQueue::Consume();
	while (!commands.empty())
	{
		EngineCommand cmd = commands.front();

		switch (cmd.type)
		{
		case EngineCommandType::Startup:
			ChangeState(new StartupState());
			break;
		case EngineCommandType::LoadAssets:
		{
			// Why do I need braces here???
			auto payload = std::get<LoadAssetsPayload>(cmd.payload);
			ChangeState(new LoadAssetsState(payload.sceneName));
			break;
		}
		case EngineCommandType::GameLoop:
			ChangeState(new GameLoopState());
			break;
		case EngineCommandType::AddLibraryAsset:
		{
			const auto& payload = std::get<AddLibraryAssetPayload>(cmd.payload);
			if (payload.sceneGeneration == sceneGeneration)
				AddLibraryAsset(payload.meshName, payload.textureName);
			break;
		}
		case EngineCommandType::DuplicateObject:
		{
			const auto& payload = std::get<DuplicateObjectPayload>(cmd.payload);
			if (payload.sceneGeneration == sceneGeneration)
				DuplicateObject(payload.entity);
			break;
		}
		case EngineCommandType::UnloadAssets:
			ChangeState(new UnloadAssetsState());
			break;
		case EngineCommandType::Exit:
			ChangeState(new ExitState());
			break;
		default:
			break;
		}

		commands.pop();
	}
}

void Engine::PostLoadAssets()
{
	renderGraph.PostAssetLoad();
}
