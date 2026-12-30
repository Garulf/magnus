#pragma once

#include "core/geometry.h"
#include "core/mesh_decode.h"

#include <array>
#include <optional>
#include <span>
#include <string_view>

namespace magnus
{
	// Fades an effect by the angle it is seen at, given as cosines: 1 is head-on, 0 edge-on.
	struct Falloff
	{
		float startCosine{ 1.0f };
		float stopCosine{ 0.0f };
		float startOpacity{ 1.0f };
		float stopOpacity{ 0.0f };

		float At(float cosine) const;
	};

	// What the game may change on an effect from one frame to the next.
	struct EffectState
	{
		Vec3                   tint{ 1.0f, 1.0f, 1.0f };
		float                  opacity{ 1.0f };
		std::array<float, 2>   textureOffset{ 0.0f, 0.0f };
		std::array<float, 2>   textureScale{ 1.0f, 1.0f };
		std::optional<Falloff> falloff{};
	};

	// The line of a palette that shows how far an effect has dissolved, for all of its vertices together. What is left of
	// their own opacity beside it still fades each of them.
	float OpacityLineOf(std::span<const SceneVertex> vertices, const EffectState& state);

	// Writes colour, opacity and texture position of each vertex as seen from the eye, a point in the shape's own space.
	void AnimateEffect(std::span<const SceneVertex> rest, const EffectState& state, Vec3 eye, std::span<SceneVertex> out);

	// A brightness as a power of two, which a material keeps while the effect flickers, and the rest as a tint up to 1.
	struct SplitBrightness
	{
		explicit SplitBrightness(float brightness);

		float intensity;
		float tint;
	};

	// Embers drawn over the very surface that glows, where a ray would meet the surface first.
	bool IsHotSurface(std::string_view shape);

	void Lift(std::span<SceneVertex> vertices, float height);

	// Glow cards, beams and mist stand in for light and air, which the path tracer makes itself.
	bool OnlyFakesLight(std::string_view shape, std::string_view texture, bool falloff, bool soft);
}
