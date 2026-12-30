#include "core/gloss.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	GlossRange GlossFrom(float specularPower, float plainRoughness)
	{
		constexpr float kSharpest = 1024.0f;
		if (!std::isfinite(specularPower))
			return { plainRoughness, plainRoughness };
		const float power = std::clamp(std::fabs(specularPower), 0.0f, kSharpest);
		return { plainRoughness, std::min(std::pow(2.0f / (power + 2.0f), 0.25f), plainRoughness) };
	}

	Highlight HighlightFrom(const GameHighlight& game, float plainRoughness)
	{
		constexpr float kStrongest = 0.5f;
		// The runtime's highlights have wide skirts and grow at slanting views. A narrower and fainter one than its middle
		// asks for shines as much as the game's over bumpy ground.
		constexpr float kWidth = 0.84f;
		constexpr float kSlant = 0.8f;
		Highlight       highlight{ GlossFrom(game.power, plainRoughness).shiny * kWidth };
		if (!std::isfinite(game.strength) || !std::isfinite(game.color.x + game.color.y + game.color.z))
			return highlight;
		// The middle of the runtime's highlight is reflectivity / (4 roughness^4) times as bright as white paper.
		const float spread = highlight.roughness * highlight.roughness;
		const float level = kSlant * 4.0f * spread * spread * std::max(game.strength, 0.0f);
		const Vec3  wanted = ToLinear(game.color) * level;
		const float brightest = std::max({ wanted.x, wanted.y, wanted.z, kStrongest });
		highlight.reflectivity = wanted * (kStrongest / brightest);
		return highlight;
	}
}
