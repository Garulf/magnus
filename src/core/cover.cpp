#include "core/cover.h"

#include <cmath>

namespace magnus
{
	CoverRule CoverRuleFrom(const GameCover& game)
	{
		constexpr float kOutOfReach = 2.0f;
		const float     range = 1.0f - game.leastFacing;
		const CoverRule rule{ range * game.falloffBias + game.leastFacing, range * game.falloffScale, game.noiseTiling };
		if (!std::isfinite(rule.threshold) || !std::isfinite(rule.noiseAmount) || !std::isfinite(rule.tilesPerUnit))
			return { kOutOfReach, 0.0f, 0.0f };
		return rule;
	}

	float PictureTiling(float picturesPerUnit, float noisePerUnit)
	{
		const float tiling = picturesPerUnit / noisePerUnit;
		return std::isfinite(tiling) && tiling > 0.0f ? tiling : 1.0f;
	}
}
