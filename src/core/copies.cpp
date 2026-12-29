#include "core/copies.h"

#include "core/mesh_decode.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kLargestScale = 64.0f;

		bool Sound(const Affine& copy)
		{
			return std::ranges::all_of(copy.m, [](const auto& row) {
				return std::ranges::all_of(row, [](float v) { return std::isfinite(v); }) &&
				       std::ranges::all_of(std::span(row).first(3), [](float v) { return std::abs(v) <= kLargestScale; });
			});
		}

		template <std::size_t Used, class Place>
		std::vector<Affine> Decode(std::span<const std::uint16_t> halves, std::size_t stride, Place&& place)
		{
			std::vector<Affine> copies;
			if (stride < Used)
				return copies;
			copies.reserve(halves.size() / stride);
			for (; halves.size() >= stride; halves = halves.subspan(stride)) {
				std::array<float, Used> values;
				std::ranges::transform(halves.first(Used), values.begin(), HalfToFloat);
				if (const Affine copy = place(values); Sound(copy))
					copies.push_back(copy);
			}
			return copies;
		}
	}

	std::vector<Affine> DecodeTufts(std::span<const std::uint16_t> halves, std::size_t stride, bool scaledEvenly)
	{
		return Decode<kHalvesPerTuft>(halves, stride, [&](const auto& v) {
			const float taller = 1.0f + v[13];
			const float wider = scaledEvenly ? taller : 1.0f;
			// The third row is spread over the fourth values of the others, as the game's shader reads them.
			return Affine{ { { v[4] * wider, v[5] * wider, v[6] * taller, v[0] },
				{ v[8] * wider, v[9] * wider, v[10] * taller, v[1] },
				{ v[12] * wider, v[7] * wider, v[11] * taller, v[2] } } };
		});
	}

	std::vector<Affine> DecodeDistantTrees(std::span<const std::uint16_t> halves, std::size_t stride)
	{
		return Decode<kHalvesPerTree>(halves, stride, [](const auto& v) {
			const float scale = v[3];
			const float cosine = v[4] * scale;
			const float sine = v[5] * scale;
			return Affine{ { { cosine, -sine, 0, v[0] }, { sine, cosine, 0, v[1] }, { 0, 0, scale, v[2] } } };
		});
	}
}
