#include "CameraMove.h"
#include "Camera.h"
#include "Free.h"
#include "../../renderer/RenderContext.h"
#include "../../../externals/TinyXML2/tinyxml2.h"

#include <algorithm>
#include <cmath>

extern RenderContext renderContext;

namespace
{
	const char* FILE_NAME = "camera_move.xml";

	CameraPose ReadPose(Camera& camera)
	{
		const auto rotation = camera.GetRotation();
		return { camera.GetPosition(), rotation.x, rotation.y };
	}

	void WritePose(Camera& camera, const CameraPose& pose)
	{
		camera.SetPosition(pose.position);
		camera.SetRotation({ pose.pitch, pose.yaw, 0.0f });
		// SetRotation only stores the angles; a zero rotation turns them into view axes
		FreeCamera(&camera).Rotate(0.0f, 0.0f, 0.0f);
	}

	// The shortest way round, however many full turns the two angles are apart
	float YawDifference(float from, float to)
	{
		return std::remainder(to - from, DirectX::XM_2PI);
	}

	bool LoadPose(const tinyxml2::XMLElement* element, CameraPose& pose)
	{
		return element &&
			element->QueryFloatAttribute("x", &pose.position.x) == tinyxml2::XML_SUCCESS &&
			element->QueryFloatAttribute("y", &pose.position.y) == tinyxml2::XML_SUCCESS &&
			element->QueryFloatAttribute("z", &pose.position.z) == tinyxml2::XML_SUCCESS &&
			element->QueryFloatAttribute("pitch", &pose.pitch) == tinyxml2::XML_SUCCESS &&
			element->QueryFloatAttribute("yaw", &pose.yaw) == tinyxml2::XML_SUCCESS;
	}

	void SavePose(tinyxml2::XMLElement* parent, const char* name, const CameraPose& pose)
	{
		tinyxml2::XMLElement* element = parent->InsertNewChildElement(name);
		element->SetAttribute("x", pose.position.x);
		element->SetAttribute("y", pose.position.y);
		element->SetAttribute("z", pose.position.z);
		element->SetAttribute("pitch", pose.pitch);
		element->SetAttribute("yaw", pose.yaw);
	}
}

void CameraMove::Load(const std::filesystem::path& sceneFolder)
{
	*this = CameraMove{};
	savePath = sceneFolder / FILE_NAME;
	std::filesystem::path loadPath = savePath;
#if !IS_EDITOR
	// The move is set up in the Editor build, whose assets folder is a sibling of this one
	// (bin/Editor and bin/Release). Take whichever file is newer, so nothing has to be copied.
	const auto editorPath = std::filesystem::current_path().parent_path() / "Editor" / "assets" /
		sceneFolder.filename() / FILE_NAME;
	std::error_code editorError, ownError;
	const auto editorTime = std::filesystem::last_write_time(editorPath, editorError);
	const auto ownTime = std::filesystem::last_write_time(savePath, ownError);
	if (!editorError && (ownError || editorTime > ownTime))
	{
		loadPath = editorPath;
	}
#endif

	tinyxml2::XMLDocument document;
	if (document.LoadFile(loadPath.string().c_str()) != tinyxml2::XML_SUCCESS)
	{
		return; // Most scenes have no camera move
	}
	const tinyxml2::XMLElement* root = document.FirstChildElement("CameraMove");
	if (!root)
	{
		return;
	}
	speed = (std::max)(0.001f, root->FloatAttribute("speed", speed));
	rampSeconds = (std::max)(0.0f, root->FloatAttribute("ramp", rampSeconds));
	delaySeconds = (std::max)(0.0f, root->FloatAttribute("delay", delaySeconds));
	hasFrom = LoadPose(root->FirstChildElement("From"), from);
	hasTo = LoadPose(root->FirstChildElement("To"), to);
}

bool CameraMove::Save() const
{
	tinyxml2::XMLDocument document;
	tinyxml2::XMLElement* root = document.NewElement("CameraMove");
	document.InsertEndChild(root);
	root->SetAttribute("speed", speed);
	root->SetAttribute("ramp", rampSeconds);
	root->SetAttribute("delay", delaySeconds);
	if (hasFrom)
	{
		SavePose(root, "From", from);
	}
	if (hasTo)
	{
		SavePose(root, "To", to);
	}
	return document.SaveFile(savePath.string().c_str()) == tinyxml2::XML_SUCCESS;
}

void CameraMove::Reset()
{
	*this = CameraMove{};
}

void CameraMove::BeforeGameUpdate()
{
	if (applied == Applied::Free)
	{
		freePose = ReadPose(*camera); // The user may have flown somewhere since
	}
	if (applied != Applied::None)
	{
		WritePose(*camera, gamePose);
		applied = Applied::None;
	}
}

void CameraMove::AfterGameUpdate(float dtSeconds)
{
	if (!playing && !free)
	{
		return;
	}
	camera = renderContext.GetActiveCamera();
	gamePose = ReadPose(*camera);
	if (playing)
	{
		WritePose(*camera, Evaluate(elapsed - delaySeconds));
		elapsed += dtSeconds;
		applied = Applied::Move;
	}
	else
	{
		WritePose(*camera, freePose);
		applied = Applied::Free;
	}
}

void CameraMove::Play()
{
	if (CanPlay())
	{
		playing = true;
		elapsed = 0.0f;
	}
}

void CameraMove::Stop()
{
	playing = false;
}

void CameraMove::SetFree(bool enabled)
{
	if (enabled && !free)
	{
		freePose = GetCurrentPose();
	}
	free = enabled;
}

void CameraMove::GoTo(const CameraPose& pose)
{
	Stop();
	free = true;
	freePose = pose;
	if (applied == Applied::Free)
	{
		WritePose(*camera, pose); // BeforeGameUpdate reads the free pose back from here
	}
}

CameraPose CameraMove::GetCurrentPose() const
{
	return ReadPose(*renderContext.GetActiveCamera());
}

// A turn counts like the path of a point one unit in front of the camera, so a move that
// only turns still takes time.
float CameraMove::GetDistance() const
{
	const float turn = std::hypot(to.pitch - from.pitch, YawDifference(from.yaw, to.yaw));
	return (std::max)((to.position - from.position).Length(), turn);
}

float CameraMove::GetTravelSeconds() const
{
	const float cruise = GetDistance() / speed;
	return cruise + (std::min)(rampSeconds, cruise);
}

CameraPose CameraMove::Evaluate(float seconds) const
{
	// The speed rises along a smoothstep, stays constant, and falls the same way. A ramp
	// covers half the distance that full speed would. A move too short to reach full speed
	// gets shorter ramps.
	const float cruise = GetDistance() / speed;
	const float ramp = (std::min)(rampSeconds, cruise);
	const float total = cruise + ramp;
	const auto rampDistance = [ramp](float t) // in seconds of full speed
	{
		const float x = t / ramp;
		return ramp * x * x * x * (1.0f - 0.5f * x);
	};

	float t = 1.0f;
	if (seconds <= 0.0f)
	{
		t = 0.0f;
	}
	else if (seconds < total)
	{
		float covered = seconds - 0.5f * ramp;
		if (seconds < ramp)
		{
			covered = rampDistance(seconds);
		}
		else if (total - seconds < ramp)
		{
			covered = cruise - rampDistance(total - seconds);
		}
		t = covered / cruise;
	}

	CameraPose pose;
	pose.position = DirectX::SimpleMath::Vector3::Lerp(from.position, to.position, t);
	pose.pitch = from.pitch + (to.pitch - from.pitch) * t;
	pose.yaw = from.yaw + YawDifference(from.yaw, to.yaw) * t;
	return pose;
}
