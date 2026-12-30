#pragma once

#include "core/geometry.h"

#include <optional>
#include <vector>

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

	// What the air adds in the game's volumetric light, for the strength that the weather gives it.
	Vec3 SunbeamsIn(Vec3 sunlight, float strength);

	// Colours together brighter than white, as colours no brighter than white and how many times to brighten them.
	struct Glow
	{
		std::vector<Vec3> colors;
		float             level{ 1.0f };
	};

	// Brighter than the colours themselves, as far as the game's haze is in the exposed picture.
	inline constexpr float kHazeGain = 1.4f;

	// Of display colours. The level is in linear light.
	Glow SplitGlow(std::vector<Vec3> colors);

	// How bright the sky may get in the picture, where the brightest surface is 1, to look like the game's painted sky.
	// By night it may be as bright as it is, which is 0.
	float SkyLimit(Vec3 brightestSkyColor, float nightShare);
}
