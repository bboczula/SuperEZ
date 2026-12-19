#include "../engine/engine/Engine.h"
#include "../engine/engine/IGame.h"
#include "../engine/engine/IInput.h"
#include "../engine/engine/IScene.h"
#include "../engine/engine/SceneService.h"
#include "../engine/engine/Components.h"
#include <iostream>
#include <random>
#include <chrono>

static bool pendingSelectionAction = false;

class SceneViewer final : public IGame
{
public:
	virtual void OnInit(EngineServices& services) override
	{
	}


	virtual void OnUpdate(const FrameTime& frameTime) override
	{
	}

	virtual void OnShutdown() override
	{
		// Shutdown logic here
	}

	std::string GetStartupSceneName() const override
	{
		return startupScene;
	}

	// Name of a scene folder under assets/, e.g. "chess" for assets/chess/chess.xml
	std::string startupScene = "slider_1";
};

int main(int argc, char *argv[])
{
	Engine engine;
	engine.CreateRenderResources();

	SceneViewer app;
	// SceneViewer.exe [<sceneName>] [--d3d-debug] [--gpu-validation]
	// <sceneName> opens assets/<sceneName>/<sceneName>.xml. Flags starting with
	// "--" are read by the engine itself (see DeviceContext::EnableDebugLayer).
	for (int i = 1; i < argc; ++i)
	{
		if (argv[i][0] != '\0' && !(argv[i][0] == '-' && argv[i][1] == '-'))
		{
			app.startupScene = argv[i];
			break;
		}
	}
	engine.Run(app);
	return 0;
}
