#include "core/grass.h"

#include "core/mesh_decode.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kLargestTuftPart = 64.0f;
		constexpr float kBoxMargin = 256.0f;

		bool Sound(const Affine& tuft)
		{
			return std::ranges::all_of(tuft.m, [](const auto& row) {
				return std::ranges::all_of(row, [](float v) { return std::isfinite(v); }) &&
				       std::ranges::all_of(std::span(row).first(3), [](float v) { return std::abs(v) <= kLargestTuftPart; });
			});
		}
	}

	std::vector<Affine> DecodeTufts(std::span<const std::uint16_t> halves, bool scaledEvenly)
	{
		std::vector<Affine> tufts;
		tufts.reserve(halves.size() / kHalvesPerTuft);
		for (; halves.size() >= kHalvesPerTuft; halves = halves.subspan(kHalvesPerTuft)) {
			std::array<float, kHalvesPerTuft> v;
			std::ranges::transform(halves.first(kHalvesPerTuft), v.begin(), HalfToFloat);
			const float taller = 1.0f + v[13];
			const float wider = scaledEvenly ? taller : 1.0f;
			// The third row is spread over the fourth values of the others, as the game's shader reads them.
			const Affine tuft{ { { v[4] * wider, v[5] * wider, v[6] * taller, v[0] },
				{ v[8] * wider, v[9] * wider, v[10] * taller, v[1] },
				{ v[12] * wider, v[7] * wider, v[11] * taller, v[2] } } };
			if (Sound(tuft))
				tufts.push_back(tuft);
		}
		return tufts;
	}

	bool TuftsFillBox(std::span<const Affine> tufts, const GameTransform& shape, Vec3 boxCenter, Vec3 boxHalfSize)
	{
		if (tufts.empty())
			return false;
		Vec3 sum{};
		for (const auto& tuft : tufts)
			sum = sum + Vec3{ tuft.m[0][3], tuft.m[1][3], tuft.m[2][3] };
		const Vec3 away = shape.Apply(sum * (1.0f / static_cast<float>(tufts.size()))) - boxCenter;
		return std::abs(away.x) <= boxHalfSize.x + kBoxMargin && std::abs(away.y) <= boxHalfSize.y + kBoxMargin &&
		       std::abs(away.z) <= boxHalfSize.z + kBoxMargin;
	}
}
