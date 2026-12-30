#include "core/fog.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kUnitsPerMeter = 70.0f;
		// Koschmieder: contrast is down to 2 percent after this many optical depths.
		constexpr float kDepthsToInvisible = 3.912f;
		constexpr float kDarkestColor = 1e-4f;
		// What the runtime's sky shines on the haze, which the game's fog colour has in it already.
		constexpr Vec3 kSkylight{ 0.5f, 0.72f, 1.0f };
	}

	std::optional<Haze> MatchFog(const GameFog& fog)
	{
		if (!std::isfinite(fog.start) || !std::isfinite(fog.end) || !std::isfinite(fog.power) || !std::isfinite(fog.max))
			return std::nullopt;
		if (fog.end <= fog.start || fog.power <= 0.0f || fog.max <= 0.0f)
			return std::nullopt;
		const float halfway = fog.start + std::pow(0.5f, 1.0f / fog.power) * (fog.end - fog.start);
		const float hidden = std::min(0.5f * fog.max, 0.5f);
		if (halfway <= 0.0f)
			return std::nullopt;
		return Haze{ kDepthsToInvisible * halfway / kUnitsPerMeter / -std::log(1.0f - hidden), std::max(fog.start, 0.0f) / kUnitsPerMeter };
	}

	Vec3 FogTint(Vec3 fogColor)
	{
		const Vec3  linear = ToLinear(fogColor);
		const Vec3  own{ linear.x / kSkylight.x, linear.y / kSkylight.y, linear.z / kSkylight.z };
		const float brightest = std::max({ own.x, own.y, own.z });
		return std::isfinite(brightest) && brightest > kDarkestColor ? own * (1.0f / brightest) : Vec3{ 1, 1, 1 };
	}
}
