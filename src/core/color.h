#pragma once

#include "core/geometry.h"

#include <algorithm>
#include <cmath>

namespace magnus
{
	inline constexpr float kDisplayGamma = 2.2f;

	inline float ToDisplay(float linear)
	{
		return std::pow(std::max(linear, 0.0f), 1.0f / kDisplayGamma);
	}

	// Skyrim lights in display space, the path tracer in linear light.
	inline float ToLinear(float display)
	{
		return std::pow(std::max(display, 0.0f), kDisplayGamma);
	}

	inline Vec3 ToLinear(Vec3 display)
	{
		return { ToLinear(display.x), ToLinear(display.y), ToLinear(display.z) };
	}
}
