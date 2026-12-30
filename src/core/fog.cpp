#include "core/fog.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kUnitsPerMeter = 70.0f;
	}

	std::optional<FogInMeters> MatchFog(const GameFog& fog)
	{
		if (!std::isfinite(fog.start) || !std::isfinite(fog.end) || !std::isfinite(fog.power) || !std::isfinite(fog.max))
			return std::nullopt;
		if (fog.end <= std::max(fog.start, 0.0f) || fog.power <= 0.0f || fog.max <= 0.0f)
			return std::nullopt;
		return FogInMeters{ std::max(fog.start, 0.0f) / kUnitsPerMeter, fog.end / kUnitsPerMeter, fog.power, std::min(fog.max, 1.0f) };
	}

	float FogLevel(float nightShare)
	{
		constexpr float kDay = 1.3f;
		constexpr float kNight = 4.5f;
		return std::lerp(kDay, kNight, std::clamp(nightShare, 0.0f, 1.0f));
	}

	float SkyLimit(Vec3 brightestSkyColor, float nightShare)
	{
		constexpr float kDarkest = 0.05f;
		constexpr float kUnlimited = 16.0f;
		const Vec3      linear = ToLinear(brightestSkyColor);
		const float     brightest = std::max({ linear.x, linear.y, linear.z });
		const float     day = 1.0f - std::clamp(nightShare, 0.0f, 1.0f);
		if (!std::isfinite(brightest) || day <= 0.0f)
			return 0.0f;
		const float limit = std::max(brightest, kDarkest) / day;
		return limit < kUnlimited ? limit : 0.0f;
	}
}
