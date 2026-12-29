#pragma once

#include "core/geometry.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace magnus
{
	// Half floats the game stores for each tuft of grass. For a distant tree it stores at least the first six.
	inline constexpr std::size_t kHalvesPerTuft = 16;
	inline constexpr std::size_t kHalvesPerTree = 6;

	// Where each tuft stands, relative to the shape it belongs to. Stride counts the halves from one tuft to the next.
	// Grass varies in height only, unless scaled evenly.
	std::vector<Affine> DecodeTufts(std::span<const std::uint16_t> halves, std::size_t stride, bool scaledEvenly);

	// Where each distant tree stands, relative to its shape.
	std::vector<Affine> DecodeDistantTrees(std::span<const std::uint16_t> halves, std::size_t stride);
}
