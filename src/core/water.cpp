#include "core/water.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kDeepShare = 0.65f;
		constexpr float kLeftAtFogDepth = 0.2f;
		constexpr float kFaintestHue = 0.05f;
		constexpr float kDarkestColor = 1e-4f;
		constexpr float kMinFogDepth = 16.0f;
		constexpr float kMaxFogDepth = 16384.0f;
		constexpr float kUsualFogDepth = 500.0f;
		constexpr Vec3  kUsualColor{ 0.25f, 0.40f, 0.38f };
	}

	WaterMedium MediumOf(Vec3 shallowColor, Vec3 deepColor, float fogDepth)
	{
		Vec3  color = ToLinear(shallowColor) * (1.0f - kDeepShare) + ToLinear(deepColor) * kDeepShare;
		float brightest = std::max({ color.x, color.y, color.z });
		if (!std::isfinite(color.x + color.y + color.z) || brightest <= kDarkestColor) {
			color = kUsualColor;
			brightest = kUsualColor.y;
		}
		const auto left = [brightest](float channel) { return kLeftAtFogDepth * std::max(channel / brightest, kFaintestHue); };
		const bool usable = std::isfinite(fogDepth) && fogDepth > 1.0f;
		return { { left(color.x), left(color.y), left(color.z) },
			usable ? std::clamp(fogDepth, kMinFogDepth, kMaxFogDepth) : kUsualFogDepth };
	}

	void MapWavesToWorld(std::span<SceneVertex> vertices, const GameTransform& world)
	{
		for (auto& vertex : vertices) {
			const Vec3 place = world.Apply({ vertex.position[0], vertex.position[1], vertex.position[2] });
			vertex.texcoord[0] = place.x / kWaveTile;
			vertex.texcoord[1] = place.y / kWaveTile;
		}
	}
}
