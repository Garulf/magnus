#pragma once

#include "core/geometry.h"

#include <optional>

namespace magnus
{
	// The game's fog hides max * ((distance - start) / (end - start))^power of what lies behind it.
	struct GameFog
	{
		float start{ 0.0f };
		float end{ 0.0f };
		float power{ 1.0f };
		float max{ 1.0f };
	};

	// Even air, described by the distance at which contrast falls to 2 percent and the clear space around the eye.
	struct Haze
	{
		float visibilityMeters{ 0.0f };
		float clearMeters{ 0.0f };
	};

	// Agrees with the game's fog where that has risen halfway. Nothing for a game without fog.
	std::optional<Haze> MatchFog(const GameFog& fog);

	// The game's fog colour without the light that shines on it, its brightest channel at 1.
	Vec3 FogTint(Vec3 fogColor, Vec3 light);
}
