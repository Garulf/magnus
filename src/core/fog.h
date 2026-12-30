#pragma once

#include "core/geometry.h"

#include <optional>

namespace magnus
{
	// The game's fog hides ((distance - start) / (end - start))^power of what lies behind it, but never more than max.
	struct GameFog
	{
		float start{ 0.0f };
		float end{ 0.0f };
		float power{ 1.0f };
		float max{ 1.0f };
	};

	struct FogInMeters
	{
		float start{ 0.0f };
		float end{ 0.0f };
		float power{ 1.0f };
		float max{ 1.0f };
	};

	// Nothing for a game without fog.
	std::optional<FogInMeters> MatchFog(const GameFog& fog);

	// How bright the sky may get in the picture, where the brightest surface is 1, to look like the game's painted sky.
	// By night it may be as bright as it is, which is 0.
	float SkyLimit(Vec3 brightestSkyColor, float nightShare);
}
