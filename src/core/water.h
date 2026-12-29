#pragma once

#include "core/mesh_decode.h"

#include <span>

namespace magnus
{
	// What is left of white light after it has travelled the distance, in game units, through the water.
	struct WaterMedium
	{
		Vec3  transmittance{};
		float distance{ 0.0f };

		friend bool operator==(const WaterMedium&, const WaterMedium&) = default;
	};

	// The game blends a fog of the water's colours over the bed. Light that fades with the same tint over the same
	// depth takes its place.
	WaterMedium MediumOf(Vec3 shallowColor, Vec3 deepColor, float fogDepth);

	// Lays the wave picture over the world, so that neighbouring planes continue each other's waves.
	void MapWavesToWorld(std::span<SceneVertex> vertices, const GameTransform& world);

	inline constexpr float kWaveTile = 1024.0f;
}
