#pragma once

#include "game_headers.h"

#include <vector>

namespace magnus
{
	// The branches that hold everything the game may draw of the world, none of them inside another. Portals, grass and
	// distant land hang beside the main tree. They are valid only for this frame.
	std::vector<RE::NiAVObject*> SceneRoots(RE::ShadowSceneNode& scene, bool outdoors);

	// Writes the upper levels of the branches to a verbose log.
	void LogRoots(const std::vector<RE::NiAVObject*>& roots);
}
