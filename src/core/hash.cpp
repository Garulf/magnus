#include "core/hash.h"

#include <cstring>

namespace magnus
{
	std::uint64_t HashBytes(const void* data, std::size_t size, std::uint64_t seed)
	{
		const auto*   bytes = static_cast<const std::byte*>(data);
		std::uint64_t hash = MixHash(seed, size);
		for (; size >= 8; bytes += 8, size -= 8) {
			std::uint64_t word;
			std::memcpy(&word, bytes, 8);
			hash = MixHash(hash, word);
		}
		if (size) {
			std::uint64_t tail = 0;
			std::memcpy(&tail, bytes, size);
			hash = MixHash(hash, tail);
		}
		return hash;
	}
}
