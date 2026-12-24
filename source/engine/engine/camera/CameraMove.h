#pragma once

#include <filesystem>

#include "../../externals/SimpleMath/SimpleMath.h"

class Camera;

struct CameraPose
{
	DirectX::SimpleMath::Vector3 position;
	float pitch = 0.0f; // radians
	float yaw = 0.0f;   // radians
};

// Moves the active camera from pose A to pose B at a chosen speed, for recording footage.
// It is set up in the Editor ("Camera Move" window), stored next to the scene XML as
// camera_move.xml, and played with F9 in every build.
//
// A game may set the camera every frame, so the pose is swapped in after the game's update
// and the game's own pose is put back before the next one. The game never notices.
class CameraMove
{
public:
	// The part that is saved
	CameraPose from;
	CameraPose to;
	bool hasFrom = false;
	bool hasTo = false;
	float speed = 1.0f;        // world units per second between the ramps
	float rampSeconds = 1.0f;  // time to get up to speed, and to slow down again
	float delaySeconds = 1.0f; // stands still at A for this long first

	void Load(const std::filesystem::path& sceneFolder);
	bool Save() const;
	void Reset(); // before the scene's cameras are deleted

	void BeforeGameUpdate();
	void AfterGameUpdate(float dtSeconds);

	bool CanPlay() const { return hasFrom && hasTo; }
	bool IsPlaying() const { return playing; }
	bool HasArrived() const { return playing && elapsed >= delaySeconds + GetTravelSeconds(); }
	void Play();
	void Stop(); // also needed after arriving: the camera waits at B, so the footage has no cut

	// Free camera: fly with WASD and right-drag even if the game sets the camera itself
	bool IsFree() const { return free; }
	void SetFree(bool enabled);
	void GoTo(const CameraPose& pose);
	CameraPose GetCurrentPose() const;

	float GetTravelSeconds() const; // without the delay
	CameraPose Evaluate(float seconds) const; // seconds since leaving A
private:
	enum class Applied { None, Free, Move };

	float GetDistance() const;

	std::filesystem::path savePath;
	Camera* camera = nullptr; // the camera we moved this frame, only valid while applied != None
	CameraPose gamePose;
	CameraPose freePose;
	Applied applied = Applied::None;
	bool playing = false;
	bool free = false;
	float elapsed = 0.0f;
};
