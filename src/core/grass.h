#pragma once

#include "core/geometry.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace magnus
{
	// Half floats the game stores for each tuft of grass.
	inline constexpr std::size_t kHalvesPerTuft = 16;

	// Where each tuft stands, relative to the shape it belongs to. Grass varies in height only, unless scaled evenly.
	std::vector<Affine> DecodeTufts(std::span<const std::uint16_t> halves, bool scaledEvenly);

	// Whether the middle of the tufts lies in the box the game gives for them.
	bool TuftsFillBox(std::span<const Affine> tufts, const GameTransform& shape, Vec3 boxCenter, Vec3 boxHalfSize);
}
