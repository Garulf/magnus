#pragma once

#include "core/geometry.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace magnus
{
	// Same bytes as remixapi_ParticleVertex.
	struct ParticleVertex
	{
		float         position[3];
		float         texcoord[2];
		std::uint32_t color;
	};
	static_assert(sizeof(ParticleVertex) == 24);

	struct Particle
	{
		Vec3                 position{};
		Vec3                 velocity{};
		std::array<float, 4> color{ 1.0f, 1.0f, 1.0f, 1.0f };
		float                halfSize{ 1.0f };
		float                angle{ 0.0f };
		// 0 at birth, 1 at the end of its life.
		float                        age{ 0.0f };
		std::optional<std::uint32_t> frame{};
	};

	// One picture of a sheet: its left edge, width, top edge and height, in texture widths and heights.
	using SheetFrame = std::array<float, 4>;

	// Fast particles take another width-to-height ratio.
	struct SpeedStretch
	{
		float slowSpeed{ 0.0f };
		float fastSpeed{ 0.0f };
		float fastAspect{ 1.0f };
	};

	struct ParticleStyle
	{
		std::array<float, 4>        tint{ 1.0f, 1.0f, 1.0f, 1.0f };
		float                       aspect{ 1.0f };
		bool                        alongVelocity{ false };
		std::optional<SpeedStretch> stretch{};
		// Empty when the texture is one picture.
		std::span<const SheetFrame> frames{};
		std::array<float, 2>        textureOffset{ 0.0f, 0.0f };
		std::array<float, 2>        textureScale{ 1.0f, 1.0f };
		// With 2 or more the texture holds that many copies on top of each other, each made with another line of a palette.
		// The red of the particle picks one, or its opacity where the palette says how the picture dissolves.
		std::uint32_t paletteBands{ 0 };
		bool          bandsByOpacity{ false };
		// The texture has the final colours, so the particle adds none.
		bool colorFromPalette{ false };
	};

	struct ViewAxes
	{
		Vec3 forward{};
		Vec3 up{};
		Vec3 right{};
	};

	// Four corners per particle, turned to the viewer. Leaves out the ones the game would not show either.
	void AppendParticles(std::span<const Particle> particles, const ParticleStyle& style, const ViewAxes& view, std::vector<ParticleVertex>& out);
}
