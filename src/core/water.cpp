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
		constexpr float kFresnelOfWater = 0.02f;
		constexpr float kStrongestMirror = 16.0f;
		// The game multiplies the sunlight on land by this at noon, but not the glints on water.
		constexpr float kSunOnLand = 2.7f;
		constexpr float kBrightestGlint = 8.0f;
		constexpr float kBroadestGlint = 16.0f;
		constexpr float kFinestGlint = 16384.0f;
		// The runtime lights the water's colour with the sky alone and mirrors what is really around, dark cliffs mostly.
		// The game lights it with sun and sky and mirrors a painted bright sky. Measured on a river at noon.
		constexpr float kSunAndSkyOverSky = 60.0f;
		constexpr float kBrightestColor = 0.65f;
		constexpr Vec3  kUsualColor{ 0.25f, 0.40f, 0.38f };
	}

	WaterLook LookOf(const WaterKind& kind)
	{
		Vec3  color = ToLinear(kind.shallowColor) * (1.0f - kDeepShare) + ToLinear(kind.deepColor) * kDeepShare;
		float brightest = std::max({ color.x, color.y, color.z });
		if (!std::isfinite(color.x + color.y + color.z) || brightest <= kDarkestColor) {
			color = kUsualColor;
			brightest = kUsualColor.y;
		}
		const auto left = [brightest](float channel) { return kLeftAtFogDepth * std::max(channel / brightest, kFaintestHue); };
		const bool deepEnough = std::isfinite(kind.fogDepth) && kind.fogDepth > 1.0f;
		const bool sparkles = std::isfinite(kind.sparkleStrength) && kind.sparkleStrength > 0.0f && std::isfinite(kind.sparklePower) && kind.sparklePower > kBroadestGlint;
		return {
			.transmittance = { left(color.x), left(color.y), left(color.z) },
			.distance = deepEnough ? std::clamp(kind.fogDepth, kMinFogDepth, kMaxFogDepth) : kUsualFogDepth,
			.scatter = color * std::min(kSunAndSkyOverSky, kBrightestColor / brightest),
			.mirror = std::isfinite(kind.fresnel) ? std::clamp(kind.fresnel / kFresnelOfWater, 1.0f, kStrongestMirror) : 1.0f,
			.sparkle = sparkles ? std::min(ToLinear(kind.sparkleStrength / kSunOnLand), kBrightestGlint) : 0.0f,
			.sparklePower = sparkles ? std::min(kind.sparklePower, kFinestGlint) : 1.0f,
		};
	}

	float SteepnessOf(const std::array<float, 3>& shares, bool flows)
	{
		constexpr float kOnRiver = 0.5f;
		constexpr float kSteepest = 1.0f;
		// The runtime lays two pictures over each other, which makes ripples as much steeper as chance adds them up.
		constexpr float kLayers = 2.0f;
		const float     squares = flows ? kOnRiver * kOnRiver : shares[0] * shares[0] + shares[1] * shares[1] + shares[2] * shares[2];
		return std::isfinite(squares) ? std::min(std::sqrt(squares / kLayers), kSteepest) : kSteepest;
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
