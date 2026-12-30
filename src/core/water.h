#pragma once

#include "core/mesh_decode.h"

#include <array>
#include <span>

namespace magnus
{
	// What the game says of a kind of water. Colours as shown, lengths in game units.
	struct WaterKind
	{
		Vec3  shallowColor{};
		Vec3  deepColor{};
		float fogDepth{ 0.0f };
		float fresnel{ 0.0f };
		float sparkleStrength{ 0.0f };
		float sparklePower{ 0.0f };
	};

	struct WaterLook
	{
		// What is left of white light after it has travelled the distance through the water.
		Vec3  transmittance{};
		float distance{ 0.0f };
		// The share of the sky's light that the water throws back out of its depth.
		Vec3  scatter{};
		// How much stronger than real water it mirrors when seen from above.
		float mirror{ 1.0f };
		// Glints on ripples that lean one way, in shares of a white surface in the sun.
		float sparkle{ 0.0f };
		float sparklePower{ 1.0f };
		// Units per second along the first texture coordinate. Still water only has drifting waves.
		float current{ 0.0f };
		// How steep its ripples are, in shares of what their picture holds.
		float steepness{ 1.0f };

		friend bool operator==(const WaterLook&, const WaterLook&) = default;
	};

	// The game blends a fog of the water's colours over the bed. Light that fades with the same tint over the same
	// depth takes its place.
	WaterLook LookOf(const WaterKind& kind);

	// The game mixes three pictures of ripples on still water, each by its own share. On a river it takes one at half its height.
	float SteepnessOf(const std::array<float, 3>& shares, bool flows);

	// Lays the wave picture over the world, so that neighbouring planes continue each other's waves.
	void MapWavesToWorld(std::span<SceneVertex> vertices, const GameTransform& world);

	inline constexpr float kWaveTile = 580.0f;
	inline constexpr float kRiverSpeed = 90.0f;
}
