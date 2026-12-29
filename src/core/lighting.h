#pragma once

#include "core/geometry.h"

#include <optional>

namespace magnus
{
	struct GameLight
	{
		Vec3  color{};
		float fade{ 1.0f };
		float radius{ 0.0f };
	};

	struct SphereEmitter
	{
		float radius{ 0.0f };
		Vec3  radiance{};
	};

	// A small sphere whose inverse-square light equals the game's falloff halfway to the light's radius.
	// Nothing for lights that add no light, including the negative ones the game uses to darken places.
	std::optional<SphereEmitter> MatchSphere(const GameLight& light, float intensity);

	struct SkyAngles
	{
		float elevationDegrees{ 0.0f };
		float rotationDegrees{ 0.0f };
	};

	SkyAngles SkyAnglesFrom(Vec3 direction, float rotationOffsetDegrees);

	struct DayTimes
	{
		float hour{ 12.0f };
		float sunrise{ 7.0f };
		float sunset{ 19.0f };
	};

	// By day the place of the game's sun. At night the game parks its sun near the horizon, so the path
	// goes on below the ground from west to east instead.
	Vec3 DirectionToSun(Vec3 gameSun, const DayTimes& times);

	// The tint of the game's night light at even brightness, so that it colours the moonlight without dimming it.
	Vec3 MoonTint(Vec3 gameNightLight);

	float VerticalFovDegrees(float frustumTop, float frustumBottom);

	// The game sets the width of both views, for the world and for the player's hands. This is the height of the second,
	// zoomed as much as the first.
	float HandsFovDegrees(float worldVerticalFov, float worldSetting, float handsSetting);
}
