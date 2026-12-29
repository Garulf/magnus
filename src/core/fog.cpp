#include "core/fog.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	namespace
	{
		constexpr float kUnitsPerMeter = 70.0f;
		// Koschmieder: contrast is down to 2 percent after this many optical depths.
		constexpr float kDepthsToInvisible = 3.912f;
		constexpr float kThinnestLight = 0.02f;
		constexpr float kDarkestColor = 1e-4f;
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

	Vec3 FogTint(Vec3 fogColor, Vec3 light)
	{
		const Vec3  own{ fogColor.x / std::max(light.x, kThinnestLight), fogColor.y / std::max(light.y, kThinnestLight),
			fogColor.z / std::max(light.z, kThinnestLight) };
		const float brightest = std::max({ own.x, own.y, own.z });
		return std::isfinite(brightest) && brightest > kDarkestColor ? own * (1.0f / brightest) : Vec3{ 1, 1, 1 };
	}
}
