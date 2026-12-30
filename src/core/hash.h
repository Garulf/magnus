#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magnus
{
	inline constexpr std::uint64_t kHashSeed = 0xCBF29CE484222325ull;

	constexpr std::uint64_t MixHash(std::uint64_t hash, std::uint64_t value)
	{
		hash ^= value;
		hash *= 0xFF51AFD7ED558CCDull;
		return hash ^ (hash >> 32);
	}

	std::uint64_t HashBytes(const void* data, std::size_t size, std::uint64_t seed = kHashSeed);

	inline std::uint64_t HashText(std::string_view text, std::uint64_t seed = kHashSeed)
	{
		return HashBytes(text.data(), text.size(), seed);
	}
}
