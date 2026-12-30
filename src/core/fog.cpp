#include "core/fog.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>
#include <utility>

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

	Vec3 SunbeamsIn(Vec3 sunlight, float strength)
	{
		// Measured in the game's picture at noon, in the morning and at night.
		constexpr float kPerStrength = 0.2f;
		constexpr float kStrongest = 8.0f;
		return std::isfinite(strength) ? sunlight * (std::clamp(strength, 0.0f, kStrongest) * kPerStrength) : Vec3{};
	}

	Glow SplitGlow(std::vector<Vec3> colors)
	{
		float brightest = 1.0f;
		for (const auto& color : colors)
			brightest = std::max({ brightest, color.x, color.y, color.z });
		for (auto& color : colors)
			color = color * (1.0f / brightest);
		return { std::move(colors), std::pow(brightest, kDisplayGamma) };
	}

	float SkyLimit(Vec3 brightestSkyColor, float nightShare)
	{
		constexpr float kDarkest = 0.05f;
		// The game shows its sky darker than the colours it paints it with, most of all at night.
		constexpr float kShownByDay = 0.36f;
		constexpr float kShownAtNight = 0.13f;
		const Vec3      linear = ToLinear(brightestSkyColor);
		const float     brightest = std::max({ linear.x, linear.y, linear.z });
		if (!std::isfinite(brightest))
			return kDarkest;
		return std::max(brightest * std::lerp(kShownByDay, kShownAtNight, std::clamp(nightShare, 0.0f, 1.0f)), kDarkest);
	}
}
