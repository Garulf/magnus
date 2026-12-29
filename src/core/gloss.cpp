#include "core/gloss.h"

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
}
