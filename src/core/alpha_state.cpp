#include "core/alpha_state.h"

#include <array>

namespace magnus
{
	namespace
	{
		constexpr std::uint16_t kBlendBit = 1 << 0;
		constexpr std::uint16_t kTestBit = 1 << 9;

		// Indexed by the game's order: one, zero, source colour, its inverse, destination colour, ...
		constexpr std::array<std::uint32_t, 16> kBlendFactors{ 1, 0, 2, 3, 4, 5, 6, 7, 8, 9, 14, 1, 1, 1, 1, 1 };
		// Indexed by the game's order: always, less, equal, less or equal, greater, not equal, greater or equal, never.
		constexpr std::array<std::uint32_t, 8> kCompareOps{ 7, 1, 2, 3, 4, 5, 6, 0 };
	}

	AlphaState DecodeAlpha(std::uint16_t flags, std::uint8_t threshold)
	{
		AlphaState state;
		if (flags & kBlendBit) {
			state.blend = true;
			state.source = kBlendFactors[flags >> 1 & 0xF];
			state.destination = kBlendFactors[flags >> 5 & 0xF];
		}
		if (flags & kTestBit) {
			state.test = true;
			state.threshold = threshold;
			state.compare = kCompareOps[flags >> 10 & 0x7];
		}
		return state;
	}
}
