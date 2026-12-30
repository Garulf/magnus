#pragma once

#include "core/mesh_decode.h"

#include <span>

namespace magnus
{
	// How far along the wind each vertex of a tuft moves: atGround + perHeight * z.
	struct BladeBend
	{
		float atGround{ 0.0f };
		float perHeight{ 0.0f };

		bool Bends() const { return atGround != 0.0f || perHeight != 0.0f; }
	};

	// The game stores the bend of each vertex in the alpha of its colour, squared and halved. This is the line closest to them.
	BladeBend FitBend(std::span<const SceneVertex> vertices);

	struct GrassWindSettings
	{
		float weakest{ 5.0f };
		float strongest{ 125.0f };
		float multiplier{ 1.0f };
	};

	// In game units, for the speed of the weather's wind from 0 to 1.
	float GrassWindStrength(float windSpeed, const GrassWindSettings& settings);

	// The phase of the grass's waves, from the game's shader timer.
	float GrassWindTime(float shaderTimer, float wavePeriod);

	// 1 near the eye, 0 from the reach on.
	float FadeToStill(float distance, float reach);
}
