#pragma once

#include <d3d12.h>
#include "../asset/Handle.h"
#include "RenderPassSettings.h"

class RenderTarget;
class DeviceContext;
class RenderContext;
class RenderPassSettings;

class RenderPass
{
public:
	enum Type
	{
		Graphics,
		Compute,
		Drawless
	};
	RenderPass(PCWSTR name, LPCWSTR shaderName, RenderPass::Type type);
	~RenderPass();
	virtual void ConfigurePipelineState() = 0;
	virtual void PostAssetLoad() = 0;
	void AutomaticInitialize();
	virtual void Initialize();
	virtual void Update();
	void PreExecute();
	virtual void Execute() = 0;
	void PostExecute();
	virtual void PostSubmit() = 0;
	virtual void Allocate(DeviceContext* deviceContext) = 0;
	virtual void RegisterSettings(RenderPassSettings& settings);
	RenderPass::Type GetType() const { return type; }
	const wchar_t* GetName() const { return name; }
protected:
	RenderPass::Type type;
	HShader vertexShader;
	HShader pixelShader;
	HShader computeShader;
	HRootSignature rootSignature;
	HInputLayout inputLayout;
	HPipelineState pipelineState;
	HViewportAndScissors viewportAndScissors;
	HCommandList commandList;
	HRenderTarget renderTarget;
	HDepthBuffer depthBuffer;
	bool depthReadOnly = false; // Graphics only: depth test LESS_EQUAL, no depth writes (set before AutomaticInitialize)
	LPCWSTR shaderSourceFileName;
	PCWSTR name;
};
