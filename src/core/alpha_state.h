#pragma once

#include <cstdint>

namespace magnus
{
	// Alpha test and blend state in Vulkan's numbering, which the runtime takes as is.
	struct AlphaState
	{
		bool          test{ false };
		std::uint8_t  threshold{ 0 };
		std::uint32_t compare{ 7 };
		bool          blend{ false };
		std::uint32_t source{ 1 };
		std::uint32_t destination{ 0 };

		friend bool operator==(const AlphaState&, const AlphaState&) = default;
	};

	// Reads the packed flags of a NiAlphaProperty.
	AlphaState DecodeAlpha(std::uint16_t flags, std::uint8_t threshold);
}
